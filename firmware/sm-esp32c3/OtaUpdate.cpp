// Automatic over-the-air updates, see OtaUpdate.h and docs/design/2026-12-02-ota-updates.md.
#include "LogFormat.h"
#include "OtaUpdate.h"
#include "OtaVersion.h"
#include "OtaCerts.h"
#include "OtaKey.h"

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <time.h>
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "mbedtls/sha256.h"
#include "sodium.h"
#include "HeavyStepGate.h"

extern HeavyStepGate heavyGate; // Defined in the sketch (#127)

#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

#define OTA_HOST              "avanseti.github.io"
#define OTA_BASE_URL          "https://" OTA_HOST "/p1-meter-v3/"
#define OTA_APP_FILE          "sm-esp32c3.app.bin"
#define OTA_CHECK_BUDGET_MS   5000    // Boot check: connect + manifest GET
#define OTA_FETCH_BUDGET_MS   8000    // Signature file, once per update
#define OTA_MANIFEST_MAX      8192
#define OTA_CHUNK_SIZE        4096
#define OTA_CHUNK_PAUSE_MS    100     // 4 KB per 100 ms = about 40 KB/s, tune on the prototype
#define OTA_STALL_MS          15000
#define OTA_RETRY_MS          30000   // Postponed while a publish or a partial telegram is pending
#define OTA_START_RETRY_MS      200   // Same for an accepted update: start in the first gap between telegrams
#define OTA_VERIFY_STEP       16384
#define OTA_PENDING_LIMIT_MS  (15UL * 60UL * 1000UL) // WiFi and P1/MQTT must be there within this
#define OTA_GAP_WATCH_MS      15000
#define OTA_HEAVY_TIMEOUT_MS  30000 // An update check that does not report its end releases the gate after this
#define NTP_VALID_AFTER_S     1767225600UL // 2026-01-01 00:00:00 UTC, same as the sketch

// The core marks an image valid at start-up unless the sketch defines this (C linkage in the core)
extern "C" bool verifyRollbackLater() { return true; }

enum OtaState {
  OTA_IDLE,
  OTA_WAIT_START,   // update accepted, waiting for an idle moment
  OTA_DOWNLOADING,
  OTA_VERIFY_HASH,
  OTA_VERIFY_SIGNATURE,
  OTA_REBOOT_WAIT
};

struct OtaManifest {
  char version[16];
  char url[200];
  uint8_t sha256[32];
  uint32_t size;
  char sigUrl[200];
  uint8_t sigSha256[32];
};

static OtaLogFn logFn = NULL;
static Preferences prefs;
static OtaState state = OTA_IDLE;
static char stateText[48] = "idle";

static bool settingEnabled = true;
static char settingChannel[12] = "stable";
static uint8_t failures = 0;
static char rolledBackVersion[16] = "";
static uint8_t rolledBackCount = 0;   // Times this version was rolled back
static uint32_t rolledBackTs = 0;     // Unix time of the rollback, 0 = not known yet
static bool checkManual = false;      // The running check was started with the button

// Result of the last check of the selected channel: the newest version in it ("" = not known) and
// whether it is an update for this kit. The check button only fills these; the update button installs.
static char latestVersion[16] = "";
static bool updateAvailable = false;
static bool updateBack = false;       // The available version is older: back from a beta to the stable release

static bool manualPending = false;
static bool installPending = false;
static uint64_t nextCheckMs = 0;
static uint64_t nextTryMs = 0;
static uint32_t lastCheckS = 0;

static bool pendingVerify = false;
// The start-up check was skipped because the new image was not verified yet: check soon after the verification
static bool checkAfterVerify = false;
static bool boFlag = false;           // brown-out block active
static uint32_t boTs = 0;             // Unix time of the brown-out, set at the first time sync; 0 = unknown
static bool boPowerOnCheck = false;   // power-on reset after a brown-out, judged at the first time sync
static bool p1Seen = false;

static OtaManifest manifest;
static uint8_t signature[crypto_sign_BYTES];

// Download context
static WiFiClientSecure *dlClient = NULL;
static HTTPClient *dlHttp = NULL;
static uint8_t *dlBuf = NULL;
static const esp_partition_t *dlPart = NULL;
static esp_ota_handle_t dlHandle = 0;
static bool dlHandleOpen = false;
static mbedtls_sha256_context dlSha;
static bool dlShaOpen = false;
static uint32_t dlWritten = 0;
static uint8_t dlNextPct = 25;
static uint64_t dlLastDataMs = 0;
static const void *mapPtr = NULL;
static esp_partition_mmap_handle_t mapHandle = 0;
static bool mapped = false;
static uint32_t verifyPos = 0;

static bool txCapped = false;
static wifi_power_t txSaved = WIFI_POWER_19_5dBm;

// Telegram gap watch
static uint32_t lastTelegramMs = 0;
static OtaRhythm telegramRhythm;
static uint64_t lastActivityMs = 0;

static void otaLog(int level, const char *format, ...)
{
  if( logFn == NULL ) return;
  char message[LOG_MESSAGE_SIZE];
  va_list args;
  va_start(args, format);
  logVFormat(message, sizeof(message), format, args);
  va_end(args);
  logFn(level, message);
}

static void setState(const char *format, ...)
{
  va_list args;
  va_start(args, format);
  vsnprintf(stateText, sizeof(stateText), format, args);
  va_end(args);
}

static uint64_t uptimeMs()
{
  return (uint64_t) esp_timer_get_time() / 1000ULL;
}

static uint32_t unixNow()
{
  time_t now = time(nullptr);
  return ( now >= (time_t) NTP_VALID_AFTER_S ) ? (uint32_t) now : 0;
}

static bool isDevBuild()
{
  OtaVersion v;
  return !otaParseVersion(FW_VERSION, &v);
}

// Backoff while failures > 0, else 24 h plus jitter
static void scheduleNextCheck()
{
  nextCheckMs = uptimeMs() + (uint64_t) otaNextDelaySeconds(failures, esp_random()) * 1000ULL;
}

/******************************************************************/
void otaInit(OtaLogFn log)
/*
short:      Load the settings, detect a rollback of the previous image and a pending verification
notes:      The version of a rolled back image is the NVS value pending_ver, written just before
            the boot partition was switched (the app description of the Arduino core holds no
            release version).
*******************************************************************/
{
  logFn = log;
  prefs.begin("ota", false);

  settingEnabled = prefs.getBool("enabled", true);
  String channel = prefs.getString("channel", "stable");
  // Kits that stored the old name "prerelease" keep working: it is read as "beta"
  strlcpy(settingChannel, otaChannelCanonical(channel.c_str()), sizeof(settingChannel));
  failures = prefs.getUChar("fail_n", 0);
  lastCheckS = prefs.getUInt("last_check", 0);
  prefs.getString("rolled_back_ver", rolledBackVersion, sizeof(rolledBackVersion));
  rolledBackCount = prefs.getUChar("rb_n", rolledBackVersion[0] ? 1 : 0);
  rolledBackTs = prefs.getUInt("rb_ts", 0);

  boFlag = prefs.getBool("bo_flag", false);
  boTs = prefs.getUInt("brownout_ts", 0);
  esp_reset_reason_t resetReason = esp_reset_reason();
  if( resetReason == ESP_RST_BROWNOUT ) {
    boFlag = true;
    boTs = 0; // the time is not synchronised yet, brownoutUpdate() stores it at the first sync
    prefs.putBool("bo_flag", true);
    prefs.putUInt("brownout_ts", 0);
    otaLog(OTA_LOG_WARNING, "OTA brown-out reset, no update check for 24 h");
  } else if( resetReason == ESP_RST_POWERON && boFlag ) {
    boPowerOnCheck = true;
  }

  const esp_partition_t *other = esp_ota_get_next_update_partition(NULL);
  esp_ota_img_states_t otherState;
  if( other != NULL && esp_ota_get_state_partition(other, &otherState) == ESP_OK &&
      ( otherState == ESP_OTA_IMG_ABORTED || otherState == ESP_OTA_IMG_INVALID ) ) {
    String pending = prefs.getString("pending_ver", "");
    OtaVersion pv, rv;
    if( otaParseVersion(pending.c_str(), &pv) ) {
      if( !otaParseVersion(rolledBackVersion, &rv) || otaVersionCompare(pv, rv) > 0 ) {
        strlcpy(rolledBackVersion, pending.c_str(), sizeof(rolledBackVersion));
        prefs.putString("rolled_back_ver", rolledBackVersion);
        rolledBackCount = 1;
      } else if( otaVersionCompare(pv, rv) == 0 && rolledBackCount < 255 ) {
        rolledBackCount++;
      }
      rolledBackTs = 0; // set at the first time sync
      prefs.putUChar("rb_n", rolledBackCount);
      prefs.putUInt("rb_ts", 0);
      prefs.remove("pending_ver");
      if( rolledBackCount >= OTA_ROLLBACK_MAX_AUTO ) {
        otaLog(OTA_LOG_WARNING, "OTA rollback(%s was rolled back %u times, no automatic retry; the update button installs it again)",
               rolledBackVersion, (unsigned) rolledBackCount);
      } else {
        otaLog(OTA_LOG_WARNING, "OTA rollback(%s was rolled back, automatic retry after 24 h; the update button installs it again)",
               rolledBackVersion);
      }
      setState("rolled back %s", rolledBackVersion);
    }
  }

  const esp_partition_t *running = esp_ota_get_running_partition();
  esp_ota_img_states_t runningState;
  if( running != NULL && esp_ota_get_state_partition(running, &runningState) == ESP_OK &&
      runningState == ESP_OTA_IMG_PENDING_VERIFY ) {
    pendingVerify = true;
    otaLog(OTA_LOG_INFO, "OTA new image pending verification");
  }

  scheduleNextCheck();
}

bool otaEnabled()
{
  return settingEnabled;
}

const char *otaChannel()
{
  return settingChannel;
}

void otaSaveSettings(bool enabled, const char *channel)
{
  settingEnabled = enabled;
  const char *canonical = otaChannelCanonical(channel);
  if( strcmp(canonical, settingChannel) != 0 ) { // The last check was of another channel
    latestVersion[0] = '\0';
    updateAvailable = false;
    updateBack = false;
  }
  strlcpy(settingChannel, canonical, sizeof(settingChannel));
  prefs.putBool("enabled", settingEnabled);
  prefs.putString("channel", settingChannel);
}

// Keeps the brown-out block uptime-safe: the time is only stored once it is synchronised, a
// power-on reset within 10 min after a brown-out renews the block, and after 24 h the flag is cleared.
static void brownoutUpdate(uint32_t now)
{
  if( !boFlag || now == 0 ) return;
  if( boTs == 0 ) {
    boTs = now;
    boPowerOnCheck = false;
    prefs.putUInt("brownout_ts", boTs);
    return;
  }
  if( boPowerOnCheck ) {
    boPowerOnCheck = false;
    if( otaBrownoutPowerOnRepeat(now, boTs) ) {
      boTs = now;
      prefs.putUInt("brownout_ts", boTs);
      otaLog(OTA_LOG_WARNING, "OTA power-on after brown-out, no update check for 24 h");
      return;
    }
  }
  if( now < boTs ) {
    boTs = now;
    prefs.putUInt("brownout_ts", boTs);
  } else if( now - boTs >= OTA_BROWNOUT_BLOCK_S ) {
    boFlag = false;
    boTs = 0;
    prefs.remove("bo_flag");
    prefs.remove("brownout_ts");
    otaLog(OTA_LOG_INFO, "OTA brown-out block ended");
  }
}

// Gate of a check; logs nothing. Returns false with a reason when the check must be skipped.
static bool gateOk(bool manual, const char **reason)
{
  if( isDevBuild() ) {
    *reason = "dev build";
    return false;
  }
  if( pendingVerify ) {
    *reason = otaGateName(OTA_GATE_PENDING_VERIFY);
    return false;
  }
  if( !manual && !settingEnabled ) {
    *reason = otaGateName(OTA_GATE_DISABLED);
    return false;
  }
  uint32_t now = unixNow();
  if( now == 0 ) {
    *reason = "time not synchronised";
    return false;
  }
  brownoutUpdate(now);
  OtaGate gate = otaGate(true, pendingVerify, now, lastCheckS, failures, boFlag, boTs, manual);
  if( gate != OTA_GATE_OK ) {
    *reason = otaGateName(gate);
    return false;
  }
  return true;
}

// A ceiling for update check and download: a lower level (strong signal) stays as it is
static void txCap()
{
  if( !txCapped && WiFi.getTxPower() > WIFI_POWER_11dBm ) {
    txSaved = WiFi.getTxPower();
    WiFi.setTxPower(WIFI_POWER_11dBm);
    txCapped = true;
  }
}

static void txRestore()
{
  if( txCapped ) {
    WiFi.setTxPower(txSaved);
    txCapped = false;
  }
}

// Memory and signal at the moment of a failed connection or download (#144)
static void logResources()
{
  otaLog(OTA_LOG_INFO, "OTA memory free %lu, largest block %lu, lowest %lu bytes, RSSI %d dBm",
         (unsigned long) ESP.getFreeHeap(), (unsigned long) ESP.getMaxAllocHeap(),
         (unsigned long) ESP.getMinFreeHeap(), (int) WiFi.RSSI());
}

// HTTPS client with the pinned roots; redirects are not followed (same host rule)
static void clientPrepare(WiFiClientSecure &client, HTTPClient &http, uint32_t budgetMs)
{
  client.setCACert(OTA_ROOT_CA_PEM);
  client.setHandshakeTimeout((budgetMs + 999) / 1000);
  http.setConnectTimeout(budgetMs);
  http.setTimeout(budgetMs > 65000 ? 65000 : budgetMs);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
}

// The body is read in small steps: at most maxLen bytes and within the budget, also without Content-Length
static bool fetchText(const char *url, uint32_t budgetMs, size_t maxLen, String &out, char *err, size_t errSize)
{
  if( budgetMs < 500 ) {
    snprintf(err, errSize, "timeout");
    return false;
  }
  uint64_t deadlineMs = uptimeMs() + budgetMs;
  WiFiClientSecure client;
  HTTPClient http;
  clientPrepare(client, http, budgetMs);
  http.useHTTP10(true); // plain body, no chunked encoding
  if( !http.begin(client, url) ) {
    snprintf(err, errSize, "bad URL");
    return false;
  }
  int code = http.GET();
  if( code != HTTP_CODE_OK ) {
    if( code < 0 ) snprintf(err, errSize, "connection: %s", HTTPClient::errorToString(code).c_str());
    else snprintf(err, errSize, "HTTP %d", code);
    logResources(); // While the connection still holds its memory
    http.end();
    return false;
  }
  int length = http.getSize();
  if( length >= 0 && (size_t) length > maxLen ) {
    http.end();
    snprintf(err, errSize, "invalid response size");
    return false;
  }

  Stream *stream = http.getStreamPtr();
  out = "";
  char buf[256];
  size_t received = 0;
  bool tooLong = false, timedOut = false;
  while( length < 0 || received < (size_t) length ) {
    size_t available = stream->available();
    if( available == 0 ) {
      if( !client.connected() ) break;
      if( uptimeMs() > deadlineMs ) {
        timedOut = true;
        break;
      }
      delay(10);
      continue;
    }
    size_t want = min(available, sizeof(buf));
    if( length >= 0 && want > (size_t) length - received ) want = (size_t) length - received;
    int n = stream->readBytes(buf, want);
    if( n <= 0 ) continue;
    if( received + n > maxLen ) {
      tooLong = true;
      break;
    }
    out.concat(buf, n);
    received += n;
    if( uptimeMs() > deadlineMs ) {
      timedOut = true;
      break;
    }
  }
  http.end();
  if( timedOut && !( length >= 0 && received == (size_t) length ) ) {
    snprintf(err, errSize, "timeout");
    return false;
  }
  bool ok = !tooLong && received > 0 && ( length < 0 || received == (size_t) length );
  if( !ok ) snprintf(err, errSize, "invalid response size");
  return ok;
}

static bool parseManifest(const String &body, OtaManifest *m, char *err, size_t errSize,
                          OtaManifestResult *result)
{
  JsonDocument doc;
  if( deserializeJson(doc, body) != DeserializationError::Ok ) {
    snprintf(err, errSize, "manifest is not JSON");
    return false;
  }
  const char *version = doc["version"] | "";
  const char *minUpgrade = doc["min_upgrade_from"] | "";

  const char *hw[8];
  size_t hwCount = 0;
  for( JsonVariantConst item : doc["hardware_revisions"].as<JsonArrayConst>() ) {
    if( hwCount < 8 && item.is<const char *>() ) hw[hwCount++] = item.as<const char *>();
  }

  // The button always installs the newest version, also one that was rolled back before
  bool blocked = !checkManual && otaRollbackBlocked(rolledBackVersion[0] != '\0', rolledBackCount, rolledBackTs, unixNow());
  *result = otaManifestDecide(FW_VERSION, version, otaHardwareListed(hw, hwCount, HW_REVISION),
                              minUpgrade, blocked ? rolledBackVersion : NULL,
                              strcmp(settingChannel, "beta") == 0, checkManual);
  strlcpy(m->version, version, sizeof(m->version));
  if( *result != OTA_MANIFEST_NEWER ) return true;

  const char *url = NULL, *sha = NULL;
  uint32_t size = 0;
  for( JsonVariantConst file : doc["files"].as<JsonArrayConst>() ) {
    if( strcmp(file["name"] | "", OTA_APP_FILE) == 0 ) {
      url = file["url"] | (const char *) NULL;
      sha = file["sha256"] | (const char *) NULL;
      size = file["size"] | 0;
      break;
    }
  }
  const char *sigUrl = doc["signature"]["url"] | (const char *) NULL;
  const char *sigSha = doc["signature"]["sha256"] | (const char *) NULL;

  if( url == NULL || sha == NULL || size == 0 || sigUrl == NULL || sigSha == NULL ) {
    snprintf(err, errSize, "manifest incomplete");
    return false;
  }
  if( !otaUrlAllowed(url, OTA_HOST) || !otaUrlAllowed(sigUrl, OTA_HOST) ||
      strlen(url) >= sizeof(m->url) || strlen(sigUrl) >= sizeof(m->sigUrl) ) {
    snprintf(err, errSize, "URL not https on %s", OTA_HOST);
    return false;
  }
  if( !otaParseSha256(sha, m->sha256) || !otaParseSha256(sigSha, m->sigSha256) ) {
    snprintf(err, errSize, "invalid sha256 in manifest");
    return false;
  }
  strlcpy(m->url, url, sizeof(m->url));
  strlcpy(m->sigUrl, sigUrl, sizeof(m->sigUrl));
  m->size = size;
  return true;
}

static void checkFailed(const char *reason)
{
  if( failures < OTA_FAILURES_MAX ) failures++;
  prefs.putUChar("fail_n", failures);
  setState("failed: %s", reason);
  otaLog(OTA_LOG_ERROR, "OTA failure(%s), backoff %lu min", reason, (unsigned long)(otaBackoffSeconds(failures) / 60));
  txRestore();
  state = OTA_IDLE;
}

// Manifest check within budgetMs. Leaves state OTA_WAIT_START when an update was accepted.
static void runCheck(uint32_t budgetMs)
{
  sketchFreeNetworkMemory();
  uint64_t startMs = uptimeMs();
  char err[48] = "";
  char url[96];
  snprintf(url, sizeof(url), OTA_BASE_URL "%s.json", settingChannel);

  otaLog(OTA_LOG_INFO, "OTA check start (%s)", settingChannel);
  setState("checking");
  lastCheckS = unixNow();
  prefs.putUInt("last_check", lastCheckS); // before the request: a reboot loop cannot hammer the server
  scheduleNextCheck();

  txCap();
  String body;
  uint32_t spent = (uint32_t)(uptimeMs() - startMs);
  bool ok = fetchText(url, budgetMs > spent ? budgetMs - spent : 0, OTA_MANIFEST_MAX, body, err, sizeof(err));
  txRestore();
  lastActivityMs = uptimeMs();
  if( !ok ) {
    checkFailed(err);
    return;
  }

  OtaManifestResult result;
  OtaManifest m;
  memset(&m, 0, sizeof(m));
  if( !parseManifest(body, &m, err, sizeof(err), &result) ) {
    checkFailed(err);
    return;
  }
  otaLog(OTA_LOG_INFO, "OTA manifest %s (running %s)", m.version, FW_VERSION);

  failures = 0;
  prefs.putUChar("fail_n", 0);
  scheduleNextCheck(); // success: back to the normal schedule

  bool versionKnown = ( result == OTA_MANIFEST_NEWER || result == OTA_MANIFEST_BACK_FROM_BETA || result == OTA_MANIFEST_NOT_NEWER ||
                        result == OTA_MANIFEST_BELOW_MIN_UPGRADE || result == OTA_MANIFEST_ROLLED_BACK );
  strlcpy(latestVersion, versionKnown ? m.version : "", sizeof(latestVersion));
  updateAvailable = ( result == OTA_MANIFEST_NEWER || result == OTA_MANIFEST_BACK_FROM_BETA );
  updateBack = ( result == OTA_MANIFEST_BACK_FROM_BETA );
  if( !updateAvailable ) {
    setState("%s", otaManifestResultName(result));
    otaLog(result == OTA_MANIFEST_BELOW_MIN_UPGRADE ? OTA_LOG_WARNING : OTA_LOG_INFO,
           "OTA no update: %s", otaManifestResultName(result));
    state = OTA_IDLE;
    return;
  }

  manifest = m;
  if( checkManual ) { // The check button only looks; the update button installs
    if( updateBack ) {
      setState("%s available (back from beta %s)", manifest.version, FW_VERSION);
      otaLog(OTA_LOG_INFO, "OTA %s available, back from beta %s (%s channel), waiting for the update button",
             manifest.version, FW_VERSION, settingChannel);
    } else {
      setState("update %s available", manifest.version);
      otaLog(OTA_LOG_INFO, "OTA update %s available (%s channel), waiting for the update button", manifest.version, settingChannel);
    }
    state = OTA_IDLE;
    return;
  }
  setState("update %s found", manifest.version);
  nextTryMs = 0;
  state = OTA_WAIT_START;
}

void otaBootCheck()
{
  const char *reason = NULL;
  if( !settingEnabled ) {
    otaLog(OTA_LOG_INFO, "OTA check skip(%s)", otaGateName(OTA_GATE_DISABLED));
    setState("auto-update off");
    return;
  }
  if( isDevBuild() ) {
    otaLog(OTA_LOG_INFO, "OTA check skip(dev build)");
    setState("dev build, no updates");
    return;
  }
  if( pendingVerify ) {
    otaLog(OTA_LOG_INFO, "OTA check skip(%s)", otaGateName(OTA_GATE_PENDING_VERIFY));
    setState("skipped: %s", otaGateName(OTA_GATE_PENDING_VERIFY));
    checkAfterVerify = true;
    return;
  }

  // The TLS certificate check needs the time: wait for SNTP inside the budget
  uint64_t startMs = uptimeMs();
  while( unixNow() == 0 && uptimeMs() - startMs < OTA_CHECK_BUDGET_MS ) {
    delay(100);
  }
  if( !gateOk(false, &reason) ) {
    otaLog(OTA_LOG_INFO, "OTA check skip(%s)", reason);
    setState("skipped: %s", reason);
    return;
  }
  uint32_t spent = (uint32_t)(uptimeMs() - startMs);
  checkManual = false;
  runCheck(OTA_CHECK_BUDGET_MS > spent ? OTA_CHECK_BUDGET_MS - spent : 0);
}

bool otaIsIdle()
{
  return state == OTA_IDLE && !manualPending;
}

bool otaIsInstalling()
{
  return state != OTA_IDLE;
}

bool otaRequestManualCheck(const char **message)
{
  if( state != OTA_IDLE || manualPending ) {
    *message = "busy";
    return false;
  }
  if( WiFi.status() != WL_CONNECTED ) {
    *message = "no WiFi";
    return false;
  }
  const char *reason = NULL;
  if( !gateOk(true, &reason) ) {
    *message = reason;
    otaLog(OTA_LOG_INFO, "OTA check skip(%s)", reason);
    return false;
  }
  manualPending = true;
  setState("check queued");
  *message = "check queued";
  return true;
}

bool otaRequestInstall(const char **message)
{
  if( state != OTA_IDLE || manualPending ) {
    *message = "busy";
    return false;
  }
  if( !updateAvailable || manifest.version[0] == '\0' ) {
    *message = "no update known; check for an update first";
    return false;
  }
  if( WiFi.status() != WL_CONNECTED ) {
    *message = "no WiFi";
    return false;
  }
  const char *reason = NULL;
  if( !gateOk(true, &reason) ) {
    *message = reason;
    otaLog(OTA_LOG_INFO, "OTA install skip(%s)", reason);
    return false;
  }
  otaLog(OTA_LOG_INFO, "OTA install %s requested", manifest.version);
  setState("update %s found", manifest.version);
  nextTryMs = 0;
  state = OTA_WAIT_START;
  *message = "update started";
  return true;
}

static void closeMap()
{
  if( mapped ) {
    esp_partition_munmap(mapHandle);
    mapped = false;
  }
}

static void downloadCleanup()
{
  closeMap();
  if( dlHandleOpen ) {
    esp_ota_abort(dlHandle);
    dlHandleOpen = false;
  }
  if( dlShaOpen ) {
    mbedtls_sha256_free(&dlSha);
    dlShaOpen = false;
  }
  if( dlHttp != NULL ) {
    dlHttp->end();
    delete dlHttp;
    dlHttp = NULL;
  }
  if( dlClient != NULL ) {
    delete dlClient;
    dlClient = NULL;
  }
  if( dlBuf != NULL ) {
    free(dlBuf);
    dlBuf = NULL;
  }
  txRestore();
  lastActivityMs = uptimeMs();
}

// Any failure leaves the running slot and otadata untouched
static void downloadFailed(const char *reason)
{
  logResources(); // Before the buffers are freed
  downloadCleanup();
  checkFailed(reason);
}

static void startDownload()
{
  char err[48] = "";
  // Never while the running image is unverified: esp_ota_begin() would erase the rollback slot
  if( pendingVerify ) {
    otaLog(OTA_LOG_WARNING, "OTA download skip(%s)", otaGateName(OTA_GATE_PENDING_VERIFY));
    setState("skipped: %s", otaGateName(OTA_GATE_PENDING_VERIFY));
    state = OTA_IDLE;
    return;
  }
  otaLog(OTA_LOG_INFO, "OTA download start %s (%lu bytes)", manifest.version, (unsigned long) manifest.size);
  setState("downloading 0%%");
  sketchFreeNetworkMemory();
  prefs.remove("pending_ver");
  txCap();

  String sig;
  if( !fetchText(manifest.sigUrl, OTA_FETCH_BUDGET_MS, crypto_sign_BYTES, sig, err, sizeof(err)) ) {
    downloadFailed(err);
    return;
  }
  uint8_t digest[32];
  mbedtls_sha256((const uint8_t *) sig.c_str(), sig.length(), digest, 0);
  if( sig.length() != crypto_sign_BYTES || memcmp(digest, manifest.sigSha256, 32) != 0 ) {
    downloadFailed("signature file sha256 mismatch");
    return;
  }
  memcpy(signature, sig.c_str(), crypto_sign_BYTES);

  dlPart = esp_ota_get_next_update_partition(NULL);
  if( dlPart == NULL || manifest.size > dlPart->size ) {
    downloadFailed("image larger than the slot");
    return;
  }

  dlClient = new WiFiClientSecure();
  dlHttp = new HTTPClient();
  dlBuf = (uint8_t *) malloc(OTA_CHUNK_SIZE);
  if( dlClient == NULL || dlHttp == NULL || dlBuf == NULL ) {
    downloadFailed("out of memory");
    return;
  }
  clientPrepare(*dlClient, *dlHttp, OTA_FETCH_BUDGET_MS);
  dlHttp->useHTTP10(true); // plain body, no chunked encoding
  dlHttp->setTimeout(5000);
  if( !dlHttp->begin(*dlClient, manifest.url) ) {
    downloadFailed("bad URL");
    return;
  }
  int code = dlHttp->GET();
  if( code != HTTP_CODE_OK ) {
    if( code < 0 ) snprintf(err, sizeof(err), "connection: %s", HTTPClient::errorToString(code).c_str());
    else snprintf(err, sizeof(err), "HTTP %d", code);
    downloadFailed(err);
    return;
  }
  if( dlHttp->getSize() != (int) manifest.size ) {
    downloadFailed("size differs from manifest");
    return;
  }
  // Sequential writes: erased per sector while writing, no long erase of the whole slot
  if( esp_ota_begin(dlPart, OTA_WITH_SEQUENTIAL_WRITES, &dlHandle) != ESP_OK ) {
    downloadFailed("esp_ota_begin failed");
    return;
  }
  dlHandleOpen = true;
  mbedtls_sha256_init(&dlSha);
  mbedtls_sha256_starts(&dlSha, 0);
  dlShaOpen = true;
  dlWritten = 0;
  dlNextPct = 25;
  dlLastDataMs = uptimeMs();
  nextTryMs = 0;
  state = OTA_DOWNLOADING;
}

static void downloadStep()
{
  uint64_t now = uptimeMs();
  if( now < nextTryMs ) return;
  if( WiFi.status() != WL_CONNECTED ) {
    downloadFailed("WiFi lost");
    return;
  }

  Stream *stream = dlHttp->getStreamPtr();
  size_t available = stream->available();
  if( available == 0 ) {
    if( !dlClient->connected() ) downloadFailed("connection closed early");
    else if( now - dlLastDataMs > OTA_STALL_MS ) downloadFailed("download stalled");
    return;
  }

  size_t want = min((size_t) OTA_CHUNK_SIZE, (size_t)(manifest.size - dlWritten));
  if( want > available ) want = available;
  int n = stream->readBytes(dlBuf, want);
  if( n <= 0 ) return;
  if( esp_ota_write(dlHandle, dlBuf, n) != ESP_OK ) {
    downloadFailed("flash write failed");
    return;
  }
  mbedtls_sha256_update(&dlSha, dlBuf, n);
  dlWritten += n;
  dlLastDataMs = now;
  nextTryMs = now + OTA_CHUNK_PAUSE_MS;

  uint8_t pct = (uint8_t)((uint64_t) dlWritten * 100ULL / manifest.size);
  setState("downloading %u%%", pct);
  if( pct >= dlNextPct ) {
    otaLog(OTA_LOG_INFO, "OTA download progress %u%%", pct);
    dlNextPct += 25;
  }
  if( dlWritten < manifest.size ) return;

  uint8_t digest[32];
  mbedtls_sha256_finish(&dlSha, digest);
  mbedtls_sha256_free(&dlSha);
  dlShaOpen = false;
  dlHttp->end();
  delete dlHttp;
  dlHttp = NULL;
  delete dlClient;
  dlClient = NULL;
  free(dlBuf);
  dlBuf = NULL;
  txRestore();

  if( memcmp(digest, manifest.sha256, 32) != 0 ) {
    downloadFailed("sha256 mismatch");
    return;
  }
  esp_err_t endErr = esp_ota_end(dlHandle);
  dlHandleOpen = false;
  if( endErr != ESP_OK ) {
    downloadFailed("image rejected by esp_ota_end");
    return;
  }
  if( esp_partition_mmap(dlPart, 0, manifest.size, ESP_PARTITION_MMAP_DATA, &mapPtr, &mapHandle) != ESP_OK ) {
    downloadFailed("cannot map the slot");
    return;
  }
  mapped = true;
  mbedtls_sha256_init(&dlSha);
  mbedtls_sha256_starts(&dlSha, 0);
  dlShaOpen = true;
  verifyPos = 0;
  setState("verifying");
  state = OTA_VERIFY_HASH;
}

// SHA-256 over the content of the slot, in steps
static void verifyHashStep()
{
  uint32_t n = min((uint32_t) OTA_VERIFY_STEP, manifest.size - verifyPos);
  mbedtls_sha256_update(&dlSha, (const uint8_t *) mapPtr + verifyPos, n);
  verifyPos += n;
  if( verifyPos < manifest.size ) return;

  uint8_t digest[32];
  mbedtls_sha256_finish(&dlSha, digest);
  mbedtls_sha256_free(&dlSha);
  dlShaOpen = false;
  if( memcmp(digest, manifest.sha256, 32) != 0 ) {
    downloadFailed("slot sha256 mismatch");
    return;
  }
  otaLog(OTA_LOG_INFO, "OTA sha256 ok");
  state = OTA_VERIFY_SIGNATURE;
}

// Ed25519 over the slot content (one shot: the flash is memory mapped); then switch the slot
static void verifySignatureStep()
{
  if( crypto_sign_verify_detached(signature, (const unsigned char *) mapPtr, manifest.size,
                                  OTA_SIGNING_PUBLIC_KEY) != 0 ) {
    otaLog(OTA_LOG_ERROR, "OTA signature FAILED");
    downloadFailed("signature FAILED");
    return;
  }
  otaLog(OTA_LOG_INFO, "OTA signature ok");
  closeMap();

  prefs.putString("pending_ver", manifest.version);
  if( esp_ota_set_boot_partition(dlPart) != ESP_OK ) {
    prefs.remove("pending_ver");
    downloadFailed("set boot partition failed");
    return;
  }
  failures = 0;
  prefs.putUChar("fail_n", 0);
  setState("update %s installed, reboot", manifest.version);
  state = OTA_REBOOT_WAIT;
}

// Cancel the rollback only with WiFi and (a P1 telegram or MQTT) within 5 min
static void pendingVerifyStep(bool mqttConnected)
{
  if( WiFi.status() == WL_CONNECTED && ( p1Seen || mqttConnected ) ) {
    esp_ota_mark_app_valid_cancel_rollback();
    pendingVerify = false;
    prefs.remove("pending_ver");
    if( rolledBackVersion[0] != '\0' ) { // This version works, so the earlier rollback no longer blocks anything
      rolledBackVersion[0] = '\0';
      rolledBackCount = 0;
      rolledBackTs = 0;
      prefs.remove("rolled_back_ver");
      prefs.remove("rb_n");
      prefs.remove("rb_ts");
    }
    otaLog(OTA_LOG_INFO, "OTA valid, firmware %s kept", FW_VERSION);
    if( checkAfterVerify ) { // Otherwise a kit that just updated would look for the next version only after 24 h
      checkAfterVerify = false;
      nextCheckMs = uptimeMs() + OTA_AFTER_VERIFY_DELAY_MS;
      otaLog(OTA_LOG_INFO, "OTA check planned in %lu s", (unsigned long) ( OTA_AFTER_VERIFY_DELAY_MS / 1000UL ));
    }
    return;
  }
  if( uptimeMs() > OTA_PENDING_LIMIT_MS ) {
    otaLog(OTA_LOG_ERROR, "OTA rollback(no WiFi and P1 or MQTT within 5 min)");
    delay(100);
    esp_ota_mark_app_invalid_rollback_and_reboot();
  }
}

void otaStep(bool mqttConnected, bool publishBusy, bool p1Partial)
{
  if( pendingVerify ) pendingVerifyStep(mqttConnected);
  brownoutUpdate(unixNow());
  if( rolledBackVersion[0] != '\0' && rolledBackTs == 0 ) {
    uint32_t t = unixNow();
    if( t != 0 ) {
      rolledBackTs = t;
      prefs.putUInt("rb_ts", rolledBackTs);
    }
  }

  uint64_t now = uptimeMs();
  bool idle = !publishBusy && !p1Partial;

  switch( state ) {
    case OTA_IDLE: {
      bool due = manualPending || ( settingEnabled && now >= nextCheckMs );
      if( !due || now < nextTryMs || WiFi.status() != WL_CONNECTED ) return;
      if( !idle ) {
        nextTryMs = now + OTA_RETRY_MS;
        return;
      }
      // Not together with an MQTT TLS handshake or another heavy step (#127)
      if( !heavyGate.allow(millis()) ) return;
      bool manual = manualPending;
      manualPending = false;
      checkManual = manual;
      const char *reason = NULL;
      if( !gateOk(manual, &reason) ) {
        otaLog(OTA_LOG_INFO, "OTA check skip(%s)", reason);
        setState("skipped: %s", reason);
        scheduleNextCheck();
        return;
      }
      heavyGate.start(millis());
      runCheck(OTA_CHECK_BUDGET_MS);
      heavyGate.done(millis());
      break;
    }

    case OTA_WAIT_START:
      if( now < nextTryMs ) return;
      if( WiFi.status() != WL_CONNECTED ) {
        checkFailed("WiFi lost");
        return;
      }
      if( !idle ) {
        nextTryMs = now + OTA_START_RETRY_MS;
        return;
      }
      startDownload();
      break;

    case OTA_DOWNLOADING:
      downloadStep();
      break;

    case OTA_VERIFY_HASH:
      verifyHashStep();
      break;

    case OTA_VERIFY_SIGNATURE:
      verifySignatureStep();
      break;

    case OTA_REBOOT_WAIT:
      if( !sketchFlushBeforeRestart() || p1Partial ) return;
      otaLog(OTA_LOG_INFO, "OTA reboot into %s", manifest.version);
      delay(200);
      WiFi.disconnect(true, false); // Tell the router the association ends (keeps the stored WiFi)
      delay(300);
      ESP.restart();
      break;
  }
}

void otaNotifyTelegram()
{
  p1Seen = true;
  uint32_t now = millis();
  if( lastTelegramMs != 0 ) {
    uint32_t gap = now - lastTelegramMs;
    bool watching = ( state != OTA_IDLE ) || ( uptimeMs() - lastActivityMs < OTA_GAP_WATCH_MS );
    uint32_t interval = telegramRhythm.interval_ms;
    if( telegramRhythm.note(gap) && watching ) {
      otaLog(OTA_LOG_WARNING, "OTA gap %lu ms (interval %lu ms)", (unsigned long) gap, (unsigned long) interval);
    }
  }
  lastTelegramMs = now;
}

String otaStatusJson()
{
  String json = "{\"enabled\":";
  json += settingEnabled ? "true" : "false";
  json += ",\"channel\":\"";
  json += settingChannel;
  json += "\",\"last_check\":";
  json += lastCheckS;
  json += ",\"latest\":\"";
  json += latestVersion;
  json += "\",\"available\":";
  json += updateAvailable ? "true" : "false";
  json += ",\"back_from_beta\":";
  json += ( updateAvailable && updateBack ) ? "true" : "false";
  json += ",\"busy\":";
  json += ( state != OTA_IDLE || manualPending ) ? "true" : "false";
  json += ",\"state\":\"";
  for( const char *c = stateText; *c != '\0'; c++ ) {
    if( *c == '"' || *c == '\\' ) {
      json += '\\';
      json += *c;
    } else if( (unsigned char) *c < 0x20 ) {
      char esc[7];
      snprintf(esc, sizeof(esc), "\\u%04x", (unsigned) *c);
      json += esc;
    } else {
      json += *c;
    }
  }
  json += "\"}";
  return json;
}

bool otaPendingVerify()
{
  return pendingVerify;
}

uint32_t otaPendingLimitMs()
{
  return OTA_PENDING_LIMIT_MS;
}

void otaRollbackNow()
{
  otaLog(OTA_LOG_ERROR, "OTA rollback(no WiFi within %lu min)", (unsigned long) ( OTA_PENDING_LIMIT_MS / 60000UL ));
  delay(100);
  esp_ota_mark_app_invalid_rollback_and_reboot();
}
