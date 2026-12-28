// WiFi change with rollback, see WifiChange.h.
#include "LogFormat.h"
#include "WifiChange.h"

#if defined(ARDUINO) || defined(ESP_PLATFORM)

#include <WiFi.h>
#include <Preferences.h>
#include "esp_wifi.h"
#include "WebLogic.h"

#define WC_NAMESPACE    "web"
#define WC_KEY_STATE    "wc_state"   // 1 = trying
#define WC_KEY_NEW_SSID "wc_new_s"
#define WC_KEY_NEW_PW   "wc_new_p"
#define WC_KEY_OLD_SSID "wc_old_s"
#define WC_KEY_OLD_PW   "wc_old_p"
#define WC_SETTLE_MS    500          // The 202 answer has to leave before the connection drops
#define WC_TRY_MS       20000

enum { WC_DEBUG, WC_INFO, WC_WARNING, WC_ERROR };

static WebWifiPhase phase = WEB_WIFI_IDLE;
static uint32_t phaseSinceMs = 0;
static char newSsid[WEB_SSID_MAX + 1], newPw[WEB_WIFI_PASSWORD_MAX + 1];
static char oldSsid[WEB_SSID_MAX + 1], oldPw[WEB_WIFI_PASSWORD_MAX + 1];
static WifiChangeLog logFn = NULL;

static bool resultSet = false;
static bool resultOk = false;
static char resultReason[56];
static uint32_t resultAtS = 0;

static void say(int level, const char *format, ...)
{
  char message[LOG_MESSAGE_SIZE];
  va_list args;
  va_start(args, format);
  logVFormat(message, sizeof(message), format, args);
  va_end(args);
  if( logFn != NULL ) logFn(level, message);
}

static bool persist()
{
  Preferences prefs;
  if( !prefs.begin(WC_NAMESPACE, false) ) return false;
  bool ok = prefs.putString(WC_KEY_NEW_SSID, newSsid) > 0 &&
            prefs.putString(WC_KEY_OLD_SSID, oldSsid) > 0;
  prefs.putString(WC_KEY_NEW_PW, newPw);
  prefs.putString(WC_KEY_OLD_PW, oldPw);
  ok = ok && prefs.putUChar(WC_KEY_STATE, 1) == 1; // Last: the state only counts when complete
  prefs.end();
  return ok;
}

static void clearState()
{
  Preferences prefs;
  if( !prefs.begin(WC_NAMESPACE, false) ) return;
  prefs.remove(WC_KEY_STATE);
  prefs.remove(WC_KEY_NEW_SSID);
  prefs.remove(WC_KEY_NEW_PW);
  prefs.remove(WC_KEY_OLD_SSID);
  prefs.remove(WC_KEY_OLD_PW);
  prefs.end();
}

static void setResult(bool ok, const char *reason)
{
  resultSet = true;
  resultOk = ok;
  strlcpy(resultReason, reason, sizeof(resultReason));
  resultAtS = millis() / 1000;
}

static void connectTo(const char *ssid, const char *password)
{
  WiFi.disconnect();
  WiFi.begin(ssid, password[0] != '\0' ? password : NULL);
  phaseSinceMs = millis();
}

static bool connectedTo(const char *ssid)
{
  return WiFi.status() == WL_CONNECTED && WiFi.SSID() == ssid;
}

static void radioSettings()
{
  // Same settings as after the first connect: no 802.11b, power save off (hardware design v3, section 5.4)
  WiFi.setSleep(false);
  esp_wifi_config_11b_rate(WIFI_IF_STA, true);
}

static const char *failReason()
{
  switch( WiFi.status() ) {
    case WL_NO_SSID_AVAIL:   return "network not found";
    case WL_CONNECT_FAILED:  return "connection refused (wrong password?)";
    default:                 return "no connection within 20 s";
  }
}

static void step()
{
  uint32_t now = millis();
  switch( phase ) {
    case WEB_WIFI_PENDING:
      if( now - phaseSinceMs >= WC_SETTLE_MS ) {
        phase = webWifiNext(phase, WEB_WIFI_EV_SETTLED);
        say(WC_INFO, "WiFi change: trying %s", newSsid);
        netWifiChangeTrying();
        connectTo(newSsid, newPw);
      }
      break;

    case WEB_WIFI_TRYING_NEW:
      if( connectedTo(newSsid) ) {
        phase = webWifiNext(phase, WEB_WIFI_EV_CONNECTED);
        clearState();
        radioSettings();
        netWifiChangeDone(true);
        setResult(true, "");
        say(WC_INFO, "WiFi changed to %s, IP %s", newSsid, WiFi.localIP().toString().c_str());
      } else if( now - phaseSinceMs >= WC_TRY_MS ) {
        phase = webWifiNext(phase, WEB_WIFI_EV_TIMEOUT);
        setResult(false, failReason());
        say(WC_WARNING, "WiFi change to %s failed (%s), back to %s", newSsid, resultReason, oldSsid);
        netWifiChangeDone(false);
        connectTo(oldSsid, oldPw);
      }
      break;

    case WEB_WIFI_RESTORING_OLD:
      if( connectedTo(oldSsid) ) {
        phase = webWifiNext(phase, WEB_WIFI_EV_CONNECTED);
        clearState();
        radioSettings();
        say(WC_INFO, "WiFi: back on %s, IP %s", oldSsid, WiFi.localIP().toString().c_str());
      } else if( now - phaseSinceMs >= WC_TRY_MS || oldSsid[0] == '\0' ) {
        phase = webWifiNext(phase, WEB_WIFI_EV_TIMEOUT);
      }
      break;

    case WEB_WIFI_GIVE_UP:
      // The restart runs the existing start-up flow: autoConnect() fails and opens the portal
      say(WC_ERROR, "WiFi: %s is not reachable either, restarting for the configuration portal", oldSsid);
      clearState();
      phase = WEB_WIFI_IDLE;
      delay(1000);
      WiFi.disconnect(true, false);
      delay(300);
      ESP.restart();
      break;

    default:
      break;
  }
}

void wifiChangeBegin(WifiChangeLog log)
{
  logFn = log;
  Preferences prefs;
  if( !prefs.begin(WC_NAMESPACE, true) ) return;
  bool trying = prefs.getUChar(WC_KEY_STATE, 0) == 1;
  if( trying ) {
    prefs.getString(WC_KEY_NEW_SSID, newSsid, sizeof(newSsid));
    prefs.getString(WC_KEY_NEW_PW, newPw, sizeof(newPw));
    prefs.getString(WC_KEY_OLD_SSID, oldSsid, sizeof(oldSsid));
    prefs.getString(WC_KEY_OLD_PW, oldPw, sizeof(oldPw));
  }
  prefs.end();
  if( !trying ) return;

  say(WC_WARNING, "Start-up during a WiFi change, trying %s, then %s", newSsid, oldSsid);
  phase = WEB_WIFI_TRYING_NEW;
  netWifiChangeTrying();
  connectTo(newSsid, newPw);
  while( phase != WEB_WIFI_IDLE ) {
    step();
    delay(50);
  }
}

bool wifiChangeStart(const char *ssid, const char *password)
{
  if( phase != WEB_WIFI_IDLE ) return false;
  strlcpy(newSsid, ssid, sizeof(newSsid));
  strlcpy(newPw, password, sizeof(newPw));
  strlcpy(oldSsid, WiFi.SSID().c_str(), sizeof(oldSsid));
  strlcpy(oldPw, WiFi.psk().c_str(), sizeof(oldPw));
  if( !persist() ) {
    clearState();
    return false;
  }
  phase = webWifiNext(phase, WEB_WIFI_EV_START);
  phaseSinceMs = millis();
  return true;
}

bool wifiChangeActive()
{
  return phase != WEB_WIFI_IDLE;
}

void wifiChangeLoop()
{
  step();
}

String wifiChangeResultJson()
{
  if( !resultSet ) return "null";
  String json = String("{\"result\":\"") + ( resultOk ? "ok" : "failed" ) + "\"";
  if( !resultOk ) json += String(",\"reason\":\"") + resultReason + "\"";
  json += String(",\"at_s\":") + resultAtS + "}";
  return json;
}

#endif
