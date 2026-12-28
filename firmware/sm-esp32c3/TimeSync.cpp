// SNTP client with drift monitoring, see TimeSync.h and docs/design/2026-12-02-ntp-time-sync.md.
#include "LogFormat.h"
#include "TimeSync.h"

#if defined(ARDUINO) || defined(ESP_PLATFORM)

#include <Preferences.h>
#include <WiFi.h>
#include <sys/time.h>
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_random.h"

#define TS_NAMESPACE        "time"
#define TS_VALID_AFTER_S    1767225600UL // 2026-01-01 00:00:00 UTC
#define TS_STEP_US          1000000LL    // |offset| >= 1 s: step, below: slew
#define TS_CONFIRM_US       2000000LL    // |offset| > 2 s: confirming sync
#define TS_CONFIRM_DELAY_MS 10000UL
#define TS_TIMEOUT_MS       5000UL       // A sync attempt counts as failed when no answer arrives within this

#ifndef TIMESYNC_SIMULATED_DRIFT_PPM
#define TIMESYNC_SIMULATED_DRIFT_PPM 0
#endif

static const char *defaultServers[3] = { "pool.ntp.org", "time.google.com", "time.cloudflare.com" };

static TimeSyncLogFn logCb = NULL;
static char servers[3][48];
static char zoneName[32] = TIMESYNC_DEFAULT_ZONE;
static const char *zonePosix = TIMESYNC_CET;
static uint8_t serverIndex = 0;
static bool sntpRunning = false;
static bool pausedNow = false;

// Written by the sync hook (tcpip thread), read by the loop
static volatile uint32_t hookSeq = 0;       // Counts completed syncs
static volatile int64_t hookOffsetUs = 0;   // Offset measured at the last sync (with simulated drift)
static volatile bool hookStepped = false;
static volatile uint32_t hookUnix = 0;      // UTC s at the last sync, after the correction
static volatile int64_t hookMonoUs = 0;     // esp_timer time of the last sync, 0 = none
static volatile float driftPpm = 0;
static volatile bool driftKnown = false;
static volatile uint32_t intervalS = TIMESYNC_FIRST_INTERVAL_S;
static volatile bool lastOk = false;        // Last sync succeeded (cleared by a failure)
static volatile bool firstSyncDone = false;
static int64_t correctionMonoUs = 0;        // Clock was last corrected at this esp_timer time (hook only)

// State of the loop
static uint32_t seenSeq = 0;
static uint32_t deadlineMs = 0;
static bool deadlineActive = false;
static uint8_t failures = 0;
static bool retryPending = false;
static uint32_t retryAtMs = 0;
static bool confirmPending = false;
static uint32_t confirmAtMs = 0;
static bool reportedSynced = false;

#define TS_DRIFT_MIN_DT_S 300 // Shortest time between two syncs that gives a usable drift estimate

static void tsLog(int level, const char *format, ...)
{
  char message[LOG_MESSAGE_SIZE];
  va_list args;
  va_start(args, format);
  logVFormat(message, sizeof(message), format, args);
  va_end(args);
  if( logCb ) logCb(level, message);
}

static bool reached(uint32_t now, uint32_t at)
{
  return (int32_t) ( now - at ) >= 0;
}

// Called by lwIP with the NTP time before the clock is touched. Only stores results and corrects
// the clock: no logging, nothing that blocks.
extern "C" void sntp_sync_time(struct timeval *tv)
{
  int64_t monoUs = esp_timer_get_time();
  struct timeval now;
  gettimeofday(&now, NULL);
  int64_t nowUs = (int64_t) now.tv_sec * 1000000LL + now.tv_usec;
  int64_t ntpUs = (int64_t) tv->tv_sec * 1000000LL + tv->tv_usec;
  int64_t realOffsetUs = ntpUs - nowUs;

  // Simulated drift: the clock reading runs ahead of the real clock since the last correction
  int64_t simUs = 0;
  if( TIMESYNC_SIMULATED_DRIFT_PPM != 0 && correctionMonoUs != 0 ) {
    simUs = (int64_t) ( (double) ( monoUs - correctionMonoUs ) * (double) TIMESYNC_SIMULATED_DRIFT_PPM / 1e6 );
  }
  int64_t offsetUs = realOffsetUs - simUs;
  bool stepped = ( realOffsetUs >= TS_STEP_US || realOffsetUs <= -TS_STEP_US );

  if( stepped ) {
    settimeofday(tv, NULL);
  } else {
    struct timeval delta;
    delta.tv_sec = (time_t) ( realOffsetUs / 1000000LL );
    delta.tv_usec = (suseconds_t) ( realOffsetUs % 1000000LL );
    adjtime(&delta, NULL);
  }

  // Drift: only against a previous good sync
  double offsetS = (double) offsetUs / 1e6;
  // Not after a step (the offset then says nothing about the drift) and not over a short interval
  // (a few ms of network jitter over seconds would look like hundreds of ppm).
  if( lastOk && hookMonoUs != 0 && !hookStepped ) {
    double dt = (double) ( monoUs - hookMonoUs ) / 1e6;
    if( dt >= (double) TS_DRIFT_MIN_DT_S ) {
      double inst = offsetS / dt * 1e6;
      bool big = ( offsetUs > TS_CONFIRM_US || offsetUs < -TS_CONFIRM_US );
      driftPpm = ( driftKnown && !big ) ? (float) ( 0.5 * driftPpm + 0.5 * inst ) : (float) inst;
      driftKnown = true;
    }
  }
  uint32_t interval = timeSyncNextIntervalSeconds(driftKnown, driftPpm, esp_random());
  intervalS = interval;
  esp_sntp_set_sync_interval((uint32_t) interval * 1000UL);

  correctionMonoUs = monoUs;
  hookOffsetUs = offsetUs;
  hookStepped = stepped;
  hookUnix = (uint32_t) tv->tv_sec;
  hookMonoUs = monoUs;
  lastOk = true;
  firstSyncDone = true;
  hookSeq = hookSeq + 1;
}

// The NTP server name is resolved first and the SNTP client gets the IP address (a DNS problem then
// shows up as such and does not hide inside the SNTP client). The lookup in the background runs in a
// small task, so loop() (P1 telegrams) is never blocked by a slow DNS server.
static IPAddress cachedIp;
static uint8_t cachedIdx = 255;             // Server index the cached address belongs to, 255 = none
static volatile uint8_t resolveState = 0;   // 0 idle, 1 running, 2 resolved, 3 failed
static volatile uint8_t resolveIdx = 0;
static volatile uint32_t resolvedIp = 0;

static void startSntpIp(const IPAddress &ip)
{
  if( sntpRunning ) esp_sntp_stop();
  ip_addr_t addr;
  IP_ADDR4(&addr, ip[0], ip[1], ip[2], ip[3]);
  esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
  esp_sntp_setserver(0, &addr);
  esp_sntp_set_sync_interval((uint32_t) intervalS * 1000UL);
  esp_sntp_init();
  sntpRunning = true;
}

static void resolveTask(void *arg)
{
  uint8_t idx = (uint8_t) (uintptr_t) arg;
  IPAddress ip;
  bool ok = ( WiFi.hostByName(servers[idx], ip) == 1 );
  resolvedIp = ok ? (uint32_t) ip : 0;
  resolveIdx = idx;
  resolveState = ok ? 2 : 3;
  vTaskDelete(NULL);
}

// Start the client for servers[serverIndex] without blocking: with a known address at once, otherwise
// after the lookup in the background (handled in timeSyncLoop()).
static void startSntp()
{
  if( cachedIdx == serverIndex ) {
    startSntpIp(cachedIp);
    return;
  }
  if( sntpRunning ) {
    esp_sntp_stop();
    sntpRunning = false;
  }
  if( resolveState != 1 ) {
    resolveState = 1;
    if( xTaskCreate(resolveTask, "ntpdns", 4096, (void *) (uintptr_t) serverIndex, 1, NULL) != pdPASS ) {
      resolveState = 3;
      resolveIdx = serverIndex;
    }
  }
}

// Start-up: resolve in the calling task (setup() waits anyway). False when the name does not resolve.
static bool startSntpBlocking()
{
  IPAddress ip;
  if( WiFi.hostByName(servers[serverIndex], ip) != 1 ) {
    cachedIdx = 255;
    return false;
  }
  cachedIp = ip;
  cachedIdx = serverIndex;
  tsLog(1, "NTP server %s is %s", servers[serverIndex], ip.toString().c_str());
  startSntpIp(ip);
  return true;
}

static void stopSntp()
{
  if( sntpRunning ) esp_sntp_stop();
  sntpRunning = false;
}

static uint32_t maxAgeNow()
{
  return timeSyncMaxAgeSeconds(driftKnown ? driftPpm : 0);
}

bool timeSynced()
{
  int64_t mono = hookMonoUs;
  if( !lastOk || mono == 0 ) return false;
  if( (uint32_t) time(nullptr) < TS_VALID_AFTER_S ) return false;
  return (uint64_t) ( esp_timer_get_time() - mono ) / 1000000ULL <= maxAgeNow();
}

bool timeSyncKeep(uint32_t *ageS, float *ppm, bool *ppmKnown)
{
  if( !timeSynced() ) return false;
  *ageS = (uint32_t) ( ( esp_timer_get_time() - hookMonoUs ) / 1000000LL );
  *ppm = driftPpm;
  *ppmKnown = driftKnown;
  return true;
}

void timeSyncRestore(uint32_t ageS, float ppm, bool ppmKnown)
{
  uint32_t now = (uint32_t) time(nullptr);
  if( now < TS_VALID_AFTER_S ) return; // The clock did not run on
  driftPpm = ppm;
  driftKnown = ppmKnown;
  hookMonoUs = esp_timer_get_time() - (int64_t) ageS * 1000000LL; // Negative right after a start
  hookUnix = now - ageS;
  hookStepped = true; // No drift estimate over the restart
  lastOk = true;
  firstSyncDone = true;
}

uint32_t timeSyncUnix()
{
  return timeSynced() ? (uint32_t) time(nullptr) : 0;
}

bool timeSyncLocalIso(char *buf, size_t size)
{
  if( !timeSynced() ) {
    if( size > 0 ) buf[0] = '\0';
    return false;
  }
  return timeSyncFormatIso(buf, size, (uint32_t) time(nullptr), zonePosix);
}

bool timeSyncLocalIsoAt(char *buf, size_t size, uint32_t unixTime)
{
  if( !timeSynced() ) {
    if( size > 0 ) buf[0] = '\0';
    return false;
  }
  return timeSyncFormatIso(buf, size, unixTime, zonePosix);
}

void timeSyncBegin(TimeSyncLogFn logFn)
{
  logCb = logFn;
  for( int i = 0; i < 3; i++ ) strlcpy(servers[i], defaultServers[i], sizeof(servers[i]));

  Preferences prefs;
  if( prefs.begin(TS_NAMESPACE, true) ) {
    const char *keys[3] = { "srv1", "srv2", "srv3" };
    for( int i = 0; i < 3; i++ ) {
      String value = prefs.getString(keys[i], "");
      if( value.length() > 0 ) strlcpy(servers[i], value.c_str(), sizeof(servers[i]));
    }
    String tz = prefs.getString("tz", TIMESYNC_DEFAULT_ZONE);
    prefs.end();
    const char *posix = timeSyncZonePosix(tz.c_str());
    if( posix ) {
      strlcpy(zoneName, tz.c_str(), sizeof(zoneName));
      zonePosix = posix;
    } else {
      tsLog(1, "Unknown time zone '%s', using %s", tz.c_str(), TIMESYNC_DEFAULT_ZONE);
    }
  } else {
    prefs.end();
  }
  setenv("TZ", zonePosix, 1);
  tzset();

  tsLog(1, "Time sync: zone %s, servers %s, %s, %s", zoneName, servers[0], servers[1], servers[2]);
#if TIMESYNC_SIMULATED_DRIFT_PPM != 0
  tsLog(1, "Time sync: simulated drift %d ppm", (int) TIMESYNC_SIMULATED_DRIFT_PPM);
#endif
  // SNTP is started by timeSyncStartup(), after DNS works
}

static void (*waitHook)(void) = NULL;

void timeSyncSetWaitHook(void (*hook)(void))
{
  waitHook = hook;
}

static void waitMs(uint32_t ms)
{
  uint32_t t = millis();
  do {
    if( waitHook != NULL ) waitHook();
    delay(50);
  } while( millis() - t < ms );
}

bool timeSyncStartup(uint32_t dnsMs, uint32_t attemptMs)
{
  uint32_t t0 = millis();

  // 1. DNS: the NTP names (and the MQTT host later) must resolve before anything else is tried
  bool dnsOk = false;
  IPAddress ip;
  uint8_t tries = 0;
  while( !dnsOk && millis() - t0 < dnsMs ) {
    tries++;
    for( int i = 0; i < 3 && !dnsOk; i++ ) {
      uint8_t idx = ( serverIndex + i ) % 3;
      if( WiFi.hostByName(servers[idx], ip) == 1 ) {
        dnsOk = true;
        serverIndex = idx;
      }
    }
    if( !dnsOk ) waitMs(500);
  }
  if( dnsOk ) {
    tsLog(1, "DNS works (%s is %s) after %lu ms", servers[serverIndex], ip.toString().c_str(),
          (unsigned long) ( millis() - t0 ) );
  } else {
    tsLog(2, "DNS did not answer within %lu s (DNS server %s), continuing", (unsigned long) ( dnsMs / 1000UL ),
          WiFi.dnsIP().toString().c_str());
  }

  // 2. NTP: one short attempt per server, so a silent server does not hold up the start
  uint32_t seq = hookSeq;
  for( int attempt = 0; attempt < 3 && !timeSynced(); attempt++ ) {
    if( !startSntpBlocking() ) {
      tsLog(2, "Could not resolve %s, trying %s", servers[serverIndex], servers[( serverIndex + 1 ) % 3]);
      serverIndex = ( serverIndex + 1 ) % 3;
      continue;
    }
    deadlineMs = millis() + TS_TIMEOUT_MS;
    deadlineActive = true;
    uint32_t t1 = millis();
    while( !timeSynced() && millis() - t1 < attemptMs ) {
      timeSyncLoop(false); // handles the result of the hook and logs it
      if( waitHook != NULL ) waitHook();
      delay(50);
    }
    if( !timeSynced() && attempt < 2 ) {
      stopSntp();
      tsLog(2, "No NTP answer from %s within %lu s, trying %s", servers[serverIndex],
            (unsigned long) ( attemptMs / 1000UL ), servers[( serverIndex + 1 ) % 3]);
      serverIndex = ( serverIndex + 1 ) % 3;
    }
  }
  if( !sntpRunning ) startSntp(); // Keep trying in the background (retry and backoff in timeSyncLoop)
  if( !timeSynced() ) {
    tsLog(2, "Start-up without a synchronised clock, continuing; retrying in the background");
    deadlineMs = millis() + TS_TIMEOUT_MS;
    deadlineActive = true;
  } else if( seq != hookSeq ) {
    tsLog(1, "Clock set at start-up after %lu ms", (unsigned long) ( millis() - t0 ));
  } else { // Restored after a restart: the sync in the background still needs its time-out
    deadlineMs = millis() + TS_TIMEOUT_MS;
    deadlineActive = true;
  }
  return timeSynced();
}

void timeSyncSaveSettings(const char *srv1, const char *srv2, const char *srv3, const char *zone)
{
  Preferences prefs;
  if( !prefs.begin(TS_NAMESPACE, false) ) return;
  prefs.putString("srv1", srv1);
  prefs.putString("srv2", srv2);
  prefs.putString("srv3", srv3);
  prefs.putString("tz", zone);
  prefs.end();
}

static volatile bool manualRequested = false;

bool timeSyncRequestNow()
{
  if( pausedNow || WiFi.status() != WL_CONNECTED ) return false;
  manualRequested = true;
  return true;
}

void timeSyncLoop(bool paused)
{
  uint32_t nowMs = millis();

  if( paused != pausedNow ) {
    pausedNow = paused;
    if( paused ) {
      stopSntp();
      deadlineActive = false;
    } else {
      startSntp();
      deadlineMs = nowMs + TS_TIMEOUT_MS;
      deadlineActive = true;
      retryPending = false;
      confirmPending = false;
    }
  }
  if( paused ) return;

  // The sync button: ask now with the current server, ignoring a pending back-off
  if( manualRequested ) {
    manualRequested = false;
    retryPending = false;
    confirmPending = false;
    tsLog(1, "Time sync: requested from the web interface, asking %s", servers[serverIndex]);
    startSntp();
    deadlineMs = nowMs + TS_TIMEOUT_MS;
    deadlineActive = true;
  }

  // Lookup in the background: the NTP attempt (and its time-out) starts when the address is known
  if( resolveState == 1 ) {
    deadlineMs = nowMs + TS_TIMEOUT_MS;
  } else if( resolveState == 2 ) {
    resolveState = 0;
    IPAddress ip(resolvedIp);
    cachedIp = ip;
    cachedIdx = resolveIdx;
    if( resolveIdx == serverIndex ) {
      tsLog(1, "NTP server %s is %s", servers[serverIndex], ip.toString().c_str());
      startSntpIp(ip);
      deadlineMs = nowMs + TS_TIMEOUT_MS;
      deadlineActive = true;
    }
  } else if( resolveState == 3 ) {
    resolveState = 0;
    cachedIdx = 255;
    if( resolveIdx == serverIndex ) {
      tsLog(2, "Could not resolve %s (DNS server %s)", servers[serverIndex], WiFi.dnsIP().toString().c_str());
      deadlineMs = nowMs; // Counts as a failed attempt: next server after the back-off
      deadlineActive = true;
    }
  }

  if( seenSeq != hookSeq ) {
    seenSeq = hookSeq;
    int32_t offsetMs = (int32_t) ( hookOffsetUs / 1000 );
    failures = 0;
    retryPending = false;
    deadlineMs = nowMs + ( (uint32_t) intervalS + TS_TIMEOUT_MS / 1000UL ) * 1000UL;
    deadlineActive = true;
    if( driftKnown ) {
      tsLog(1, "Time sync: offset %ld ms (%s), drift %.1f ppm, next in %lu s", (long) offsetMs,
           hookStepped ? "stepped" : "slewed", (double) driftPpm, (unsigned long) intervalS);
    } else {
      tsLog(1, "Time sync: offset %ld ms (%s), next in %lu s", (long) offsetMs,
           hookStepped ? "stepped" : "slewed", (unsigned long) intervalS);
    }
    if( hookOffsetUs > TS_CONFIRM_US || hookOffsetUs < -TS_CONFIRM_US ) {
      confirmPending = true;
      confirmAtMs = nowMs + TS_CONFIRM_DELAY_MS;
    } else {
      confirmPending = false;
    }
  }

  if( confirmPending && reached(nowMs, confirmAtMs) ) {
    confirmPending = false;
    tsLog(1, "Time sync: confirming after a large offset");
    startSntp();
    deadlineMs = nowMs + TS_TIMEOUT_MS;
  }

  if( retryPending ) {
    if( reached(nowMs, retryAtMs) ) {
      retryPending = false;
      tsLog(1, "Time sync: retry with %s", servers[serverIndex]);
      startSntp();
      deadlineMs = nowMs + TS_TIMEOUT_MS;
      deadlineActive = true;
    }
  } else if( deadlineActive && reached(nowMs, deadlineMs) ) {
    lastOk = false;
    stopSntp();
    uint32_t delay = timeSyncJitter(timeSyncBackoffSeconds(failures), esp_random());
    tsLog(2, "Time sync from %s failed, next server %s in %lu s", servers[serverIndex],
         servers[( serverIndex + 1 ) % 3], (unsigned long) delay);
    if( failures < 255 ) failures++;
    serverIndex = ( serverIndex + 1 ) % 3;
    cachedIdx = 255;
    retryPending = true;
    retryAtMs = nowMs + delay * 1000UL;
    deadlineActive = false;
  }

  bool synced = timeSynced();
  if( synced != reportedSynced ) {
    reportedSynced = synced;
    if( synced ) {
      tsLog(1, "Time synchronised");
    } else if( firstSyncDone ) {
      tsLog(2, "Time not synchronised (last sync too old or failed)");
    }
  }
}

void timeSyncStatus(TimeSyncStatus *status)
{
  status->synced = timeSynced();
  status->everSynced = firstSyncDone;
  status->driftKnown = driftKnown;
  status->lastSyncUnix = hookUnix;
  status->lastOffsetMs = (int32_t) ( hookOffsetUs / 1000 );
  status->driftPpm = driftPpm;
  status->intervalS = intervalS;
  strlcpy(status->zone, zoneName, sizeof(status->zone));
  strlcpy(status->server, servers[serverIndex], sizeof(status->server));
}

String timeSyncJson()
{
  TimeSyncStatus s;
  timeSyncStatus(&s);
  char iso[32] = "";
  if( s.everSynced ) timeSyncFormatIso(iso, sizeof(iso), s.lastSyncUnix, zonePosix);
  String json = String("{\"zone\":\"") + s.zone + "\",\"synced\":" + ( s.synced ? "true" : "false");
  json += ",\"last_sync\":";
  json += s.everSynced ? String("\"") + iso + "\"" : String("null");
  json += ",\"last_offset_ms\":";
  json += s.everSynced ? String(s.lastOffsetMs) : String("null");
  json += ",\"drift_ppm\":";
  json += s.driftKnown ? String(s.driftPpm, 1) : String("null");
  json += ",\"interval_s\":" + String(s.intervalS) + ",\"server\":\"" + s.server + "\"}";
  return json;
}

#endif
