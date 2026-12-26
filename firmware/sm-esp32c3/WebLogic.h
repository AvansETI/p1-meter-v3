// Pure logic of the web interface (docs/design/2026-12-02-web-interface.md, issue #9): input
// validation, login rate limit, CSRF and Origin check, constant-time compare, session table and
// JSON error shapes. No Arduino or ESP-IDF dependency, so it runs in the host test
// tests/web_logic_host_test.cpp. Password hashing and NVS are in WebAuth.cpp.
#pragma once

#include <stdint.h>
#include <stddef.h>

#define WEB_TCP_PORT_MIN        1024
#define WEB_TCP_PORT_MAX        65535
#define WEB_SSID_MAX            32
#define WEB_WIFI_PASSWORD_MIN   8
#define WEB_WIFI_PASSWORD_MAX   63
#define WEB_PASSWORD_MIN        8      // Password of the web interface
#define WEB_PASSWORD_MAX        64
#define WEB_MQTT_HOST_MAX       127    // Config buffers are one byte longer (terminator)
#define WEB_MQTT_USER_MAX       31
#define WEB_MQTT_PASSWORD_MAX   31

#define WEB_LOGIN_FREE_FAILURES 5      // Failures within the window before the delay starts
#define WEB_LOGIN_WINDOW_S      600
#define WEB_LOGIN_DELAY_BASE_S  30
#define WEB_LOGIN_DELAY_MAX_S   600

#define WEB_SESSION_MAX         3
#define WEB_SESSION_IDLE_S      900
#define WEB_TOKEN_BYTES         16
#define WEB_TOKEN_HEX_SIZE      (2 * WEB_TOKEN_BYTES + 1)
#define WEB_RANDOM_BYTES        (2 * WEB_TOKEN_BYTES) // Session token + CSRF token

// Strict decimal parse: digits only, no sign, no spaces, at most 9 digits
bool webParseUint(const char *text, long *value);

bool webValidDnsAddress(const char *text);   // dotted IPv4, not 0.0.0.0 or 255.255.255.255
bool webValidTcpPort(long port);            // 1024-65535, not 80
bool webValidBaud(long baud);               // 115200 (DSMR 4/5), 9600 (DSMR 2/3) or 0 (not set, search automatically)
bool webValidSsid(const char *ssid);        // 1-32 characters
bool webValidWifiPassword(const char *pw);  // 8-63 characters, or empty for an open network
bool webValidPassword(const char *pw);      // Web password, 8-64 characters
bool webValidMqttHost(const char *host);    // 1-127 characters of A-Z a-z 0-9 . - _
bool webValidMqttPort(long port);           // 1-65535
bool webValidMqttUser(const char *user);    // 0-31 printable characters
bool webValidMqttPassword(const char *pw);  // 0-31 printable characters
bool webMqttServersDistinct(const char *host1, long port1, const char *host2, long port2); // Different host (case-insensitive) or port
bool webValidChannel(const char *channel);  // "stable", "beta" or the old name "prerelease"

// Meter search ("Check for meter"): the UART listens at each baud rate of the DSMR specs in turn
// (9600 baud 7E1 for DSMR 2 and 3, 115200 baud 8N1 for DSMR 4 and 5) until a telegram is read.
// DSMR 2 and 3 send a telegram every 10 s, so each step listens 20 s. The search starts at 115200 baud
// and has 4 steps (115200, 9600, 115200, 9600), so the baud rate is changed at most 3 times in 80 s.
#define WEB_P1_SCAN_STEP_MS  20000UL
#define WEB_P1_SCAN_STEPS    4
bool webP1MeterConnected(bool telegramSeen, uint32_t sinceLastMs, uint32_t silenceLimitMs);
long webP1ScanBaud(uint8_t step);  // 115200 first, then alternating with 9600

// Automatic meter search (docs/design/2026-12-05-auto-meter-search.md, issue #58): while no baud rate is set
// the same search starts by itself, WEB_P1_AUTOSCAN_DELAY_MS after start-up and then every
// WEB_P1_AUTOSCAN_RETRY_MS after the start of a run that found nothing.
#define WEB_P1_AUTOSCAN_DELAY_MS  30000UL
#define WEB_P1_AUTOSCAN_RETRY_MS  600000UL
bool webP1AutoScanDue(bool baudEmpty, bool wifiConnected, bool inPortal, bool otaIdle, bool scanActive,
                      bool meterConnected, uint32_t uptimeMs, bool hadRun, uint32_t sinceLastRunMs);

// Login rate limit. A failure adds to a global counter. After WEB_LOGIN_FREE_FAILURES failures
// within WEB_LOGIN_WINDOW_S every attempt is delayed: 30 s, doubling per further failure, up to
// 600 s. Once delayed, the counter only resets on a success. Times are in seconds.
struct WebLoginState {
  uint32_t failures;
  uint32_t firstFailureS;
  uint32_t lastFailureS;
};

uint32_t webLoginDelaySeconds(uint32_t failures);                 // Delay after this many failures
uint32_t webLoginRetryAfter(const WebLoginState *state, uint32_t nowS); // 0 = attempt allowed
void webLoginFailure(WebLoginState *state, uint32_t nowS);
void webLoginSuccess(WebLoginState *state);

// Comparison without an early exit on the first difference
bool webConstTimeEqual(const uint8_t *a, size_t aLen, const uint8_t *b, size_t bLen);

// X-CSRF header against the expected token; false when either is empty
bool webCsrfOk(const char *expected, const char *header);

// Origin (when present) must be http(s)://<Host>. NULL or empty Origin passes: not every client
// sends one, the CSRF header is the main protection.
bool webOriginOk(const char *origin, const char *host);

// Sessions: random tokens are passed in, at most WEB_SESSION_MAX, idle expiry WEB_SESSION_IDLE_S
struct WebSession {
  bool used;
  uint32_t seq;                  // Creation order, the lowest is dropped first
  uint32_t lastSeenS;
  char token[WEB_TOKEN_HEX_SIZE];
  char csrf[WEB_TOKEN_HEX_SIZE];
};

struct WebSessionTable {
  WebSession sessions[WEB_SESSION_MAX];
  uint32_t nextSeq;
};

void webSessionInit(WebSessionTable *table);
// Returns the new session (valid until the next create). random: WEB_RANDOM_BYTES bytes.
WebSession *webSessionCreate(WebSessionTable *table, uint32_t nowS, const uint8_t *random);
// Valid token: refreshes the idle timer and returns the session, otherwise NULL
WebSession *webSessionFind(WebSessionTable *table, const char *token, uint32_t nowS);
void webSessionRemove(WebSessionTable *table, const char *token);
void webSessionClear(WebSessionTable *table);

// WiFi change with rollback (WifiChange.cpp runs it): PENDING lets the 202 answer leave first,
// then the new network is tried, then the old one. GIVE_UP: both failed, the portal follows.
enum WebWifiPhase { WEB_WIFI_IDLE, WEB_WIFI_PENDING, WEB_WIFI_TRYING_NEW, WEB_WIFI_RESTORING_OLD, WEB_WIFI_GIVE_UP };
enum WebWifiEvent { WEB_WIFI_EV_START, WEB_WIFI_EV_SETTLED, WEB_WIFI_EV_CONNECTED, WEB_WIFI_EV_TIMEOUT };

// Next phase for an event; events that do not apply leave the phase as it is (START while busy too)
WebWifiPhase webWifiNext(WebWifiPhase phase, WebWifiEvent event);

// {"ok":true}
size_t webJsonOk(char *buf, size_t size);
// {"ok":false,"error":"..."} or with "retry_after":n when retryAfterS > 0. The message is escaped.
size_t webJsonError(char *buf, size_t size, const char *error, uint32_t retryAfterS);

// Meter identification from the first line of a telegram, "/XXXZ\\2Model" (DSMR 2/3, Iskra: "/ISk5\\2ME382-1003")
// or "/XXXZModel" (DSMR 4/5, Kaifa: "/KFM5KAIFA-METER"). code = the 3 letter manufacturer id,
// model = the rest of the line without the "\\2" marker. Returns false when the text is no identification line.
#define WEB_METER_CODE_SIZE   4
#define WEB_METER_MODEL_SIZE  32
bool webParseMeterIdent(const char *telegram, char *code, char *model);
// Brand name for a 3 letter manufacturer id (case-insensitive), or NULL when not known
const char *webMeterBrand(const char *code);

// Energy per hour for the bar chart. Totals are the meter registers in Wh (tariff 1 + 2).
// A bar is the difference between the first telegram of an hour and the first telegram of the next one.
// The hour in which the kit started, and hours with missing telegrams or a clock step, are gaps
// (WEB_HH_GAP). History lives in RAM only: it starts empty after a restart.
#define WEB_HH_SIZE   24            // 24 hours
#define WEB_HH_GAP    (-1)
struct WebHourHistory {
  bool started;                     // At least one telegram seen
  bool partialFirst;                // The running hour is the one in which the kit started
  uint32_t first;                   // Hour number (unix / 3600) of bar 0
  uint32_t count;                   // Finished bars; the running hour is first + count
  uint32_t startCons, startProd;    // Totals at the first telegram of the running hour
  int32_t cons[WEB_HH_SIZE];        // Wh per hour, WEB_HH_GAP = unknown
  int32_t prod[WEB_HH_SIZE];
};
void webHhInit(WebHourHistory *q);
// One telegram: unixS = time of the telegram (0 = clock not synchronised, ignored), totals in Wh
void webHhUpdate(WebHourHistory *q, uint32_t unixS, uint32_t consWh, uint32_t prodWh);
// Totals of the running hour so far, WEB_HH_GAP when it is not a complete hour or nothing is known
int32_t webHhRunning(const WebHourHistory *q, uint32_t nowTotalWh, bool production);

// Net power (delivery minus return delivery) for the line chart: the average of all telegrams per step,
// kept for 24 hours. WEB_PW_STEP_S is the only setting: raise it to 300 or 600 when memory runs short
// (2 bytes of RAM and about 6 bytes of /data per step; 120 s = 720 steps). History lives in RAM only.
#define WEB_PW_STEP_S 120
#define WEB_PW_SIZE   (86400 / WEB_PW_STEP_S)
#define WEB_PW_GAP    INT16_MIN
static_assert(3600 % WEB_PW_STEP_S == 0, "WEB_PW_STEP_S must divide an hour");
struct WebPowerHistory {
  bool started;                     // At least one telegram seen
  uint32_t first;                   // Step number (unix / WEB_PW_STEP_S) of value 0
  uint32_t count;                   // Finished steps; the running step is first + count
  int32_t sumW;                     // Telegrams of the running step
  uint32_t samples;
  int16_t net[WEB_PW_SIZE];         // Average per step in units of 10 W, WEB_PW_GAP = unknown
};
void webPwInit(WebPowerHistory *p);
// One telegram: unixS = time of the telegram (0 = clock not synchronised, ignored), netW = net power in W
void webPwUpdate(WebPowerHistory *p, uint32_t unixS, int32_t netW);
// Average of the running step so far in units of 10 W, WEB_PW_GAP when nothing is known
int16_t webPwRunning(const WebPowerHistory *p);
// Actual power from a telegram, delivery (1-0:1.7.0) minus return delivery (1-0:2.7.0), in W.
// Returns false when one of the two is missing.
bool webParseP1NetPower(const char *telegram, int32_t *netW);

// Total consumption (1-0:1.8.1 + 1-0:1.8.2) and production (1-0:2.8.1 + 1-0:2.8.2) in Wh from a telegram.
// Returns false when one of the four registers is missing.
bool webParseP1Totals(const char *telegram, uint32_t *consWh, uint32_t *prodWh);

