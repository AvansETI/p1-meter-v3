/*-------------------------------------------------------------------------
  The MIT License (MIT)
  Copyright © 2025 Avans Hogeschool Lectoraat Smart Energy

  Permission is hereby granted, free of charge, to any person obtaining a
  copy of this software and associated documentation files (the “Software”),
  to deal in the Software without restriction, including without limitation
  the rights to use, copy, modify, merge, publish, distribute, sublicense,
  and/or sell copies of the Software, and to permit persons to whom the
  Software is furnished to do so, subject to the following conditions:

  The above copyright notice and this permission notice shall be included in
  all copies or substantial portions of the Software.

  THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
  IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
  FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
  THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
  LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
  OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
  THE SOFTWARE.

  -------------------------------------------------------------------------

  Arduino sketch to mqtt Dutch Smart Meter P1 datagrams.

  See for more information: https://github.com/AvansETI/SmartMeter_DIY.

  Hardware: SmartMeter v3.0 with a LOLIN C3 Mini v2.1.0 (ESP32-C3).

  V1.0: Initial: dkroeske(dkroeske@gmail.com), august 2019
  V1.1: Reroute pinning PCB, updated bootsequence
  V1.2: Updated to latest version ArduinoJson library (feb 2020)
  V1.3: Updated to latest PubSubClient (jan 2021)
  V1.4: Changed server location (sendlab.nl), removed credentials
  V1.5: Added webserver to get insight into the smartmeter readings, added
        TCP/IP service (port 3141) to get actual P1 message and fixed mDNS
        so devices can be found by diy_smartmeter.local on your network (ms: jan 2025)
  V1.6: Migrated from SPIFSS (deprecated) to LittleFS and changed WiFiServer.availble (deprecated) to .accept.
        Migrated ArduinoJSON 6 to 7: https://arduinojson.org/v7/how-to/upgrade-from-v6/
        Added extra information to serial about the mDNS service and updated libraries.
  V1.7: Improved TCP data server and added the configuration for more than one client to connect.
  V2.0: Ported to the ESP32-C3 (SmartMeter hardware v3.0, LOLIN C3 Mini):
        - P1 data on UART1 RX = GPIO10, inverted by the UART (no inverter transistor any more)
        - Status led: the WS2812 of the board (GPIO7), one colour at a time at low brightness
          (power budget of the P1 port); no external led
        - Factory reset: hold the button on GPIO9 for 5 s while running (GPIO9 low at power-up
          starts the ROM download mode, so the old 'press during power-up' cannot be used)
        - WiFi 802.11b rates off: keeps transmit bursts short, see the hardware design (the P1 port
          delivers at most 250 mA). WiFi power save (modem sleep) is off: with it on
          the kit lost MQTT connections and DNS/NTP answers came late
        - New signature 2026-MNEXT-EMON-V02-AABBCC-DDEEFF (full station MAC address)
        - MQTT payload reduced to {"datagram":{"signature":"...","p1":"..."}} (no s0/s1 stubs)
        - Debug and configuration output on the USB-C port (Serial = USB CDC)
        - Event log (debug/info/warning/error, last SM_LOG_SIZE entries in RAM) on the USB
          serial output and as JSON on http://<ip>/logging
  V2.1: - Time via NTP (pool.ntp.org, time.google.com); the Unix time (UTC) at which a P1 telegram
          was received is sent as "timestamp" in the MQTT payload (omitted when the time is not synchronised)
        - Messages with a timestamp are published with QoS 1, messages without with QoS 0
        - MQTT client switched from PubSubClient to the ESP-IDF MQTT client (part of the ESP32 core)
  V2.2: Automatic over-the-air updates (OtaUpdate.cpp): signed releases from GitHub Pages, checked
        at start-up and every 24 h, with rollback of an image that does not come up
  V2.4: JSON API for status and settings under /api/ with an optional password (WebAuth.cpp,
        WebLogic.h), TCP port and baud rate adjustable without a reboot, WiFi change with
        rollback (WifiChange.cpp)

  Installation Arduino IDE:
  - Install the ESP32 boards (Espressif, version 3.x) and select "LOLIN C3 Mini",
    set "USB CDC On Boot" to "Enabled"
  - Install library WiFiManager by tablatronics: https://github.com/tzapu/WiFiManager
  - Install library JsonArduino by Banoit Blanchon: https://arduinojson.org/?utm_source=meta&utm_medium=library.properties
  - The MQTT client (mqtt_client.h) is part of the ESP32 core, no extra library needed

  Happy Coding
  -------------------------------------------------------------------------*/
#include <WiFi.h>
#include <WebServer.h>
#include <WiFiClient.h>
#include <lwip/sockets.h> // TCP keep-alive of the P1 data clients
#include <WiFiManager.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <memory>
#include "esp_wifi.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "mdns.h"
#include <Preferences.h>
#include "nvs_flash.h"

#include "mqtt_client.h"
#include <time.h>

// Homeserver credentials
#include "MqttSendlab.h"

// Automatic over-the-air updates (V2.2)
#include "OtaUpdate.h"

// NTP time sync, drift monitoring and local timestamps (V2.3)
#include "TimeSync.h"
#include "LogFormat.h"
#include "RemoteLog.h"

// Web interface: optional password, sessions, validation (V2.4)
#include "WebAuth.h"
#include "WebLogic.h"
#include "WifiChange.h"

// Failover between two MQTT servers (#12)
#include "MqttFailover.h"
#include "MqttLastStatus.h"

// Meter identifiers are removed from the published telegram (#99)
#include "P1Mask.h"

// 20 s means of the instantaneous values in the published telegram (#100)
#include "P1Average.h"

// MQTT over TLS (#76)
#include "MqttTls.h"
#include "HeavyStepGate.h"
#include "TxPowerPolicy.h"
#include "PublishBuffer.h"
#include "ReverseDns.h"
#include "NetSettings.h"
#include <WiFiUdp.h>
#include "MqttCerts.h"
#include "HistoryKeep.h"
#include "WifiScanList.h"
#include "mbedtls/ssl.h"
#include "WebUiGz.h"

// Release version (YEAR.MONTH.N), set by the release build with -DFW_VERSION
#ifndef FW_VERSION
#define FW_VERSION "dev"
#endif

#define DEBUG

#ifdef DEBUG
 #define DEBUG_PRINTF(format, ...) (Serial.printf(format, __VA_ARGS__))
#else
 #define DEBUG_PRINTF(format, ...)
#endif

// Event log (V2.0): the last SM_LOG_SIZE events in RAM, also printed on the USB serial output
// and offered as JSON on /logging. The log is lost on a restart. DEBUG_PRINTF stays for the
// FSM trace on the serial output only, so the log is not flooded every heartbeat.
#define SM_LOG_SIZE         20
#define SM_LOG_MESSAGE_SIZE LOG_MESSAGE_SIZE // LogFormat.h
typedef enum { SM_LOG_DEBUG, SM_LOG_INFO, SM_LOG_WARNING, SM_LOG_ERROR } ENUM_SM_LOG_LEVEL;
const char *smLogLevelNames[] = { "debug", "info", "warning", "error" };
// Remote publication (V2.5, #82): events at or above app_config.log_level go to MQTT. SM_LOG_LOCAL_ONLY is for
// events with network details or other personal data (WiFi name); SM_LOG_REMOTE_ALWAYS ignores the level.
typedef enum { SM_LOG_REMOTE_LEVEL, SM_LOG_LOCAL_ONLY, SM_LOG_REMOTE_ALWAYS } ENUM_SM_LOG_REMOTE;
typedef struct {
   uint32_t uptime_ms;
   uint32_t unix_time;  // 0 = clock not synchronised
   ENUM_SM_LOG_LEVEL level;
   ENUM_SM_LOG_REMOTE remote;
   uint8_t ssid_start;  // Position and length of the WiFi name in message (#96), 0 = none; redacted when published
   uint8_t ssid_len;
   char message[SM_LOG_MESSAGE_SIZE];
} SM_LOG_ENTRY_STRUCT;
SM_LOG_ENTRY_STRUCT smLogEntries[SM_LOG_SIZE];
uint16_t smLogHead = 0;  // Next write position in the ring buffer
uint32_t smLogTotal = 0; // Number of events since start-up (entries beyond SM_LOG_SIZE are dropped)
void smLog(ENUM_SM_LOG_LEVEL level, const char *format, ...);
void smLogLocal(ENUM_SM_LOG_LEVEL level, const char *format, ...);  // Not published remotely (network details)
void smLogAlways(ENUM_SM_LOG_LEVEL level, const char *format, ...); // Published whatever the log level is
void smLogSsid(ENUM_SM_LOG_LEVEL level, const char *format, ...);   // Wrap the WiFi name in REMOTE_LOG_SSID_BEGIN/END: published as <wifi ssid>
uint32_t smLogPublished = 0; // Events (by sequence number) that were published or skipped so far
RemoteLogLimiter remoteLogLimiter;
void remoteLogLoop();
void logResetReason();
void otaLogBridge(int level, const char *message); // Log callback of OtaUpdate.cpp

//
// LOLIN C3 Mini   Use on SmartMeter v3.0                Warning
// GPIO7           WS2812 on the board (status led)
// GPIO9           Button on the board                   Strapping: low at reset = download mode
// GPIO10          P1 data (RXD, inverted)
// GPIO2, GPIO8                                          Strapping pins, not used
// EN              MCP130/MCP120 supervisor (open drain)

#define RST_PIN          9  // Button on the board (factory reset, hold 5 s)
#define ONBOARD_RGB_PIN  7  // WS2812 on the LOLIN C3 Mini
#define P1_RX_PIN       10

#define FACTORY_RESET_HOLD_MS 5000

// Status led brightness (0-255 per channel). Only one colour is on at a time; a WS2812 channel
// draws ~20 mA at 255, so 128 is ~10 mA. Raised from 32 (~2.5 mA) at the request of the owner; check the
// supply current on hardware (the kit is powered from the P1 port).
#define ONBOARD_LED_LEVEL 128

// Static part of the signature; the dynamic part is the station MAC address (XXXXXX-XXXXXX)
#define SIGNATURE_PREFIX "2026-MNEXT-EMON-V02"

// Minimun delay between mqtt publish events. Prevents mqtt spam e.g. DSMR 5.0 updates every second!
#define MQTT_TOPIC_UPDATE_RATE_MS  20000

// Local variables
uint32_t cur=0, prev=0;
WiFiManager wifiManager;

typedef enum {
  RED = 0, GREEN, BLUE
} RGB_COLOR_ENUM;

typedef enum {
  ON = 0, OFF
} RGB_STATE_ENUM;

// Application configs struct.
bool shouldSaveConfig;
static bool configFileRead = false; // config.json was read (the kit was configured before)

#define MQTT_USERNAME_LENGTH       32
#define MQTT_PASSWORD_LENGTH       32
#define MQTT_ID_TOKEN_LENGTH       64
#define MQTT_TOPIC_STRING_LENGTH   64
#define MQTT_REMOTE_HOST_LENGTH   128
#define MQTT_REMOTE_PORT_LENGTH    10
#define P1_BAUDRATE_LENGTH         10
#define TCP_PORT_DEFAULT         TCP_DATA_SERVER_PORT

typedef struct {
   char     mqtt_username[MQTT_USERNAME_LENGTH];
   char     mqtt_password[MQTT_PASSWORD_LENGTH];
   char     mqtt_id[MQTT_ID_TOKEN_LENGTH];
   char     mqtt_topic[MQTT_TOPIC_STRING_LENGTH];
   char     mqtt_remote_host[MQTT_REMOTE_HOST_LENGTH];
   char     mqtt_remote_port[MQTT_REMOTE_PORT_LENGTH];
   char     mqtt2_username[MQTT_USERNAME_LENGTH];     // Secondary server, empty host = none
   char     mqtt2_password[MQTT_PASSWORD_LENGTH];
   char     mqtt2_remote_host[MQTT_REMOTE_HOST_LENGTH];
   char     mqtt2_remote_port[MQTT_REMOTE_PORT_LENGTH];
   bool     mqtt_tls;                                 // MQTT over TLS (#76)
   bool     mqtt_tls_fallback;                        // Plain MQTT on mqtt_plain_port when TLS cannot be established
   char     mqtt_plain_port[MQTT_REMOTE_PORT_LENGTH];
   bool     mqtt2_tls;
   bool     mqtt2_tls_fallback;
   char     mqtt2_plain_port[MQTT_REMOTE_PORT_LENGTH];
   uint8_t  mqtt_qos; // Delivery of timed telegrams: 1 = at least once, 0 = once (#14)
   char     p1_baudrate[P1_BAUDRATE_LENGTH];
   uint16_t tcp_port;  // Key TCP_PORT of the config file, missing = TCP_PORT_DEFAULT
   uint8_t  log_level; // Lowest level published to MQTT (0 debug .. 3 error), key LOG_LEVEL, missing = warning
} APP_CONFIG_STRUCT;
#define LOG_LEVEL_DEFAULT SM_LOG_WARNING

APP_CONFIG_STRUCT app_config;

// Datagram P1 buffer
#define P1_MAX_DATAGRAM_SIZE 2048
char p1_buf[P1_MAX_DATAGRAM_SIZE]; // Complete P1 telegram
char *p1;
uint32_t p1_time = 0; // Unix time (UTC, s) at which p1_buf was received, 0 = time not synchronised

// ESP-IDF MQTT client. Its out buffer must hold the JSON payload: the telegram plus the escaping of the
// line endings (\r\n) can take up to twice P1_MAX_DATAGRAM_SIZE. The kit subscribes to nothing, so the in
// buffer only receives acknowledgements.
#define MQTT_CLIENT_OUT_BUFFER_SIZE (2 * P1_MAX_DATAGRAM_SIZE + 256)
#define MQTT_CLIENT_IN_BUFFER_SIZE  512
esp_mqtt_client_handle_t mqttClient = NULL;
MqttFailover mqttFailover; // Which server the client uses, fed from loop() and mqtt_heartbeat()
MqttLastStatus mqttLastStatus; // Latest connection event per server for the status page (#90)
HeavyStepGate heavyGate; // Spreads the update check and the MQTT TLS handshakes (#127)
static TxPowerPolicy txPolicy; // WiFi TX power that follows the RSSI (#130)
static volatile uint32_t txWifiDrops = 0; // Disconnect events, counted in the WiFi event task
static uint32_t txWifiDropsSeen = 0;
static volatile bool txInSetup = false;   // Connecting in setup(): a failed attempt goes to 11 dBm at once
static uint8_t txStored = 255;            // Start level in NVS (txpCode), 255 = none
static bool txRisk = false;               // NVS "tx_risk": recently above 11 dBm
static uint8_t txNow = 255;               // NVS "tx_now": level in use (txpCode)
static uint8_t mqttLastAttempts[2] = {0, 0}; // Failed TLS attempts of the last round, for the fallback log (#127)
#define MQTT_RECONNECT_REQUEST_MS 10000UL // Between two reconnect requests (#141)
static bool mqttClientWanted = false; // A new MQTT client is wanted, waiting for the heavy step gate (#127)
MqttTlsPolicy mqttTlsPolicy[2]; // TLS mode per server (#76), fed from loop() only
static bool mqttWaitingForTime = false; // The client is not created until the time is synchronised (TLS)
static int mqttCertLogged[2] = {0, 0};        // Verify flags of the last logged certificate warning per server
static bool mqttWaitLogged[2] = {false, false}; // "Waiting for time synchronisation" is logged once
static const char *mqttTransportText[2] = {"no TLS connection", "no TLS connection"}; // Reason of the last TLS failure
// Status led while initialising (see initBlinkBegin())
#define INIT_BLINK_MAX_MS 120000UL
static bool initBlinkActive = false, initBlinkOn = false;
static uint32_t initBlinkStartMs = 0, initBlinkWrittenMs = 0;
void initBlinkBegin();
void initBlinkUpdate();

// DNS servers: empty by default = use the ones from DHCP. Changeable on the settings page (NVS namespace
// "net"); a value saved there always wins. Local host names are not resolved by public DNS servers (mDNS is
// not affected).
#define DNS_DEFAULT_PRIMARY   ""
#define DNS_DEFAULT_SECONDARY ""
static char dnsPrimary[16] = DNS_DEFAULT_PRIMARY;
static char dnsSecondary[16] = DNS_DEFAULT_SECONDARY;
// DHCP or a fixed address (#160): a change of address is on trial until it is confirmed on the new address
static NetConfig netConfig;
static char deviceName[NET_NAME_SIZE] = NET_NAME_DEFAULT; // mDNS and DHCP host name (#173)
static bool netTrial = false;
static bool netPendingApply = false; // Applied from loop(), after the answer to the browser
static uint32_t netTrialMs = 0;
void loadDnsSettings();
void applyFixedDns(bool logIt);

volatile bool mqttConnected = false; // Set from the MQTT event handler (own task)

// Events of the MQTT task, logged from loop() (smLog is not thread safe)
#define MQTT_EV_CONNECTED    0x01
#define MQTT_EV_DISCONNECTED 0x02
#define MQTT_EV_ERROR        0x04
volatile uint8_t mqttEventFlags = 0;
volatile int mqttErrorType = 0;
volatile int mqttErrorCode = 0; // Connection refused code or last ESP / TLS error
volatile int mqttErrorEspErr = 0;     // esp_tls_last_esp_err of the last error
volatile int mqttErrorTlsErr = 0;     // esp_tls_stack_err
volatile int mqttErrorVerifyFlags = 0; // esp_tls_cert_verify_flags (MBEDTLS_X509_BADCERT_*)
volatile bool mqttErrorSeen = false;   // An MQTT error happened since start-up (for /api/status)
volatile uint32_t mqttLastPublishMs = 0; // millis() of the last queued publish, 0 = none yet

// Timed telegrams wait here until the broker has acknowledged them (#14)
// The buffer only grows while this much memory stays free for a TLS connection and the web server (#144)
#define PUBLISH_HEAP_RESERVE (60UL * 1024UL)
// A lambda: a function here would move the generated prototypes above the types they use
static PublishBuffer publishBuffer([]() { return ESP.getFreeHeap() >= PUBLISH_HEAP_RESERVE + PUBLISH_CHUNK_SIZE; });
volatile int mqttAckedId = -1;          // Message id of the last PUBACK, set by the MQTT task
static uint32_t mqttLastAckMs = 0;      // 0 = none yet
static uint32_t mqttUntimedCount = 0;   // Sent without a timestamp (QoS 0)
static bool mqttBuffering = false;      // A backlog is being kept or sent
static uint32_t mqttBufferSent = 0;     // Acknowledged since the backlog started
static uint32_t mqttBufferDroppedAtStart = 0;

// TCP/IP server to implement the P1 datagram provider variables
WiFiServer tcpServer; // TCP/IP server, started in setup() on app_config.tcp_port
WiFiClient tcpServerClient[TCP_DATA_SERVER_MAX_CLIENTS]; // TCP/IP connected clients
// DNS name of each TCP client, for the status page only (#158): never logged or published
static struct {
  uint32_t ip;               // 0 = no client
  bool done;                 // Looked up, with or without result
  char name[RDNS_NAME_SIZE]; // "" = unknown
} tcpNames[TCP_DATA_SERVER_MAX_CLIENTS];

// HTTP Web server variables
#define WEBSERVERDATALENGTH HTTP_SERVER_DATA_LENGTH // Data points that will be stored
#define WEBSERVERDATASAMPLERATE HTTP_SERVER_SAMPLE_RATE // Sample rate to collect the data points in ms
WebServer server(80);   // WebServer
bool webServerInitialized = false;
uint16_t webDataPointer = 0; // Pointer to the insert point
uint32_t webserverTimer = 0; // Time used to implement the sample rate
void addWebDataP1(char* p1); // Add data point to the data store from P1 message
void handleRoot(); // Handle root page callback
void handleDataApi(); // Handle data page/api callback
void handleNotFound(); // Handle not found page callback
void handleLoggingApi(); // Handle logging api callback
void handleUpdateCheck(); // Handle POST /update/check (manual update check)
void handleUpdateInstall(); // Handle POST /update/install (install the version found by the check)
void handleApiMqttReconnect(); // Handle POST /api/mqtt/reconnect (connect again now, #141)
void handleApiTimeSync(); // Handle POST /api/time/sync (manual time sync)
void handleApiRestart(); // Handle POST /api/restart (restart the kit)
uint32_t webRestartAtMs = 0; // millis() at which loop() restarts the kit, 0 = no restart requested
void handleApiP1Scan(); // Handle POST /api/p1/scan (search for a meter: try the DSMR baud rates)
void webApiBegin(); // Register the /api/ routes (web section below)

// Varibles to store the P1 data that is provided to the webpage
char DSMRVersion[5] = "-";
char DSMRTimestamp[14] = "-";
uint32_t dataSampleTime[WEBSERVERDATALENGTH];           // Unix time of each sample, 0 = clock not synchronised
WebHourHistory hourHistory;                       // Delivery and return delivery per hour
WebPowerHistory powerHistory;                           // Average net power per WEB_PW_STEP_S
RTC_NOINIT_ATTR static HistoryKeep historyKeep;          // Both histories over a planned restart
static bool historyKeepOff = false;                     // Factory reset: nothing is kept
static TimeKeep keptTime = {};                          // Time sync state of before the restart

uint32_t totalsLastConsWh = 0, totalsLastProdWh = 0;  // Meter totals (tariff 1 + 2) of the last telegram
bool totalsValid = false;
float dataActualPowerConsumption[WEBSERVERDATALENGTH];  // Actual power consumption kW
float dataActualPowerProduction[WEBSERVERDATALENGTH];  // Actual power production kW
float dataEnergyConsumption1[WEBSERVERDATALENGTH]; // Energy consumption 1 kWh
float dataEnergyConsumption2[WEBSERVERDATALENGTH]; // Energy consumption 2 kWh
float dataEnergyProduction1[WEBSERVERDATALENGTH]; // Energy production 1 kWh
float dataEnergyProduction2[WEBSERVERDATALENGTH]; // Energy production 1 kWh

// Factory reset button (held while running)
uint32_t resetPressedSince = 0;

// Connection and P1 watchdogs for the event log
#define P1_SILENCE_WARNING_MS 60000
bool wifiWasConnected = true;
bool p1Silent = false;
bool p1Overflow = false;
uint32_t p1LastTelegramMs = 0;
bool p1TelegramSeen = false;

// "Check for meter": search the baud rate of the meter (see WebLogic.h)
bool p1ScanActive = false;
uint8_t p1ScanStep = 0;                             // Index of the baud rate being tried
uint32_t p1ScanStepMs = 0;                          // When this step started
long p1ScanBaud = 0;                                // Baud rate being tried
char p1ScanResult[8] = "";                          // "found" or "none" of the last search, "" = no search yet
bool p1ScanAuto = false;                            // The running search is the automatic one (no baud rate set)
bool p1AutoScanRan = false;                         // An automatic run has started since the baud rate was emptied
uint32_t p1AutoScanStartMs = 0;                     // Start of the last automatic run
#define P1_CRC_REPORT_MS 86400000UL                        // One CRC error warning per 24 h
uint32_t p1CrcReportMs = 0;                            // millis() of the last report (0 = start)
uint32_t p1CrcReportErrors = 0;                        // Wrong-CRC count at the last report
uint32_t p1CrcReportTelegrams = 0;                     // Telegram count at the last report
P1Average p1Average;                                   // Window of telegrams since the last publish attempt (#100)
uint32_t p1TelegramCount = 0;                       // Telegrams received since start
char p1MeterCode[WEB_METER_CODE_SIZE] = "";         // Manufacturer id from the identification line, e.g. "ISk"
char p1MeterModel[WEB_METER_MODEL_SIZE] = "";       // e.g. "ME382-1003"

/* Prototype FSM functions. */
void start_pre(void);
void start_heartbeat(void);
void start_post(void);

void idle_pre(void);
void idle_heartbeat(void);
void idle_post(void);

void mqtt_pre(void);
void mqtt_heartbeat(void);
void mqtt_buffer_step(void);
void mqtt_post(void);

void mqtt_init(uint8_t server);
void tcpKeepAlive(WiFiClient &client);
void tcpClientsMaintain();
static void netBoot(void);
static void netLoop(void);
static void netUseDhcp(void);
static void tcpNamesLoop(void);
const char *mqtt_role(uint8_t server);
const char *mqtt_server_host(uint8_t server);
const char *mqtt_server_port(uint8_t server);
void mqtt_failover_update(void);
bool mqtt_secondary_configured(void);
void mqtt_policy_begin(void);
const char *mqtt_server_plain_port(uint8_t server);
int mqtt_server_port_in_use(uint8_t server);
const char *mqtt_tls_warning(uint8_t server);

/* Define FSM (states, events) */
typedef enum { EV_P1_AVAILABLE, EV_IDLE } ENUM_EVENT;
typedef enum { STATE_START, STATE_IDLE, STATE_MQTT } ENUM_STATE;

/* Define FSM transition */
typedef struct {
   void (*pre)(void);
   void (*heartbeat)(void);
   void (*post)(void);
   ENUM_STATE nextState;
} STATE_TRANSITION_STRUCT;

// SmartMeter reader FSM definition (see statemachine diagram)
//
//        | EV_P1_AVAILABLE  EV_IDLE
// -----------------------------------------------------------------
// START  | -                ILDE   Handle STARTUP
// IDLE   | MQTT             -      Handle IDLE loop
// MQTT   | -                IDLE   Handle Sending P1 message to broker
STATE_TRANSITION_STRUCT fsm[3][2] = {
  {
    {start_pre, start_heartbeat, start_post, STATE_START},
    {start_pre, start_heartbeat, start_post, STATE_IDLE}
  },  // State START
  {
    {idle_pre, idle_heartbeat, idle_post, STATE_MQTT},
    {idle_pre, idle_heartbeat, idle_post, STATE_IDLE}
  },  // State IDLE
  {
    {mqtt_pre, mqtt_heartbeat, mqtt_post, STATE_MQTT},
    {mqtt_pre, mqtt_heartbeat, mqtt_post, STATE_IDLE}
  },  // State MQTT
};

// State holder
ENUM_STATE state;
ENUM_EVENT event;

// Heartbeat (polling)
#define HEARTBEAT_UPDATE_INTERVAL_SEC 1000 * 1
uint32_t heartbeat_prev=0, mqtt_throttle_prev = 0;

// P1 statemachine
typedef enum {
   P1_MSG_S0,
   P1_MSG_S1,
   P1_MSG_S2
} ENUM_P1_MSG_STATE;
ENUM_P1_MSG_STATE p1_msg_state = P1_MSG_S0;

//
typedef struct {
   char p1_telegram[P1_MAX_DATAGRAM_SIZE];
} MEASUREMENT_STRUCT;
MEASUREMENT_STRUCT payload = {""};

// mqtt topic strings: eti-sm
char mqtt_topic[128];

/******************************************************************/
void saveConfigCallback ()
/*
short:
inputs:
outputs:
notes:
Version :      DMK, Initial code
*******************************************************************/
{
  netUseDhcp(); // A network chosen in the portal: a fixed address may not fit there
   shouldSaveConfig = true;
}

/******************************************************************/
// WiFi start-up diagnostics (2026.12.6): why did the kit end up in the configuration portal?
static volatile uint8_t wifiLastReason = 0; // Reason code of the last STA disconnect

static const char *wifiReasonName(uint8_t r)
{
  switch( r ) {
    case 0:   return "none";
    case 2:   return "AUTH_EXPIRE";
    case 4:   return "ASSOC_EXPIRE";
    case 8:   return "ASSOC_LEAVE";
    case 15:  return "4WAY_HANDSHAKE_TIMEOUT";
    case 200: return "BEACON_TIMEOUT";
    case 201: return "NO_AP_FOUND";
    case 202: return "AUTH_FAIL";
    case 203: return "ASSOC_FAIL";
    case 204: return "HANDSHAKE_TIMEOUT";
    case 205: return "CONNECTION_FAIL";
    default:  return "other";
  }
}

static bool wifiHasStoredCredentials()
{
  wifi_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  return esp_wifi_get_config(WIFI_IF_STA, &cfg) == ESP_OK && cfg.sta.ssid[0] != 0;
}

// Name of the stored WiFi network ("" when none), for the local log only
static String wifiStoredSsid()
{
  wifi_config_t cfg;
  memset(&cfg, 0, sizeof(cfg));
  if( esp_wifi_get_config(WIFI_IF_STA, &cfg) != ESP_OK ) return String("");
  return String((const char *) cfg.sta.ssid);
}

// LittleFS: never format at the first failed mount (that would erase the configuration)
static bool mountLittleFs()
{
  for( uint8_t i = 0; i < 3; i++ ) {
    if( LittleFS.begin(false) ) return true;
    delay(200);
  }
  smLog(SM_LOG_ERROR, "LittleFS did not mount three times, formatting it");
  return LittleFS.begin(true);
}

void configPortalStarted(WiFiManager *wm)
/*
short:         The configuration portal (access point) starts
inputs:
outputs:
notes:         The configuration portal is meant for the first configuration on USB power, so it
               uses the standard rates (802.11b included) and a reduced transmit power of 8.5 dBm:
               a LOLIN C3 Mini did not show the network "MNEXT EMON Config" at all with OFDM-only
               beacons at full power (also not with 2026.12.9). The normal settings (no 802.11b,
               default power) are restored once the kit is connected.
Version :      V2.0: ESP32-C3 port
*******************************************************************/
{
  WiFi.config(IPAddress((uint32_t) 0), IPAddress((uint32_t) 0), IPAddress((uint32_t) 0)); // The portal always uses DHCP
   esp_wifi_config_11b_rate(WIFI_IF_AP, false);
   WiFi.setTxPower(WIFI_POWER_8_5dBm);

   // Remember why, for the log of the next start (the log of this one is lost at the restart)
   char why[80];
   snprintf(why, sizeof(why), "stored WiFi %s, last disconnect reason %u (%s)", wifiHasStoredCredentials() ? "yes" : "no",
            (unsigned) wifiLastReason, wifiReasonName(wifiLastReason));
   Preferences prefs;
   if( prefs.begin("net", false) ) {
     prefs.putString("wififail", why);
     prefs.end();
   }
}

#define STARTUP_DELAY_MS    2000UL

// Start-up on a weak supply (USB only, no buffer capacitor, meter attached): wait a moment so the
// supply settles and keep the WiFi transmit power low. A brown-out is logged at the next start.
#define WIFI_START_DELAY_MS 1500UL
#define STARTUP_LED_COLORS  256

static void startupDelayWithLed()
/*
short:         first action of setup(): wait STARTUP_DELAY_MS while the onboard led runs through
               STARTUP_LED_COLORS colours (colour wheel), then switch the led off
*******************************************************************/
{
  for( uint16_t i = 0; i < STARTUP_LED_COLORS; i++ ) {
    uint8_t pos = (uint8_t) i;
    uint8_t r, g, b;
    if( pos < 85 ) {
      r = 255 - pos * 3; g = pos * 3; b = 0;
    } else if( pos < 170 ) {
      pos -= 85; r = 0; g = 255 - pos * 3; b = pos * 3;
    } else {
      pos -= 170; r = pos * 3; g = 0; b = 255 - pos * 3;
    }
    rgbLedWrite(ONBOARD_RGB_PIN, (uint8_t) ((uint16_t) r * ONBOARD_LED_LEVEL / 255),
                (uint8_t) ((uint16_t) g * ONBOARD_LED_LEVEL / 255),
                (uint8_t) ((uint16_t) b * ONBOARD_LED_LEVEL / 255));
    // The steps add up to exactly STARTUP_DELAY_MS
    delay(( STARTUP_DELAY_MS * ( i + 1UL ) ) / STARTUP_LED_COLORS - ( STARTUP_DELAY_MS * i ) / STARTUP_LED_COLORS);
  }
  rgbLedWrite(ONBOARD_RGB_PIN, 0, 0, 0);
}

// TX power in use according to the policy (#130); the configuration portal has its own fixed 8.5 dBm
static wifi_power_t txWifiPower(void)
{
  return (wifi_power_t) txpQuarterDbm(txPolicy.level());
}

static const char *txDbmText(wifi_power_t power)
{
  return txpText((int) power);
}

// Setting and start level, stored next to the other WiFi settings. Every brown-out lowers the maximum ("tx_max")
// by one step, until the TX settings are saved again; so does a power loss shortly after going above 11 dBm
// ("tx_risk"): a supply that collapses does not always count as a brown-out.
static void txPowerBegin(void)
{
  Preferences prefs;
  bool adapt = true;
  uint8_t manual = txpCode(TXP_11DBM);
  TxLevel ceiling = TXP_20DBM;
  if( prefs.begin("net", false) ) {
    adapt = prefs.getBool("tx_adapt", true);
    manual = prefs.getUChar("tx_manual", manual);
    txStored = prefs.getUChar("tx_last", 255);
    txNow = prefs.getUChar("tx_now", 255);
    txRisk = prefs.getBool("tx_risk", false);
    ceiling = txpFromCode(prefs.getUChar("tx_max", 255), TXP_20DBM);
    esp_reset_reason_t reason = esp_reset_reason();
    if( reason == ESP_RST_BROWNOUT || ( reason == ESP_RST_POWERON && txRisk ) ) {
      ceiling = txpStepDown(ceiling, txpFromCode(txNow, TXP_11DBM));
      prefs.putUChar("tx_max", txpCode(ceiling));
    }
    if( txRisk ) {
      prefs.putBool("tx_risk", false);
      txRisk = false;
    }
    prefs.end();
  }
  txPolicy.ceiling = ceiling;
  txPolicy.manual = txpFromCode(manual, TXP_11DBM);
  txPolicy.begin(txStored, adapt, millis());
}

static void txRiskStore(bool risk)
{
  if( risk == txRisk ) return;
  Preferences prefs;
  if( prefs.begin("net", false) ) {
    prefs.putBool("tx_risk", risk);
    prefs.end();
    txRisk = risk;
  }
}

// Every change of the power goes through here: the level (and above 11 dBm the risk mark) is stored before the
// radio uses it, so a brown-out knows what to step down from
static void txPowerApply(wifi_power_t power)
{
  uint8_t level = 0;
  while( level < TXP_LEVELS - 1 && txpQuarterDbm((TxLevel) level) < (int) power ) level++;
  uint8_t code = txpCode((TxLevel) level);
  if( code != txNow ) {
    Preferences prefs;
    if( prefs.begin("net", false) ) {
      prefs.putUChar("tx_now", code);
      prefs.end();
      txNow = code;
    }
  }
  if( (int) power > txpQuarterDbm(TXP_11DBM) && power != WiFi.getTxPower() ) txRiskStore(true);
  WiFi.setTxPower(power);
}

// Feeds the policy and sets the power; called from loop()
static void txPowerLoop(void)
{
  static uint32_t checkedMs = 0;
  static wifi_power_t logged = WIFI_POWER_11dBm;
  uint32_t now = millis();

  uint32_t drops = txWifiDrops;
  if( drops != txWifiDropsSeen ) {
    txWifiDropsSeen = drops;
    if( !wifiChangeActive() ) txPolicy.onWifiDisconnect(now);
  } else if( now - checkedMs < 1000 ) {
    return;
  }
  checkedMs = now;

  if( wifiChangeActive() ) txPolicy.fail(now); // A new network is tried at full power
  if( WiFi.status() == WL_CONNECTED ) txPolicy.update(WiFi.RSSI(), now);

  if( !otaIsIdle() ) return; // No change of power during an update check or download
  wifi_power_t wanted = txWifiPower();
  if( WiFi.getTxPower() != wanted ) txPowerApply(wanted);
  // The power held: a later power loss says nothing about it
  if( txRisk && ( txPolicy.stable(now) || (int) wanted <= txpQuarterDbm(TXP_11DBM) ) ) txRiskStore(false);
  if( wanted != logged ) {
    logged = wanted;
    if( txPolicy.haveRssi() ) {
      smLog(SM_LOG_INFO, "WiFi TX power %s dBm (RSSI average %d dBm)", txDbmText(wanted), txPolicy.rssiAverage());
    } else {
      smLog(SM_LOG_INFO, "WiFi TX power %s dBm", txDbmText(wanted));
    }
  }
  // Remember a stable level as the start level of the next start-up (only on change, to spare the flash)
  if( txPolicy.enabled && txPolicy.stable(now) && txStored != txpCode(txPolicy.current) ) {
    Preferences prefs;
    if( prefs.begin("net", false) ) {
      txStored = txpCode(txPolicy.current);
      prefs.putUChar("tx_last", txStored);
      prefs.end();
    }
  }
}

// Waits until a heavy network step may start (HeavyStepGate), without blocking the watchdog (#127)
static void heavyStepWait(void)
{
  uint32_t until = millis() + 5000UL; // Never wait longer than 5 s
  while( !heavyGate.allow(millis()) && (int32_t) (until - millis()) > 0 ) delay(100);
}

// Runs inside esp_restart(): Restart button, update, rollback
static void historyKeepOnRestart(void)
{
  if( historyKeepOff ) return;
  TimeKeep time = {};
  bool ppmKnown = false;
  if( timeSyncKeep(&time.ageS, &time.driftPpm, &ppmKnown) ) {
    time.flags = TIME_KEEP_SYNCED | ( ppmKnown ? TIME_KEEP_DRIFT : 0 );
  }
  historyKeepSave(historyKeep, powerHistory, hourHistory, time);
}

/******************************************************************/
void setup()
/*
short:         initial setup(), runes only one time
inputs:
outputs:
notes:         The MCP130/MCP120 supervisor keeps the chip in reset until the buffer capacitor
               is charged. The start-up delay below is not needed for that: it is a visible
               sign of life (the led runs through 256 colours in 2000 ms) before anything else.
Version :      DMK, Initial code
               V2.0: ESP32-C3 port
*******************************************************************/
{
  if( esp_reset_reason() == ESP_RST_SW ) historyKeepRestore(historyKeep, powerHistory, hourHistory, keptTime);
  historyKeep.magic = 0; // Whatever is left belongs to an earlier start
  esp_register_shutdown_handler(historyKeepOnRestart);
  startupDelayWithLed();

  // Debug and configuration output on the USB-C port; never block when no computer is attached
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  Serial.setTxTimeoutMs(0);
#endif

  logResetReason();
  otaInit(otaLogBridge);
  webAuthInit();

  // Define I/O
  pinMode(RST_PIN, INPUT_PULLUP); // Button on the board (also pulled up on the board)
  smartLedSetup();

  // Init with red led
  smartLedInit();

  // Say Hello to user
  for(uint8_t idx = 0; idx < 2; idx++ ) {
    smartLedFlash(BLUE);
    delay(150);
  }

  // Setup unique mqtt id and mqtt topic string
  create_unique_mqtt_topic_string(app_config.mqtt_topic);
  create_unigue_mqtt_id(app_config.mqtt_id);
  sprintf(mqtt_topic, MQTT_TOPIC);

  // Read config file or generate default
  configFileRead = readAppConfig(&app_config);
  if( !configFileRead ) {
    strcpy(app_config.mqtt_username, MQTT_USERNAME);
    strcpy(app_config.mqtt_password, MQTT_PASSWORD);
    strcpy(app_config.mqtt_remote_host, MQTT_REMOTE_HOST);
    strcpy(app_config.mqtt_remote_port, MQTT_REMOTE_PORT);
    app_config.mqtt_tls = MQTT_REMOTE_TLS;
    app_config.mqtt_tls_fallback = MQTT_TLS_FALLBACK_DEFAULT;
    strcpy(app_config.mqtt_plain_port, MQTT_PLAIN_PORT_DEFAULT);
    app_config.mqtt_qos = 1;
    app_config.mqtt2_tls = false;
    app_config.mqtt2_tls_fallback = MQTT_TLS_FALLBACK_DEFAULT;
    strcpy(app_config.mqtt2_plain_port, MQTT_PLAIN_PORT_DEFAULT);
    app_config.p1_baudrate[0] = '\0'; // Not set: the meter search finds the baud rate (#58)
    app_config.tcp_port = TCP_PORT_DEFAULT;
    app_config.log_level = LOG_LEVEL_DEFAULT;
    writeAppConfig(&app_config);
  }

  wifiManager.setMinimumSignalQuality(20);
  wifiManager.setTimeout(300);
  wifiManager.setSaveConfigCallback(saveConfigCallback);
  shouldSaveConfig = false;

  // The portal only asks for the WiFi network; MQTT servers, baud rate and update settings are set in the web interface

  // No 802.11b rates, also while connecting and for the configuration portal (see below)
  txPowerBegin();
  txInSetup = true;
  WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
    if( event != ARDUINO_EVENT_WIFI_STA_DISCONNECTED ) return;
    wifiLastReason = info.wifi_sta_disconnected.reason;
    if( info.wifi_sta_disconnected.reason == WIFI_REASON_ASSOC_LEAVE ) return; // Our own disconnect
    txWifiDrops = txWifiDrops + 1;
    // Connecting at start-up failed: the next attempt at full power (not in the portal, which has its own)
    if( txInSetup && WiFi.getMode() == WIFI_STA && WiFi.getTxPower() < WIFI_POWER_11dBm && txPolicy.ceiling >= TXP_11DBM ) WiFi.setTxPower(WIFI_POWER_11dBm);
  });
  delay(WIFI_START_DELAY_MS);
  netBoot(); // Device name and fixed address, before connecting
  WiFi.setHostname(deviceName); // Before the station interface exists
  WiFi.mode(WIFI_STA);
  txPowerApply(txWifiPower());
  esp_wifi_config_11b_rate(WIFI_IF_STA, true);
  if( netConfig.fixed ) netApply(netConfig); // DHCP is what the core does by itself
  wifiManager.setAPCallback(configPortalStarted);
  // A failed connection is retried before the portal opens (a router may still hold the old association
  // after a restart, for instance after an update)
  wifiManager.setConnectRetries(3);
  wifiManager.setConnectTimeout(20);

  // Diagnostics: are the stored WiFi credentials and the configuration there?
  bool storedWifi = wifiHasStoredCredentials();
  esp_err_t nvsState = nvs_flash_init(); // Already initialised by the core: ESP_OK
  // The stored name is shown locally; published messages get <wifi ssid> (#96)
  String storedSsid = storedWifi ? String(REMOTE_LOG_SSID_BEGIN) + wifiStoredSsid() + REMOTE_LOG_SSID_END : String("-");
  smLogSsid(SM_LOG_INFO, "Start-up: NVS %s, stored WiFi %s (%s), configuration file %s",
        nvsState == ESP_OK ? "ok" : esp_err_to_name(nvsState), storedWifi ? "yes" : "no",
        storedSsid.c_str(), configFileRead ? "read" : "not found, defaults used");
  if( !storedWifi && configFileRead ) {
    // Configured before but no WiFi stored: read again a few times before concluding it is gone
    for( uint8_t i = 0; i < 5 && !storedWifi; i++ ) {
      delay(1000);
      storedWifi = wifiHasStoredCredentials();
    }
    smLog(storedWifi ? SM_LOG_WARNING : SM_LOG_ERROR, "Configured before but no stored WiFi at first; after waiting: %s",
          storedWifi ? "found" : "still missing, opening the configuration portal");
  }

  // A WiFi change that was interrupted by a reset: new network, then old; autoConnect() does the portal
  wifiChangeBegin(otaLogBridge);

  // Blue led on. Will go GREEN if WiFi network is available or
  // stays BLUE when WiFi credentials are needed.
  smartLedColor(BLUE, ON);

  // First start after an update (image still unverified) with a stored network: no portal and no restart,
  // that would roll the update back at once. Keep trying to connect for the whole verification period;
  // only after that the update is rolled back.
  if( otaPendingVerify() && storedWifi ) {
    uint8_t attempt = 0;
    while( WiFi.status() != WL_CONNECTED ) {
      if( millis() > otaPendingLimitMs() ) otaRollbackNow(); // Does not return
      attempt++;
      WiFi.begin();
      uint32_t t = millis();
      while( WiFi.status() != WL_CONNECTED && millis() - t < 20000UL ) delay(100);
      if( WiFi.status() == WL_CONNECTED ) break;
      smLog(SM_LOG_WARNING, "New firmware, WiFi attempt %u failed (reason %u, %s), trying again", (unsigned) attempt,
            (unsigned) wifiLastReason, wifiReasonName(wifiLastReason));
      WiFi.disconnect(false, false);
      delay(2000);
    }
    if( attempt > 1 ) smLog(SM_LOG_INFO, "New firmware: WiFi connected after %u failed attempt(s)", (unsigned) ( attempt - 1 ));
  }

  if( !wifiManager.autoConnect("MNEXT EMON Config")) {
    delay(1000);
    ESP.restart();
  }

  {
    Preferences prefs;
    if( prefs.begin("net", false) ) {
      String why = prefs.getString("wififail", "");
      if( why.length() > 0 ) {
        smLog(SM_LOG_WARNING, "An earlier start opened the WiFi portal: %s", why.c_str());
        prefs.remove("wififail");
      }
      prefs.end();
    }
  }

  // Keep WiFi transmit bursts short: no 802.11b rates. A 1 Mbit/s 802.11b frame can take >10 ms,
  // longer than the buffer capacitor covers at the P1 current limit (hardware design v3, section 5.4 and 7).
  // Power save (modem sleep) is off: with it on the MQTT connection dropped and DNS/NTP answers came late.
  // The average WiFi current is higher then (see hardware/docs/verification.md).
  WiFi.setSleep(false);
  txInSetup = false;
  if( txWifiDrops != 0 ) {
    if( txPolicy.current < TXP_11DBM ) txPolicy.set(TXP_11DBM, millis()); // An attempt failed: at least 11 dBm
    txWifiDropsSeen = txWifiDrops;
  }
  txPowerApply(txWifiPower()); // Also back from the configuration portal power (8.5 dBm)
  esp_wifi_config_11b_rate(WIFI_IF_STA, true);
  heavyGate.reset(millis());
  smLogSsid(SM_LOG_INFO, "WiFi connected to " REMOTE_LOG_SSID_BEGIN "%s" REMOTE_LOG_SSID_END ", IP %s, RSSI %d dBm",
        WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), WiFi.RSSI());

  // Start-up order: DNS works, then the clock is set over NTP, and only then the rest (update check,
  // MQTT, web server). At most 10 s for DNS plus 3 x 5 s for NTP; without answers the kit starts
  // anyway and keeps trying in the background (timeSyncLoop()).
  loadDnsSettings();
  applyFixedDns(true);
  initBlinkBegin();
  timeSyncSetWaitHook(initBlinkUpdate);
  timeSyncBegin(otaLogBridge);
  if( keptTime.flags & TIME_KEEP_SYNCED ) {
    timeSyncRestore(keptTime.ageS, keptTime.driftPpm, ( keptTime.flags & TIME_KEEP_DRIFT ) != 0);
  }
  timeSyncStartup(10000, 5000);

  //
  // Update config if needed
  //
  if(shouldSaveConfig) {
    if( !writeAppConfig(&app_config) ) {
      smLog(SM_LOG_ERROR, "Could not save the configuration");
    }
  }

  // Update check before MQTT starts (hard 5 s budget, nothing at all when auto-update is off). The heavy
  // steps (update check, TLS handshake) follow each other at least HEAVY_STEP_GAP_MS apart (#127).
  heavyStepWait();
  heavyGate.start(millis());
  otaBootCheck();
  heavyGate.done(millis());

  mqttFailover.init(mqtt_secondary_configured(), millis());
  mqtt_policy_begin();
  heavyStepWait();
  heavyGate.start(millis());
  mqtt_init(mqttFailover.activeServer());

  // Setup TCP/IP server
  tcpServer.begin(app_config.tcp_port);

  // Web server initialization
  server.on("/", handleRoot);               // Call the 'handleRoot' function when a client requests URI "/"
  server.on("/data", handleDataApi);        // Call the 'handleDataApi' function when a client requests URI "/data"
  server.on("/logging", handleLoggingApi);  // Event log as JSON, optional ?level=debug|info|warning|error (minimum)
  server.on("/update/install", HTTP_POST, handleUpdateInstall); // Install the version the check found
  server.on("/update/check", HTTP_POST, handleUpdateCheck); // Check for a new firmware now (not the 5 min minimum)
  webApiBegin();
  server.onNotFound(handleNotFound);        // When a client requests an unknown URI (i.e. something other than "/"), call function "handleNotFound"
  server.begin();                           // Actually start the server

  // Initialize the data stores with zero
  for ( uint16_t i=0; i < WEBSERVERDATALENGTH; i++ ) {
    dataActualPowerConsumption[i] = 0; // Actual power consumpation kW
    dataActualPowerProduction[i] = 0; // Actual power production kW
    dataEnergyConsumption1[i] = 0; // Energy 1 consumption Kwh
    dataEnergyConsumption2[i] = 0; // Energy 2 consumption kWh
    dataEnergyProduction1[i] = 0; // Energy 1 production kWh
    dataEnergyProduction2[i] = 0; // Energy 2 production kWh
  }

  Serial.printf("\n");
  Serial.printf("************ DIY Smartmeter KIT********************\n");
  Serial.printf("ESP32-C3 info\n");
  Serial.printf("\tSDK Version     : %s\n", ESP.getSdkVersion() );
  Serial.printf("\tCore Version    : %d.%d.%d\n", ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH);
  Serial.printf("\tCore Frequency  : %d Mhz\n", ESP.getCpuFreqMHz());
  Serial.printf("\tLast reset      : %d\n", (int) esp_reset_reason() );

  Serial.printf("MQTT settings\n");
  Serial.printf("\tmqtt_username   : %s\n", app_config.mqtt_username);
  Serial.printf("\tmqtt_id         : %s\n", app_config.mqtt_id);
  Serial.printf("\tmqtt_topic      : %s\n", mqtt_topic);
  Serial.printf("\tmqtt_remote_host: %s\n", app_config.mqtt_remote_host);
  Serial.printf("\tmqtt_remote_port: %s\n", app_config.mqtt_remote_port);
  Serial.printf("\tmqtt_tls        : %s (fallback %s, plain port %s)\n", app_config.mqtt_tls ? "on" : "off",
                app_config.mqtt_tls_fallback ? "on" : "off", app_config.mqtt_plain_port);
  if( mqtt_secondary_configured() ) {
    Serial.printf("\tmqtt2_username  : %s\n", app_config.mqtt2_username);
    Serial.printf("\tmqtt2_remote_host: %s\n", app_config.mqtt2_remote_host);
    Serial.printf("\tmqtt2_remote_port: %s\n", app_config.mqtt2_remote_port);
    Serial.printf("\tmqtt2_tls       : %s (fallback %s, plain port %s)\n", app_config.mqtt2_tls ? "on" : "off",
                  app_config.mqtt2_tls_fallback ? "on" : "off", app_config.mqtt2_plain_port);
  } else {
    Serial.printf("\tmqtt2 (secondary): none\n");
  }
  Serial.printf("\tIP address      : %s\n", WiFi.localIP().toString().c_str());

  Serial.printf("DSMR settings\n");
  Serial.printf("\tP1 Baudrate     : %ld baud%s\n", p1EffectiveBaud(), app_config.p1_baudrate[0] == '\0' ? " (not set)" : "");

  // Setup mDNS Service
  if ( MDNS.begin(deviceName) ) {
    MDNS.addService("http", "tcp", 80);     // Webserver
    MDNS.addService("p1data", "tcp", app_config.tcp_port); // TCP/IP P1 data provider server
    Serial.printf("mDNS\n");
    Serial.printf("\tmDNS URL        : %s.local\n", deviceName);
    Serial.printf("\tWeb server      : %s.local:80\n", deviceName);
    Serial.printf("\tData server     : %s.local:%u\n", deviceName, (unsigned) app_config.tcp_port);
  } else {
    smLog(SM_LOG_ERROR, "Could not start the mDNS service");
  }

  Serial.printf("***************************************************\n\n");
  Serial.flush();

  // P1 port on UART1, receive only
  p1_uart_begin();

  p1LastTelegramMs = millis();

  DEBUG_PRINTF("\n\r%s\n\r", "Debug mode ON ..." );

  // Initialise FSM
  initFSM(STATE_START, EV_IDLE);
}

/******************************************************************/
void loop()
/*
short:         loop(), runs forever executing FSM
inputs:
outputs:
notes:         MS, Not full implementation of FSM; a lot of logic still in loop()
Version :      DMK, Initial code
               V2.0: factory reset by holding the button while running
*******************************************************************/
{

  initBlinkUpdate();

  // Keep the fixed DNS servers (DHCP renewals and reconnects put the router's DNS back)
  static uint32_t dnsCheckedMs = 0;
  if( millis() - dnsCheckedMs >= 5000 ) {
    dnsCheckedMs = millis();
    if( WiFi.status() == WL_CONNECTED ) {
      applyFixedDns(false);
      remoteLogRememberOwn(WiFi.localIP().toString().c_str()); // Never published (#126)
      remoteLogRememberOwn(WiFi.gatewayIP().toString().c_str());
    }
  }

  // Factory reset: button held for FACTORY_RESET_HOLD_MS
  checkFactoryReset();

  // WiFi change from the web interface (non-blocking)
  wifiChangeLoop();
  netLoop();

  // Event log to MQTT (non-blocking, rate limited)
  remoteLogLoop();

  // Restart requested from the web interface (after the answer was sent)
  if( webRestartAtMs != 0 && (int32_t) ( millis() - webRestartAtMs ) >= 0 ) {
    Serial.flush();
    ESP.restart();
  }

  // NTP sync, paused while an OTA download runs (state checked once per second)
  static uint32_t otaCheckedMs = 0;
  static bool otaDownloading = false;
  if( millis() - otaCheckedMs >= 1000 ) {
    otaCheckedMs = millis();
    otaDownloading = ( otaStatusJson().indexOf("downloading") >= 0 );
  }
  timeSyncLoop(otaDownloading);

  txPowerLoop();

  // Log WiFi loss and recovery (the ESP32 reconnects by itself)
  bool wifiConnected = ( WiFi.status() == WL_CONNECTED );
  if( wifiChangeActive() ) {
    wifiWasConnected = wifiConnected; // The change logs its own result
  } else if( wifiConnected != wifiWasConnected ) {
    if( wifiConnected ) {
      heavyGate.reset(millis());
      smLog(SM_LOG_INFO, "WiFi reconnected, IP %s, RSSI %d dBm", WiFi.localIP().toString().c_str(), WiFi.RSSI());
    } else {
      smLog(SM_LOG_WARNING, "WiFi connection lost");
    }
    wifiWasConnected = wifiConnected;
  }

  // Check for IP connection
  if( wifiConnected ) {

    // The MQTT client runs in its own task and reconnects by itself; only log its events here
    mqtt_log_events();
    mqtt_failover_update();
    mqtt_buffer_step();

    // Handle HTTP web server (mDNS runs in its own task on the ESP32)
    server.handleClient(); // Listen for HTTP requests from clients

    // Handle the TCP data server clients
    tcpClientsMaintain();
    tcpNamesLoop();
    uint8_t i = 0;
    bool foundOpenWiFiClient = false;
    WiFiClient client = tcpServer.accept();
    if (client) { // we have a new client
      while ( !foundOpenWiFiClient && i < TCP_DATA_SERVER_MAX_CLIENTS ) {
        if ( !tcpServerClient[i].connected() ) {
          tcpServerClient[i] = client;
          tcpServerClient[i].setNoDelay(true);
          tcpKeepAlive(tcpServerClient[i]);
          char t[] = "DIY Smartmeter P1\n";
          tcpServerClient[i].write((const uint8_t *) t, strlen(t));
          foundOpenWiFiClient = true;
        }
        i++;
      }

      if ( !foundOpenWiFiClient ) { // No client found, all clients are already connected
        char t[] = "DIY Smartmeter P1 - too many clients connected.\n";
        client.write((const uint8_t *) t, strlen(t));
        client.stop();
      }
    }

  }

  // Capture P1 messages. If P1 msg is available raise MQTT event
  if( true == capture_p1() ) {
    p1LastTelegramMs = millis();
    p1TelegramSeen = true;
    p1TelegramCount++;
    p1Average.push(p1_buf);
    // CRC errors are common on some meters (up to 40 % of the telegrams): one warning per 24 h with the counts
    // of that period instead of one per error. Counts only, no telegram content.
    if( millis() - p1CrcReportMs >= P1_CRC_REPORT_MS ) {
      uint32_t errors = p1Average.wrongCrcCount() - p1CrcReportErrors;
      uint32_t telegrams = p1TelegramCount - p1CrcReportTelegrams;
      if( errors > 0 ) {
        smLog(SM_LOG_WARNING, "P1 telegram CRC errors in the last 24 h: %u of %u telegrams", (unsigned) errors, (unsigned) telegrams);
      }
      p1CrcReportMs = millis();
      p1CrcReportErrors = p1Average.wrongCrcCount();
      p1CrcReportTelegrams = p1TelegramCount;
    }
    if( p1ScanActive ) p1ScanFound();
    else if( app_config.p1_baudrate[0] == '\0' ) p1SaveDefaultBaud();
    webParseMeterIdent(p1_buf, p1MeterCode, p1MeterModel);
    otaNotifyTelegram();
    p1_time = timeSyncUnix();
    totalsValid = webParseP1Totals(p1_buf, &totalsLastConsWh, &totalsLastProdWh);
    if( totalsValid ) webHhUpdate(&hourHistory, p1_time, totalsLastConsWh, totalsLastProdWh);
    int32_t netW;
    if( webParseP1NetPower(p1_buf, &netW) ) webPwUpdate(&powerHistory, p1_time, netW);
    if( p1Silent ) {
      smLog(SM_LOG_INFO, "P1 telegrams received again");
      p1Silent = false;
    }
    if ( millis() > webserverTimer + WEBSERVERDATASAMPLERATE ) {
      addWebDataP1(p1_buf);
      webserverTimer = millis();
    }
    for ( uint8_t i=0; i < TCP_DATA_SERVER_MAX_CLIENTS; i++ ) {
      if ( tcpServerClient[i].connected() ) { // Send the P1 data to the connected client
        tcpServerClient[i].write((const uint8_t *) p1_buf, strlen(p1_buf));
      }
    }
    raiseEvent(EV_P1_AVAILABLE);
  }

  p1ScanStepper();
  p1AutoScanStepper();

  // Warn once when the meter stops sending
  if( !p1Silent && millis() - p1LastTelegramMs > P1_SILENCE_WARNING_MS ) {
    smLog(SM_LOG_WARNING, "No P1 telegram for %d s (cable, baudrate %ld?)", P1_SILENCE_WARNING_MS / 1000, p1EffectiveBaud());
    p1Silent = true;
  }

  // Over-the-air update, in small steps. Only starts or reboots with no publish in flight and
  // no partial P1 telegram in the buffer.
  otaStep(mqttConnected, ( mqttClient != NULL && esp_mqtt_client_get_outbox_size(mqttClient) > 0 ) ||
          ( mqttLastPublishMs != 0 && millis() - mqttLastPublishMs < SEND_GAP_MS ) || ( mqttConnected && publishBuffer.count() > 0 ),
          p1_msg_state != P1_MSG_S0 || Serial1.available() > 0);

  //
  // Handle heartbeat (Ticker.h causes crashes)
  //
  uint32_t heartbeat_cur = millis();
  uint32_t heartbeat_elapsed = heartbeat_cur - heartbeat_prev;
  if( heartbeat_elapsed >= HEARTBEAT_UPDATE_INTERVAL_SEC ) {

    //
    heartbeat_prev = heartbeat_cur;

    // Call the heartbeat fp
    if( fsm[state][event].heartbeat != NULL) {
      fsm[state][event].heartbeat();
    }
  }
}

/******************************************************************/
void tcpKeepAlive(WiFiClient &client)
/*
short:      Let the TCP stack detect a P1 data client that vanished without closing the connection
inputs:     client
outputs:
notes:      Probe after 30 s of silence, every 5 s, drop after 3 misses (about 45 s). Without a P1
            meter nothing is ever written, so a dead client would otherwise stay connected.
Version :   V2.5
*******************************************************************/
{
  int fd = client.fd();
  if( fd < 0 ) {
    return;
  }
  int on = 1, idle = 30, interval = 5, count = 3;
  setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval));
  setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count));
}

/******************************************************************/
void tcpClientsMaintain()
/*
short:      Free the slots of P1 data clients that are gone
inputs:
outputs:
notes:      Data sent by a client is read and thrown away: connected() peeks at the socket and keeps
            answering "connected" while unread data is waiting, also after the client closed.
Version :   V2.5
*******************************************************************/
{
  for( uint8_t i = 0; i < TCP_DATA_SERVER_MAX_CLIENTS; i++ ) {
    if( !tcpServerClient[i] ) {
      continue;
    }
    while( tcpServerClient[i].available() > 0 ) {
      tcpServerClient[i].read();
    }
    if( !tcpServerClient[i].connected() ) {
      tcpServerClient[i].stop();
    }
  }
}

/******************************************************************/
static void tcpNamesLoop(void)
/*
short:      Look up the DNS name of each TCP data client with a PTR query (#158)
inputs:
outputs:    tcpNames
notes:      Called from loop(), never waits. One query at a time: two attempts of 2 s at the DNS server in
            use, then the same at the second one.
Version :   V2.5
*******************************************************************/
{
  static WiFiUDP udp;
  static int8_t slot = -1; // Client being looked up
  static uint8_t server = 0, attempt = 0;
  static uint32_t sentMs = 0;
  static uint8_t query[RDNS_QUERY_SIZE];
  static size_t queryLen = 0;
  bool send = false, next = false;

  for( uint8_t i = 0; i < TCP_DATA_SERVER_MAX_CLIENTS; i++ ) {
    uint32_t ip = tcpServerClient[i].connected() ? (uint32_t) tcpServerClient[i].remoteIP() : 0;
    if( ip == tcpNames[i].ip ) continue;
    tcpNames[i].ip = ip;
    tcpNames[i].done = ip == 0;
    tcpNames[i].name[0] = '\0';
    if( slot == i ) { udp.stop(); slot = -1; }
  }

  if( slot < 0 ) {
    for( uint8_t i = 0; i < TCP_DATA_SERVER_MAX_CLIENTS && slot < 0; i++ ) {
      if( !tcpNames[i].done ) slot = i;
    }
    if( slot < 0 ) return;
    server = 0;
    attempt = 0;
    IPAddress client(tcpNames[slot].ip);
    const uint8_t octets[4] = {client[0], client[1], client[2], client[3]};
    queryLen = rdnsBuildQuery(query, sizeof(query), (uint16_t) esp_random(), octets);
    send = true;
  } else if( udp.parsePacket() > 0 ) {
    uint8_t packet[RDNS_PACKET_SIZE];
    int len = udp.read(packet, sizeof(packet));
    if( len > 0 && udp.remoteIP() == WiFi.dnsIP(server) && udp.remotePort() == 53 ) {
      RdnsResult result = rdnsParse(packet, (size_t) len, query, queryLen, tcpNames[slot].name, RDNS_NAME_SIZE);
      if( result == RDNS_FOUND ) {
        tcpNames[slot].done = true;
        udp.stop();
        slot = -1;
        return;
      }
      next = result == RDNS_NONE;
    }
  }

  if( !send && !next && millis() - sentMs >= 2000 ) {
    if( attempt == 0 ) {
      attempt = 1;
      send = true;
    } else {
      next = true;
    }
  }
  if( next ) {
    server++;
    attempt = 0;
    send = true;
  }
  if( !send ) return;

  // Skip a server that is not set, or the same one twice
  while( server < 2 && ((uint32_t) WiFi.dnsIP(server) == 0 || (server == 1 && WiFi.dnsIP(1) == WiFi.dnsIP(0))) ) {
    server++;
  }
  if( server >= 2 ) {
    tcpNames[slot].done = true;
    udp.stop();
    slot = -1;
    return;
  }
  sentMs = millis(); // A failed send times out like a lost packet
  if( udp.beginPacket(WiFi.dnsIP(server), 53) ) {
    udp.write(query, queryLen);
    udp.endPacket();
  }
}

/******************************************************************/
void checkFactoryReset()
/*
short:      Factory reset when the button is held for FACTORY_RESET_HOLD_MS
inputs:
outputs:
notes:      GPIO9 is a strapping pin: held low at power-up the ESP32-C3 starts the ROM
            download mode, so the reset is done while the firmware runs.
Version :   V2.0: ESP32-C3 port
*******************************************************************/
{
  if( 0 != digitalRead(RST_PIN) ) {
    resetPressedSince = 0;
    return;
  }
  if( resetPressedSince == 0 ) {
    resetPressedSince = millis() | 1; // never 0 while pressed
    return;
  }
  if( millis() - resetPressedSince < FACTORY_RESET_HOLD_MS ) {
    return;
  }

  smLog(SM_LOG_WARNING, "Factory reset");
  historyKeepOff = true;
  wifiManager.resetSettings();
  deleteAppConfig();
  webAuthWipe();
  const char *wipeNamespaces[] = { "ota", "time", "net" };
  for( uint8_t n = 0; n < 3; n++ ) {
    Preferences wipe;
    if( wipe.begin(wipeNamespaces[n], false) ) {
      wipe.clear();
      wipe.end();
    }
  }
  while(0 == digitalRead(RST_PIN)) {
     smartLedFlash(BLUE);
     delay(250);
  }
  ESP.restart();
}


/******************************************************************
*
* MQTT section
*
******************************************************************/

/******************************************************************/
void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
/*
short:      Event handler of the ESP-IDF MQTT client (runs in the MQTT task)
inputs:
outputs:
notes:      Only sets flags, loop() logs them. The client reconnects by itself.
Version :   V2.1
*******************************************************************/
{
  esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t) event_data;

  switch( (esp_mqtt_event_id_t) event_id ) {
    case MQTT_EVENT_CONNECTED:
      mqttConnected = true;
      mqttEventFlags |= MQTT_EV_CONNECTED;
      break;

    case MQTT_EVENT_DISCONNECTED:
      mqttConnected = false;
      mqttEventFlags |= MQTT_EV_DISCONNECTED;
      break;

    case MQTT_EVENT_ERROR:
      if( event->error_handle != NULL ) {
        mqttErrorType = event->error_handle->error_type;
        mqttErrorCode = ( event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED )
                        ? event->error_handle->connect_return_code
                        : event->error_handle->esp_tls_last_esp_err;
        mqttErrorEspErr = event->error_handle->esp_tls_last_esp_err;
        mqttErrorTlsErr = event->error_handle->esp_tls_stack_err;
        mqttErrorVerifyFlags = event->error_handle->esp_tls_cert_verify_flags;
        mqttErrorSeen = true;
        mqttEventFlags |= MQTT_EV_ERROR;
      }
      break;

    case MQTT_EVENT_PUBLISHED:
      mqttAckedId = event->msg_id;
      break;

    default:
      break;
  }
}

/******************************************************************/
void mqtt_log_events()
/*
short:      Write the events of the MQTT task to the event log
inputs:
outputs:
notes:
Version :   V2.1
*******************************************************************/
{
  uint8_t flags = mqttEventFlags;
  if( flags == 0 ) {
    return;
  }
  mqttEventFlags &= ~flags;

  // TX power (#130): a failed or dropped connection means full power; a WiFi loss is handled by its own event
  if( ( flags & ( MQTT_EV_DISCONNECTED | MQTT_EV_ERROR ) ) && WiFi.status() == WL_CONNECTED ) {
    txPolicy.onMqttFailure(millis());
  }
  if( ( flags & MQTT_EV_CONNECTED ) && mqttConnected ) txPolicy.onMqttConnected(millis());

  uint8_t srv = mqttFailover.activeServer();
  MqttTlsPolicy &policy = mqttTlsPolicy[srv];
  const char *role = mqtt_role(srv);
  const char *host = mqtt_server_host(srv);
  const char *port = mqtt_server_port(srv);
  uint32_t now = millis();

  if( flags & (MQTT_EV_ERROR | MQTT_EV_CONNECTED) ) heavyGate.done(now); // The handshake is over (#127)
  if( flags & MQTT_EV_ERROR ) {
    int verify = mqttErrorVerifyFlags;
    const char *text = mqttErrorText(mqttErrorType, mqttErrorEspErr, mqttErrorTlsErr, verify);
    mqttFailover.onError(mqttErrorCode);
    if( mqttIsCertificateWarning(verify) ) {
      // A certificate problem is a warning, logged when the reason changes and not on every reconnect
      policy.onTlsCertificateFailure(verify, now);
      if( verify != mqttCertLogged[srv] ) {
        mqttCertLogged[srv] = verify;
        smLog(SM_LOG_WARNING, "MQTT %s certificate problem: %s; encrypted but server not verified (%s:%s)",
              role, text, host, port);
      }
    } else {
      bool attemptLogged = false;
      if( mqttErrorType == MQTT_ERROR_TYPE_TCP_TRANSPORT ) {
        bool tlsMode = ( policy.mode == MQTTT_STRICT || policy.mode == MQTTT_LENIENT );
        int attemptNo = tlsMode ? policy.attempt + 1 : 0;
        policy.onTlsTransportFailure(now);
        mqttTransportText[srv] = text[0] != '\0' ? text : "no TLS connection";
        if( tlsMode ) {
          mqttLastAttempts[srv] = attemptNo;
          smLog(SM_LOG_WARNING, "MQTT %s %s: TLS attempt %d/%d failed (%s)", role, host, attemptNo, MQTT_TLS_ATTEMPTS,
                mqttTransportText[srv]);
          attemptLogged = true;
        }
      }
      if( !attemptLogged ) smLog(SM_LOG_ERROR, "MQTT %s error type %d, code %d%s%s, retry in %d s (%s:%s)", role,
            mqttErrorType, mqttErrorCode, text[0] != '\0' ? ": " : "", text,
            (int) (mqttFailover.reconnectTimeoutMs() / 1000), host, port);
    }
  }
  if( flags & MQTT_EV_DISCONNECTED ) {
    mqttFailover.onDisconnected(now);
    mqttLastStatus.record(srv, MQTTL_DISCONNECTED, now);
    policy.onDisconnected(now);
    smLog(SM_LOG_WARNING, "MQTT disconnected from %s %s:%s", role, host, port);
    smartLedFlash(RED); // Added to see when MQTT is not connected (#26)
  }
  if( flags & MQTT_EV_CONNECTED ) {
    bool probe = mqttFailover.isProbing();
    bool tlsProbe = policy.isProbing();
    mqttFailover.onConnected(now);
    mqttLastStatus.record(srv, MQTTL_LOGGED_IN, now);
    policy.onConnected(now);
    if( probe ) {
      smLog(SM_LOG_INFO, "MQTT primary reachable again, switching back");
    }
    smLog(SM_LOG_INFO, "MQTT connected to %s %s:%s", role, host, port);
    if( policy.mode == MQTTT_STRICT && ( tlsProbe || mqttCertLogged[srv] != 0 ) ) {
      mqttCertLogged[srv] = 0;
      smLog(SM_LOG_INFO, "MQTT %s %s:%s back to TLS with a verified certificate", role, host, port);
    }
  }
}

/******************************************************************/
const char *mqtt_role(uint8_t server)
{
  return server == 0 ? "primary" : "secondary";
}

const char *mqtt_server_host(uint8_t server)
{
  return server == 0 ? app_config.mqtt_remote_host : app_config.mqtt2_remote_host;
}

const char *mqtt_server_port(uint8_t server)
{
  return server == 0 ? app_config.mqtt_remote_port : app_config.mqtt2_remote_port;
}

bool mqtt_secondary_configured(void)
{
  return app_config.mqtt2_remote_host[0] != '\0';
}

const char *mqtt_server_plain_port(uint8_t server)
{
  return server == 0 ? app_config.mqtt_plain_port : app_config.mqtt2_plain_port;
}

static bool mqtt_server_tls(uint8_t server)
{
  return server == 0 ? app_config.mqtt_tls : app_config.mqtt2_tls;
}

static bool mqtt_server_tls_fallback(uint8_t server)
{
  return server == 0 ? app_config.mqtt_tls_fallback : app_config.mqtt2_tls_fallback;
}

// Mode shown for a server: during a strict probe the mode it returns to
static MqttTlsMode mqtt_shown_mode(uint8_t server)
{
  const MqttTlsPolicy &p = mqttTlsPolicy[server];
  return p.probing ? p.baseMode : p.mode;
}

// Port the current mode connects to: TLS port, or the plain port after a fallback
int mqtt_server_port_in_use(uint8_t server)
{
  if( mqtt_shown_mode(server) == MQTTT_PLAIN_FALLBACK ) {
    return atoi(mqtt_server_plain_port(server));
  }
  return atoi(mqtt_server_port(server));
}

const char *mqtt_tls_warning(uint8_t server)
{
  const MqttTlsPolicy &p = mqttTlsPolicy[server];
  MqttTlsMode shown = mqtt_shown_mode(server);
  if( shown == MQTTT_LENIENT ) {
    const char *text = mqttErrorText(0, 0, 0, p.getVerifyFlags());
    return text[0] != '\0' ? text : "certificate not verified";
  }
  if( shown == MQTTT_PLAIN_FALLBACK ) {
    return p.getReason() == MQTTT_REASON_TIME_LIMIT ? "no time synchronisation" : mqttTransportText[server];
  }
  return "";
}

/******************************************************************/
void mqtt_policy_begin(void)
/*
short:      Start the TLS policy of both servers from the configuration (start-up and settings change)
inputs:
outputs:
notes:      The mode is kept in RAM only
Version :   V2.6 (#76)
*******************************************************************/
{
  uint32_t now = millis();
  for( uint8_t i = 0; i < 2; i++ ) {
    mqttTlsPolicy[i].begin(mqtt_server_tls(i), mqtt_server_tls_fallback(i), now);
    mqttCertLogged[i] = 0;
    mqttWaitLogged[i] = false;
    mqttTransportText[i] = "no TLS connection";
  }
  mqttWaitingForTime = false;
}

// A server that becomes active again keeps its mode (lenient, plain) but its timers start now
static void mqtt_policy_resume(uint8_t server)
{
  MqttTlsPolicy &p = mqttTlsPolicy[server];
  uint32_t now = millis();
  if( p.probing ) {
    p.probing = false;
    p.mode = p.baseMode;
  }
  p.connected = false;
  p.transportError = false;
  p.pendingReconnect = false;
  p.noConnSince = now;
  p.waitSince = now;
  if( p.mode == MQTTT_LENIENT || p.mode == MQTTT_PLAIN_FALLBACK ) {
    p.nextProbeAt = now + MQTT_PROBE_DELAY_1_MS;
    p.probeIndex = 0;
  }
}

/******************************************************************/
static void mqtt_tls_update(void)
/*
short:      Let the TLS policy of the active server decide and recreate the client in the mode it asks for
inputs:
outputs:
notes:      Called from loop() before the failover state machine. The policy handles the modes of one
            server first; failover only gets a failure when the policy has no more modes.
Version :   V2.6 (#76)
*******************************************************************/
{
  static bool wasSynced = false;
  uint32_t now = millis();
  bool synced = timeSynced();
  uint8_t srv = mqttFailover.activeServer();
  MqttTlsPolicy &p = mqttTlsPolicy[srv];

  if( synced && !wasSynced ) {
    p.onTimeSynced(now);
  }
  wasSynced = synced;

  MqttTlsMode before = p.mode;
  MqttTlsDecision d = p.update(now, synced);
  const char *role = mqtt_role(srv);

  if( d.waitingForTime ) {
    if( !mqttWaitLogged[srv] ) {
      mqttWaitLogged[srv] = true;
      smLog(SM_LOG_WARNING, "MQTT %s waiting for time synchronisation (TLS), the client starts when the time is known", role);
    }
  } else {
    mqttWaitLogged[srv] = false;
  }

  if( d.action == MQTTT_RECONNECT ) {
    if( d.mode == MQTTT_PLAIN_FALLBACK && before != MQTTT_PLAIN_FALLBACK ) {
      smLog(SM_LOG_INFO, "Memory free %lu, largest block %lu bytes", (unsigned long) ESP.getFreeHeap(),
            (unsigned long) ESP.getMaxAllocHeap());
      smLog(SM_LOG_WARNING, "MQTT %s: plain MQTT on port %s, TLS failed %dx (%s), retried later (%s)", role,
            mqtt_server_plain_port(srv), (int) mqttLastAttempts[srv], mqtt_tls_warning(srv), mqtt_server_host(srv));
    }
    // The client is replaced, so failover gets no disconnect event: start its timer again
    mqttFailover.onDisconnected(now);
    mqttFailover.noConnSince = now;
    mqttClientWanted = true;
  } else if( mqttWaitingForTime && !d.waitingForTime ) {
    mqttClientWanted = true;
  }
  // The client is created when no other heavy step is running and the gap has passed; never during an
  // update check or download (#127)
  if( heavyGate.stuck(now, 30000UL) ) heavyGate.done(now);
  if( mqttClientWanted && otaIsIdle() && heavyGate.allow(now) ) {
    mqttClientWanted = false;
    heavyGate.start(now);
    mqtt_init(mqttFailover.activeServer());
  }

  // Failover is held while the policy still has a mode to try
  bool moreModes = p.tlsWanted && p.fallbackEnabled && !p.serverFailed() && !mqttConnected &&
                   ( p.mode == MQTTT_STRICT || p.mode == MQTTT_LENIENT ) && !p.isProbing() && p.transportError;
  if( moreModes || ( d.waitingForTime && !p.serverFailed() ) ) {
    mqttFailover.noConnSince = now;
  } else if( d.waitingForTime ) {
    mqttFailover.noConnSince = now - MQTT_FAIL_AFTER_MS; // Time limit reached and no fallback: a server failure
  }
}

/******************************************************************/
#define MQTT_FLUSH_BEFORE_RESTART_MS 30000UL

void sketchFreeNetworkMemory()
{
  if( mqttClient == NULL ) return;
  smLog(SM_LOG_INFO, "MQTT paused for the update, telegrams are kept");
  esp_mqtt_client_stop(mqttClient);
  esp_mqtt_client_destroy(mqttClient);
  mqttClient = NULL;
  mqttConnected = false;
  mqttEventFlags = 0;
  mqttAckedId = -1;
  publishBuffer.abortSend();
  mqttFailover.onDisconnected(millis());
  mqttClientWanted = true; // Created again when the update code is idle
}

// The update is installed: connect once more and send what waits, for a limited time (#144)
bool sketchFlushBeforeRestart()
{
  static uint32_t startedAt = 0; // 0 = not started
  if( publishBuffer.count() == 0 ) return true;
  if( startedAt == 0 ) {
    startedAt = millis() | 1;
    smLog(SM_LOG_INFO, "Sending %u waiting telegrams before the restart", (unsigned) publishBuffer.count());
    mqttClientWanted = false;
    mqtt_init(mqttFailover.activeServer());
    return false;
  }
  if( millis() - startedAt < MQTT_FLUSH_BEFORE_RESTART_MS ) return false;
  smLog(SM_LOG_WARNING, "%u telegrams not sent, lost by the restart", (unsigned) publishBuffer.count());
  return true;
}

void mqtt_failover_update(void)
/*
short:      Let the failover state machine decide and switch the client to the other server
inputs:
outputs:
notes:      Called from loop(); one log entry per switch with the reason
Version :   V2.5
*******************************************************************/
{
  // Paused for an update: the timers of the TLS policy and the failover start again afterwards (#144)
  static bool paused = false;
  if( mqttClient == NULL && !otaIsIdle() ) {
    paused = true;
    return;
  }
  if( paused ) {
    paused = false;
    mqtt_policy_resume(mqttFailover.activeServer());
    mqttFailover.noConnSince = millis();
  }
  mqtt_tls_update();
  MqttFailoverDecision d = mqttFailover.update(millis());
  if( d.action == MQTTF_NONE ) {
    return;
  }
  uint8_t to = ( d.action == MQTTF_SWITCH_TO_SECONDARY ) ? 1 : 0;
  const char *from = mqtt_role(1 - to);
  const char *target = mqtt_role(to);

  switch( d.reason ) {
    case MQTTF_REASON_UNREACHABLE:
      smLog(SM_LOG_WARNING, "MQTT %s unreachable (state %d), switching to %s", from, mqttFailover.getLastError(), target);
      break;
    case MQTTF_REASON_PUBLISH_FAILED:
      smLog(SM_LOG_WARNING, "MQTT %s publish failed %d times in a row, switching to %s", from, MQTT_FAIL_PUBLISHES, target);
      break;
    case MQTTF_REASON_PROBE_PRIMARY:
      smLog(SM_LOG_DEBUG, "MQTT probing primary");
      break;
    case MQTTF_REASON_PROBE_FAILED:
      smLog(SM_LOG_DEBUG, "MQTT primary probe failed (state %d), back to secondary", mqttFailover.getLastError());
      break;
    case MQTTF_REASON_BOTH_DOWN:
      smLog(SM_LOG_WARNING, "MQTT both servers down, retrying %s", target);
      break;
    default:
      break;
  }
  mqtt_policy_resume(to);
  mqtt_init(to);
}

// Trust anchors for MQTT over TLS: only the roots in MqttCerts.h, not the full CA bundle of the core (flash).
// Parsed on the first TLS connection and then kept.
static esp_err_t mqtt_ca_attach(void *conf)
{
  static mbedtls_x509_crt roots;
  static bool parsed = false;
  if( !parsed ) {
    mbedtls_x509_crt_init(&roots);
    if( mbedtls_x509_crt_parse(&roots, (const unsigned char *) MQTT_ROOT_CA_PEM, sizeof(MQTT_ROOT_CA_PEM)) != 0 ) {
      mbedtls_x509_crt_free(&roots);
      return ESP_FAIL;
    }
    parsed = true;
  }
  mbedtls_ssl_conf_ca_chain((mbedtls_ssl_config *) conf, &roots, NULL);
  return ESP_OK;
}

// Lenient TLS: the certificate chain is checked, but a failure does not end the handshake
static esp_err_t mqtt_lenient_ca_attach(void *conf)
{
  esp_err_t err = mqtt_ca_attach(conf);
  if( err == ESP_OK ) {
    mbedtls_ssl_conf_authmode((mbedtls_ssl_config *) conf, MBEDTLS_SSL_VERIFY_OPTIONAL);
  }
  return err;
}

/******************************************************************/
void mqtt_init(uint8_t server)
/*
short:      (Re)start the MQTT client with server 0 (primary) or 1 (secondary) of app_config
inputs:     server
outputs:
notes:      An existing client is stopped and destroyed first. The client copies the
            strings of the configuration.
Version :   V2.1: ESP-IDF MQTT client, reconnects every MQTT_RETRY_TIMEOUT ms (#26)
            V2.5: server index and timeouts from the failover state machine (#12)
            V2.6: transport from the TLS policy; no client while TLS waits for the time (#76)
*******************************************************************/
{
  if( mqttClient != NULL ) {
    esp_mqtt_client_stop(mqttClient);
    esp_mqtt_client_destroy(mqttClient);
    mqttClient = NULL;
  }
  mqttConnected = false;
  mqttEventFlags = 0;
  mqttAckedId = -1;
  publishBuffer.abortSend(); // A new client: the message in flight is sent again (#14)

  MqttTlsPolicy &policy = mqttTlsPolicy[server];
  policy.connected = false;
  if( policy.isWaitingForTime(timeSynced()) ) {
    mqttWaitingForTime = true;
    heavyGate.done(millis()); // No client, so no handshake to wait for (#127)
    return;
  }
  mqttWaitingForTime = false;

  esp_mqtt_client_config_t cfg = {};
  bool second = ( server == 1 );
  bool tls = ( policy.mode == MQTTT_STRICT || policy.mode == MQTTT_LENIENT );
  cfg.broker.address.hostname = second ? app_config.mqtt2_remote_host : app_config.mqtt_remote_host;
  if( policy.mode == MQTTT_PLAIN_FALLBACK ) {
    cfg.broker.address.port = atoi(mqtt_server_plain_port(server));
  } else {
    cfg.broker.address.port = atoi(mqtt_server_port(server));
  }
  if( tls ) {
    cfg.broker.address.transport = MQTT_TRANSPORT_OVER_SSL;
    cfg.broker.verification.crt_bundle_attach = ( policy.mode == MQTTT_STRICT ) ? mqtt_ca_attach : mqtt_lenient_ca_attach;
  } else {
    cfg.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
  }
  cfg.credentials.username = second ? app_config.mqtt2_username : app_config.mqtt_username;
  cfg.credentials.client_id = app_config.mqtt_id;
  cfg.credentials.authentication.password = second ? app_config.mqtt2_password : app_config.mqtt_password;
  cfg.session.disable_clean_session = 0;
  if( mqtt_secondary_configured() ) {
    cfg.network.timeout_ms = mqttFailover.networkTimeoutMs(); // Short connect timeout only with a secondary; one server stays as before
  }
  cfg.network.reconnect_timeout_ms = mqttFailover.reconnectTimeoutMs();
  cfg.buffer.size = MQTT_CLIENT_IN_BUFFER_SIZE;
  cfg.buffer.out_size = MQTT_CLIENT_OUT_BUFFER_SIZE;

  mqttClient = esp_mqtt_client_init(&cfg);
  if( mqttClient == NULL ) {
    smLog(SM_LOG_ERROR, "MQTT client could not be initialised");
    return;
  }
  esp_mqtt_client_register_event(mqttClient, MQTT_EVENT_ANY, mqtt_event_handler, NULL);
  if( esp_mqtt_client_start(mqttClient) != ESP_OK ) {
    smLog(SM_LOG_ERROR, "MQTT client could not be started");
  }
}

/******************************************************************/
void create_unique_mqtt_topic_string(char *topic_string)
/* 
short:      Construct unique mqtt_signature    
inputs:        
outputs: 
notes:      V2.0: same as the signature (shown in the configuration portal)
Version :   DMK, Initial code
*******************************************************************/
{
   create_unigue_mqtt_id(topic_string);
}

/******************************************************************/
void create_unigue_mqtt_id(char *signature)
/* 
short:      Construct unique mqtt_signature    
inputs:        
outputs: 
notes:      SIGNATURE_PREFIX selects the device profile in the backend and app; the dynamic
            part is the station MAC address, e.g. 2026-MNEXT-EMON-V02-A1B2C3-D4E5F6.
Version :   DMK, Initial code
            V2.0: new prefix, full MAC address
*******************************************************************/
{
   uint8_t mac[6];
   esp_read_mac(mac, ESP_MAC_WIFI_STA); // also valid before WiFi is started
   sprintf(signature, "%s-%02X%02X%02X-%02X%02X%02X", SIGNATURE_PREFIX,
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}


/******************************************************************/
/*
 * Application signature and config
 */
/******************************************************************/

/******************************************************************/
static void readMqttTlsConfig(APP_CONFIG_STRUCT *app_config, JsonDocument &doc)
/*
short:         TLS settings of both servers; a config without MQTT_TLS comes from older firmware and is migrated
inputs:
outputs:
notes:         The migrated config is written first and logged after a successful write. On a write error
               the old config stays in flash, RAM keeps the old behaviour (no TLS, old ports) and the
               migration is tried again at the next start (#76).
Version :      V2.6
*******************************************************************/
{
  bool keyPresent = !doc["MQTT_TLS"].isNull();
  app_config->mqtt_tls = doc["MQTT_TLS"] | false;
  app_config->mqtt2_tls = doc["MQTT2_TLS"] | false;
  app_config->mqtt_tls_fallback = doc["MQTT_TLS_FALLBACK"] | MQTT_TLS_FALLBACK_DEFAULT;
  app_config->mqtt_qos = ( doc["MQTT_QOS"] | 1 ) != 0 ? 1 : 0;
  app_config->mqtt2_tls_fallback = doc["MQTT2_TLS_FALLBACK"] | MQTT_TLS_FALLBACK_DEFAULT;
  strlcpy(app_config->mqtt_plain_port, doc["MQTT_PLAIN_PORT"] | MQTT_PLAIN_PORT_DEFAULT, MQTT_REMOTE_PORT_LENGTH);
  strlcpy(app_config->mqtt2_plain_port, doc["MQTT2_PLAIN_PORT"] | MQTT_PLAIN_PORT_DEFAULT, MQTT_REMOTE_PORT_LENGTH);
  if( keyPresent ) {
    return;
  }

  APP_CONFIG_STRUCT old = *app_config;
  MqttTlsServerConfig m1 = mqttTlsMigrate(true, app_config->mqtt_remote_host, app_config->mqtt_remote_port, false);
  MqttTlsServerConfig m2 = mqttTlsMigrate(false, app_config->mqtt2_remote_host, app_config->mqtt2_remote_port, false);
  app_config->mqtt_tls = m1.tls;
  app_config->mqtt2_tls = m2.tls;
  snprintf(app_config->mqtt_plain_port, MQTT_REMOTE_PORT_LENGTH, "%d", m1.plainPort);
  snprintf(app_config->mqtt2_plain_port, MQTT_REMOTE_PORT_LENGTH, "%d", m2.plainPort);
  if( m1.tls ) {
    snprintf(app_config->mqtt_remote_port, MQTT_REMOTE_PORT_LENGTH, "%d", m1.port);
  }
  if( m2.tls ) {
    snprintf(app_config->mqtt2_remote_port, MQTT_REMOTE_PORT_LENGTH, "%d", m2.port);
  }
  if( writeAppConfig(app_config) ) {
    smLog(SM_LOG_INFO, "Configuration migrated for MQTT over TLS: primary %s%s%s",
          m1.tls ? "TLS on, port " : "TLS off, port ", app_config->mqtt_remote_port,
          mqtt_secondary_configured() ? ", secondary TLS off" : "");
  } else {
    *app_config = old;
    app_config->mqtt_tls = false;
    app_config->mqtt2_tls = false;
    smLog(SM_LOG_ERROR, "Could not save the migrated configuration, trying again at the next start");
  }
}

/******************************************************************/
bool readAppConfig(APP_CONFIG_STRUCT *app_config)
/*
short:         loop(), runs forever executing FSM
inputs:
outputs:
notes:
Version :      DMK, Initial code
               V2.0: format LittleFS on first use (ESP32)
*******************************************************************/
{
  bool retval = false;

  if( mountLittleFs() ) {
    if( LittleFS.exists("/config.json") ) {
       File configFile = LittleFS.open("/config.json","r");
       if( configFile ) {

          size_t size = configFile.size();
          if (size > 2048) {
            smLog(SM_LOG_WARNING, "Config file size is too large (%u bytes)", (unsigned) size);
          }

          std::unique_ptr<char[]> buf(new char[size + 1]);
          configFile.readBytes(buf.get(), size);
          buf[size] = '\0';
          configFile.close();

          JsonDocument doc;
          DeserializationError error = deserializeJson(doc, buf.get());

          if( error == DeserializationError::Ok ) {
             strlcpy(app_config->mqtt_username, doc["MQTT_USERNAME"] | MQTT_USERNAME, MQTT_USERNAME_LENGTH);
             strlcpy(app_config->mqtt_password, doc["MQTT_PASSWORD"] | MQTT_PASSWORD, MQTT_PASSWORD_LENGTH);
             strlcpy(app_config->mqtt_remote_host, doc["MQTT_HOST"] | MQTT_REMOTE_HOST, MQTT_REMOTE_HOST_LENGTH);
             strlcpy(app_config->mqtt_remote_port, doc["MQTT_PORT"] | MQTT_REMOTE_PORT, MQTT_REMOTE_PORT_LENGTH);
             strlcpy(app_config->mqtt2_username, doc["MQTT2_USERNAME"] | "", MQTT_USERNAME_LENGTH); // Missing = no secondary
             strlcpy(app_config->mqtt2_password, doc["MQTT2_PASSWORD"] | "", MQTT_PASSWORD_LENGTH);
             strlcpy(app_config->mqtt2_remote_host, doc["MQTT2_HOST"] | "", MQTT_REMOTE_HOST_LENGTH);
             strlcpy(app_config->mqtt2_remote_port, doc["MQTT2_PORT"] | "", MQTT_REMOTE_PORT_LENGTH);
             strlcpy(app_config->p1_baudrate, doc["P1_BAUDRATE"] | "115200", P1_BAUDRATE_LENGTH);
             long port = doc["TCP_PORT"] | (long) TCP_PORT_DEFAULT; // Missing in configs of older firmware
             app_config->tcp_port = webValidTcpPort(port) ? (uint16_t) port : TCP_PORT_DEFAULT;
             int logLevel = LOG_LEVEL_DEFAULT;
             if( !remoteLogLevelFromName(doc["LOG_LEVEL"] | "warning", &logLevel) ) logLevel = LOG_LEVEL_DEFAULT;
             app_config->log_level = (uint8_t) logLevel;
             readMqttTlsConfig(app_config, doc);
             retval = true;
          } else {
             smLog(SM_LOG_ERROR, "Config file is invalid (%s), defaults used", error.c_str());
          }
       }
    }
  } else {
    smLog(SM_LOG_ERROR, "Could not mount LittleFS");
  }
  return retval;
}

/******************************************************************/
bool writeAppConfig(APP_CONFIG_STRUCT *app_config)
/*
short:         Write config to FFS
inputs:
outputs:
notes:
Version :      DMK, Initial code
*******************************************************************/
{
  bool retval = false;

  if( !mountLittleFs() ) {
    return false;
  }

  JsonDocument doc;
  doc["MQTT_USERNAME"] = app_config->mqtt_username;
  doc["MQTT_PASSWORD"] = app_config->mqtt_password;
  doc["MQTT_HOST"] = app_config->mqtt_remote_host;
  doc["MQTT_PORT"] = app_config->mqtt_remote_port;
  doc["MQTT2_USERNAME"] = app_config->mqtt2_username;
  doc["MQTT2_PASSWORD"] = app_config->mqtt2_password;
  doc["MQTT2_HOST"] = app_config->mqtt2_remote_host;
  doc["MQTT2_PORT"] = app_config->mqtt2_remote_port;
  doc["MQTT_TLS"] = app_config->mqtt_tls;
  doc["MQTT_TLS_FALLBACK"] = app_config->mqtt_tls_fallback;
  doc["MQTT_PLAIN_PORT"] = app_config->mqtt_plain_port;
  doc["MQTT_QOS"] = app_config->mqtt_qos;
  doc["MQTT2_TLS"] = app_config->mqtt2_tls;
  doc["MQTT2_TLS_FALLBACK"] = app_config->mqtt2_tls_fallback;
  doc["MQTT2_PLAIN_PORT"] = app_config->mqtt2_plain_port;
  doc["P1_BAUDRATE"]= app_config->p1_baudrate;
  doc["TCP_PORT"] = app_config->tcp_port;
  doc["LOG_LEVEL"] = remoteLogLevelName(app_config->log_level);

  // Written to a temporary file first: a failed write must not destroy the old config (migration, #76)
  File configFile = LittleFS.open("/config.tmp","w");
  if( configFile ) {
     size_t written = serializeJson(doc, configFile);
     configFile.close();
     if( written == measureJson(doc) ) {
        retval = LittleFS.rename("/config.tmp", "/config.json");
     }
     if( !retval ) {
        LittleFS.remove("/config.tmp");
     }
  }
  return retval;
}

/******************************************************************/
boolean deleteAppConfig()
/*
short:         Erase config to FFS
inputs:
outputs:
notes:
Version :      DMK, Initial code
*******************************************************************/
{
  boolean retval = false;
  if( mountLittleFs() ) {
    if( LittleFS.exists("/config.json") ) {
      if( LittleFS.remove("/config.json") ) {
        retval = true;
      }
    }
  }
  return retval;
}

/******************************************************************/
/*
 * P1 (Smart meter) section
 */
/******************************************************************/

/*******************************************************************/
// Configured baud rate; 115200 while it is not set
long p1EffectiveBaud()
{
  return app_config.p1_baudrate[0] == '\0' ? 115200 : atol(app_config.p1_baudrate);
}

/*******************************************************************/
void p1_uart_begin_baud(long baud)
/*
short:      (Re)start UART1 for the P1 port with this baud rate (9600 = 7E1, otherwise 8N1)
inputs:     baud
outputs:
notes:      Used by p1_uart_begin() and by the meter search
Version :   V2.12
*******************************************************************/
{
  Serial1.setRxBufferSize(P1_MAX_DATAGRAM_SIZE);
  if( baud == 9600 ) {
    Serial1.begin(9600, SERIAL_7E1, P1_RX_PIN, -1, true);
  } else {
    Serial1.begin(115200, SERIAL_8N1, P1_RX_PIN, -1, true);
  }
}

/*******************************************************************/
void p1_uart_begin()
/*
short:      (Re)start UART1 for the P1 port with the baud rate of app_config
inputs:
outputs:
notes:      DSMR V2 uses 9600 baud 7E1, otherwise 115200 baud 8N1. The data line is
            inverted (DSMR); the UART inverts it back.
Version :   V2.4: moved out of setup() so the baud rate can change without a reboot
*******************************************************************/
{
  p1_uart_begin_baud(p1EffectiveBaud());
}

/*******************************************************************/
void p1_store(char ch)
/*
short:
inputs:
outputs:
notes:
Version :      DMK, Initial code
*******************************************************************/
{
   if( (p1 - p1_buf) < P1_MAX_DATAGRAM_SIZE - 1 ) {
      *p1 = ch;
      p1++;
   } else if( !p1Overflow ) {
      // Once per telegram, otherwise every following character adds an entry
      smLog(SM_LOG_WARNING, "P1 telegram longer than %d bytes, truncated", P1_MAX_DATAGRAM_SIZE - 1);
      p1Overflow = true;
   }
}

/*******************************************************************/
void p1_reset()
/*
short:
inputs:
outputs:
notes:
Version :      DMK, Initial code
*******************************************************************/
{
   p1 = p1_buf;
   *p1='\0';
   p1Overflow = false;
}

/*******************************************************************/
bool capture_p1()
/*
short:§        Try to capture single P1 telegram
inputs:
outputs:
notes:
Version :      DMK, Initial code
               V2.0: P1 on Serial1 (UART1)
*******************************************************************/
{
   bool retval = false;

   while( !retval && Serial1.available() ) {
      char ch = Serial1.read();
      switch(p1_msg_state) {
         //
         case P1_MSG_S0:
            if( ch == '/' ) {
               p1_msg_state = P1_MSG_S1;
               p1_reset();
               p1_store(ch);
            }
         break;

         //
         case P1_MSG_S1:
            p1_store(ch);
            if( ch == '!' ) {
               p1_msg_state = P1_MSG_S2;
            }
         break;

         //
         case P1_MSG_S2:
            p1_store(ch);
            if( ch == '\n' ) {
               *p1 = '\0';  // Add 0 terminator
               p1_msg_state = P1_MSG_S0;
               retval = true;
            }
         break;

         //
         default:
            smLog(SM_LOG_ERROR, "P1 parser in unknown state %d", (int) p1_msg_state);
            p1_msg_state = P1_MSG_S0;
            retval = false;
         break;
      }
   }
   return retval;
}


/******************************************************************/
/*
 * RGB LED section
 */
/******************************************************************/

/******************************************************************/
void smartLedSetup()
/*
short:      Status led on the onboard WS2812
inputs:
outputs:
notes:
Version :   V2.0: ESP32-C3 port
*******************************************************************/
{
  rgbLedWrite(ONBOARD_RGB_PIN, 0, 0, 0);
}

/******************************************************************/
void smartLedWrite(RGB_COLOR_ENUM color, RGB_STATE_ENUM state)
/*
short:      Switch one colour; the others go off (at most one colour on, see power budget)
inputs:
outputs:
notes:
Version :   V2.0: ESP32-C3 port
*******************************************************************/
{
  uint8_t on = (state == ON) ? ONBOARD_LED_LEVEL : 0;
  rgbLedWrite(ONBOARD_RGB_PIN, color == RED ? on : 0, color == GREEN ? on : 0, color == BLUE ? on : 0);
}

/******************************************************************/
void smartLedColor(RGB_COLOR_ENUM color, RGB_STATE_ENUM state)
/*
short:
inputs:
outputs:
notes:
Version :      DMK, Initial code
               V2.0: one colour at a time
*******************************************************************/
{
  smartLedWrite(color, state);
}

/******************************************************************/
void loadDnsSettings()
/*
short:      DNS servers from NVS; a missing key is the default, an empty value means "use DHCP"
*******************************************************************/
{
  Preferences prefs;
  if( !prefs.begin("net", true) ) return;
  strlcpy(dnsPrimary, prefs.getString("dns1", DNS_DEFAULT_PRIMARY).c_str(), sizeof(dnsPrimary));
  strlcpy(dnsSecondary, prefs.getString("dns2", DNS_DEFAULT_SECONDARY).c_str(), sizeof(dnsSecondary));
  prefs.end();
  if( dnsPrimary[0] != '\0' && !webValidDnsAddress(dnsPrimary) ) strlcpy(dnsPrimary, DNS_DEFAULT_PRIMARY, sizeof(dnsPrimary));
  if( dnsSecondary[0] != '\0' && !webValidDnsAddress(dnsSecondary) ) dnsSecondary[0] = '\0';
}

/******************************************************************/
// DHCP or fixed address (#160). NVS namespace "net": the settings in use, and with prefix "old_" the ones to go
// back to while a change is on trial ("trial" = 1). A restart during the trial goes back.
static bool netStore(const NetConfig &c, const char *prefix, bool startTrial)
{
  Preferences prefs;
  if( !prefs.begin("net", false) ) return false;
  auto key = [prefix](const char *name) { return String(prefix) + name; };
  bool ok = prefs.putUChar(key("fixed").c_str(), c.fixed ? 1 : 0) == 1;
  prefs.putString(key("ip").c_str(), c.ip);
  prefs.putString(key("mask").c_str(), c.mask);
  prefs.putString(key("gw").c_str(), c.gateway);
  prefs.putString(key("dns1").c_str(), c.dns1);
  prefs.putString(key("dns2").c_str(), c.dns2);
  if( startTrial ) ok = ok && prefs.putUChar("trial", 1) == 1; // Last: only counts with the old settings stored
  prefs.end();
  return ok;
}

static void netRead(NetConfig &c, const char *prefix)
{
  Preferences prefs;
  if( !prefs.begin("net", true) ) return;
  auto read = [&](const char *name, char *to, const char *fallback) {
    strlcpy(to, prefs.getString((String(prefix) + name).c_str(), fallback).c_str(), sizeof(c.ip));
  };
  c.fixed = prefs.getUChar((String(prefix) + "fixed").c_str(), 0) == 1;
  read("ip", c.ip, "");
  read("mask", c.mask, "");
  read("gw", c.gateway, "");
  read("dns1", c.dns1, DNS_DEFAULT_PRIMARY);
  read("dns2", c.dns2, DNS_DEFAULT_SECONDARY);
  prefs.end();
}

// Sets the address mode and DNS servers of the station; WiFi must be in station mode
static void netApply(const NetConfig &c)
{
  IPAddress ip, mask, gateway, dns1, dns2;
  if( c.fixed && ip.fromString(c.ip) && mask.fromString(c.mask) && gateway.fromString(c.gateway) &&
      dns1.fromString(c.dns1) ) {
    if( !dns2.fromString(c.dns2) ) dns2 = IPAddress((uint32_t) 0);
    WiFi.config(ip, gateway, mask, dns1, dns2);
  } else {
    WiFi.config(IPAddress((uint32_t) 0), IPAddress((uint32_t) 0), IPAddress((uint32_t) 0));
  }
  strlcpy(dnsPrimary, c.dns1, sizeof(dnsPrimary));
  strlcpy(dnsSecondary, c.dns2, sizeof(dnsSecondary));
}

static void netGoBack(const char *why)
{
  netRead(netConfig, "old_");
  netStore(netConfig, "", false);
  Preferences prefs;
  if( prefs.begin("net", false) ) {
    prefs.remove("trial");
    prefs.end();
  }
  netTrial = false;
  netPendingApply = false;
  smLog(SM_LOG_WARNING, "Network change %s: previous settings restored", why);
}

static void netBoot(void)
{
  Preferences prefs;
  bool unconfirmed = false;
  if( prefs.begin("net", true) ) {
    netName(prefs.getString("name", NET_NAME_DEFAULT).c_str(), deviceName); // Unusable: stays the default
    unconfirmed = prefs.getUChar("trial", 0) == 1;
    prefs.end();
  }
  if( unconfirmed ) netGoBack("not confirmed before a restart");
  netRead(netConfig, "");
  if( netConfig.fixed && netCheck(netConfig) != NULL ) netConfig.fixed = false;
}

static void netLoop(void)
{
  static uint32_t answeredMs = 0;
  if( netPendingApply ) {
    if( answeredMs == 0 ) answeredMs = millis() | 1;
    if( millis() - answeredMs < 1000 ) return; // Let the answer reach the browser
    answeredMs = 0;
    netPendingApply = false;
    netApply(netConfig);
    txPolicy.expectReconnect(millis()); // Own change: no reason for more TX power
    WiFi.reconnect();
  } else if( netTrial && netTrialLeft(netTrialMs, millis()) == 0 ) {
    netGoBack("not confirmed in time");
    netApply(netConfig);
    txPolicy.expectReconnect(millis()); // Own change: no reason for more TX power
    WiFi.reconnect();
  }
}

// A new WiFi network: DHCP, without the DNS servers that belonged to the fixed address
static void netUseDhcp(void)
{
  if( !netConfig.fixed ) return;
  netConfig.fixed = false;
  netConfig.dns1[0] = netConfig.dns2[0] = '\0';
  netStore(netConfig, "", false);
  netApply(netConfig);
  smLog(SM_LOG_INFO, "New WiFi network: using DHCP");
}

// Called by the WiFi change (WifiChange.cpp): the new network is tried with DHCP and kept that way when it works
void netWifiChangeTrying(void)
{
  if( !netConfig.fixed ) return;
  netApply(NetConfig());
}

void netWifiChangeDone(bool ok)
{
  if( ok ) netUseDhcp();
  else if( netConfig.fixed ) netApply(netConfig);
}

/******************************************************************/
void applyFixedDns(bool logIt)
/*
short:      Use the configured DNS servers; nothing is overridden when the primary is empty (DHCP)
notes:      DHCP (also a lease renewal) puts the router's DNS back; loop() checks that now and then.
            Nothing to do when no server is configured (DHCP DNS is used).
*******************************************************************/
{
  IPAddress primary, secondary;
  if( dnsPrimary[0] == '\0' || !primary.fromString(dnsPrimary) ) return;
  if( dnsSecondary[0] == '\0' || !secondary.fromString(dnsSecondary) ) secondary = IPAddress((uint32_t) 0);
  IPAddress offered = WiFi.dnsIP(0);
  if( offered == primary && WiFi.dnsIP(1) == secondary ) return;
  WiFi.setDNS(primary, secondary);
  if( logIt ) {
    smLog(SM_LOG_INFO, "DNS servers set to %s and %s (DHCP offered %s)", primary.toString().c_str(),
          secondary.toString().c_str(), offered.toString().c_str());
  }
}

/******************************************************************/
void initBlinkBegin()
/*
short:      Green led 1 s on, 1 s off while the kit initialises: waiting for DNS, NTP and the first MQTT
            connection. Ends at the first MQTT connection, or after INIT_BLINK_MAX_MS.
notes:      Non-blocking: initBlinkUpdate() is called from loop() and from the waits in setup().
*******************************************************************/
{
  initBlinkStartMs = millis();
  initBlinkActive = true;
  initBlinkUpdate();
}

/******************************************************************/
void initBlinkUpdate()
{
  if( !initBlinkActive ) return;
  if( mqttConnected || millis() - initBlinkStartMs >= INIT_BLINK_MAX_MS ) {
    initBlinkActive = false;
    smartLedColor(GREEN, OFF);
    return;
  }
  bool on = ( ( millis() - initBlinkStartMs ) / 1000UL ) % 2 == 0;
  // Write on change and refresh now and then, in case another part switched the led meanwhile
  if( on != initBlinkOn || millis() - initBlinkWrittenMs >= 250 ) {
    initBlinkOn = on;
    initBlinkWrittenMs = millis();
    smartLedColor(GREEN, on ? ON : OFF);
  }
}

/******************************************************************/
void smartLedFlash(RGB_COLOR_ENUM color)
/*
short:      Flash current color
inputs:
outputs:
notes:
Version :   DMK, Initial code
*******************************************************************/
{
  smartLedWrite(color, ON);
  delay(50);
  smartLedWrite(color, OFF);
}

/******************************************************************/
void smartLedInit()
/*
short:      Init
inputs:
outputs:
notes:
Version :   DMK, Initial code
*******************************************************************/
{
  smartLedWrite(RED, OFF);
}

/******************************************************************
*
* FSM section
*
******************************************************************/

/******************************************************************/
void initFSM(ENUM_STATE new_state, ENUM_EVENT new_event)
/*
short:
inputs:
outputs:
notes:
Version :      DMK, Initial code
*******************************************************************/
{
  // Set start state
  state = new_state;
  event = new_event;

  // and call event.pre
  if( fsm[state][event].pre != NULL) {
    fsm[state][event].pre() ;
  }
}

/******************************************************************/
void raiseEvent(ENUM_EVENT new_event)
/*
short:
inputs:
outputs:
notes:
Version :      DMK, Initial code
*******************************************************************/
{
  // call event.post
  if( fsm[state][event].post != NULL) {
    fsm[state][event].post() ;
  }

  // Set new state
  ENUM_STATE new_state = fsm[state][new_event].nextState;

  // call newstate ev.pre
  if( fsm[new_state][new_event].pre != NULL) {
    fsm[new_state][new_event].pre() ;
  }

  // Set new state
  state = new_state;

  // Store new event
  event = new_event;
}

/******************************************************************
*
* FSM callbacks section
*
******************************************************************/

/******************************************************************/
void start_pre(void){
  DEBUG_PRINTF("%s:\n\r", __FUNCTION__);

  // Enter idle mode. DIsplay GREEN for 2 seconds and go Idle
  smartLedInit();
  if( !initBlinkActive ) { // The blinking led already shows that the kit is starting
    smartLedColor(GREEN, ON);
    delay(3000);
  }

  raiseEvent(EV_IDLE);
}

/******************************************************************/
void start_heartbeat(void){
//  DEBUG_PRINTF(">%s:\n\r", __FUNCTION__);
}

/******************************************************************/
void start_post(void){
  DEBUG_PRINTF("%s:\n\r", __FUNCTION__);

  // Turn GREEN LED off
  smartLedColor(GREEN, OFF);
}

/******************************************************************/
void idle_pre(void){
  DEBUG_PRINTF("%s:\n\r", __FUNCTION__);
}

/******************************************************************/
void idle_heartbeat(void){
//  DEBUG_PRINTF(">%s:\n\r", __FUNCTION__);
}

/******************************************************************/
void idle_post(void){
  DEBUG_PRINTF("%s:\n\r", __FUNCTION__);
}


/******************************************************************/
void mqtt_pre(void){
  DEBUG_PRINTF("%s:\n\r", __FUNCTION__);
}

/******************************************************************/
// MQTT payload: {"datagram":{"signature":"...","timestamp":1767225600,"p1":"..."}}
static String mqttPayload(int64_t timestamp, const char *telegram)
{
  JsonDocument doc;
  JsonObject datagram = doc["datagram"].to<JsonObject>();
  datagram["signature"] = app_config.mqtt_id;
  if( timestamp != 0 ) {
    datagram["timestamp"] = timestamp;
  }
  datagram["p1"] = telegram;
  String payload = "";
  serializeJson(doc, payload);
  return payload;
}

// Enqueue does not block; returns the message id, negative on failure
static int mqttEnqueue(const String &payload, int qos)
{
  int id = esp_mqtt_client_enqueue(mqttClient, mqtt_topic, payload.c_str(), payload.length(), qos, 0, true);
  if( id < 0 ) {
    smLog(SM_LOG_ERROR, "MQTT enqueue failed (%u bytes, qos %d, connected %d)", (unsigned) payload.length(), qos, (int) mqttConnected);
  }
  mqttLastPublishMs = millis() | 1; // never 0 once published
  return id;
}

static void mqttTelegramDelivered(void)
{
  txPolicy.onPublished(millis());
  mqttLastStatus.record(mqttFailover.activeServer(), MQTTL_TELEGRAM_SENT, millis());
}

// Without a timestamp, or with delivery "once": QoS 0, never buffered or resent (#14)
static void mqttPublishOnce(int64_t timestamp, const char *telegram)
{
  String payload = mqttPayload(timestamp, telegram);
  bool published = false;
  if( !mqttConnected ) {
    smLog(SM_LOG_ERROR, "MQTT publish failed (%u bytes, not connected)", (unsigned) payload.length());
  } else {
    published = mqttEnqueue(payload, 0) >= 0;
  }
  mqttFailover.onPublishResult(published);
  if( published ) {
    if( timestamp == 0 ) mqttUntimedCount++;
    mqttTelegramDelivered();
  }
}

static void mqttBufferTelegram(int64_t timestamp, const char *telegram)
{
  if( !mqttBuffering && ( !mqttConnected || publishBuffer.count() > 0 ) ) {
    mqttBuffering = true;
    mqttBufferSent = 0;
    mqttBufferDroppedAtStart = publishBuffer.dropped();
    smLog(SM_LOG_WARNING, "MQTT not delivering, keeping telegrams until the server is back");
  }
  if( !publishBuffer.push(timestamp, telegram) ) {
    smLog(SM_LOG_ERROR, "MQTT telegram too large for the buffer");
  }
}

// Called from loop(): handles the PUBACK and sends the oldest buffered telegram (#14)
void mqtt_buffer_step(void)
{
  uint32_t now = millis();
  int acked = mqttAckedId;
  if( acked >= 0 ) {
    mqttAckedId = -1;
    if( publishBuffer.acknowledge(acked) ) {
      mqttLastAckMs = now | 1;
      mqttBufferSent++;
      mqttFailover.onPublishResult(true);
      mqttTelegramDelivered();
      if( mqttBuffering && publishBuffer.count() == 0 ) {
        mqttBuffering = false;
        smLog(SM_LOG_INFO, "MQTT buffer sent: %u telegrams, %u dropped", (unsigned) mqttBufferSent,
              (unsigned) (publishBuffer.dropped() - mqttBufferDroppedAtStart));
      }
    }
  }
  if( !mqttConnected || mqttClient == NULL ) {
    publishBuffer.abortSend();
    return;
  }
  if( publishBuffer.timedOut(now) ) {
    static uint32_t loggedAt = 0;
    mqttFailover.onPublishResult(false);
    if( loggedAt == 0 || now - loggedAt >= 60000UL ) {
      loggedAt = now | 1;
      smLog(SM_LOG_WARNING, "MQTT no acknowledgement within %u s, sending again", (unsigned) (PUBLISH_ACK_TIMEOUT_MS / 1000));
    }
  }
  if( !publishBuffer.readyToSend(now, mqttLastPublishMs, SEND_GAP_MS) ) return;
  int id = mqttEnqueue(mqttPayload(publishBuffer.frontTimestamp(), publishBuffer.frontTelegram()), 1);
  if( id >= 0 ) {
    publishBuffer.sent(id, now);
  } else {
    mqttFailover.onPublishResult(false);
  }
}

/******************************************************************/
void mqtt_heartbeat(void) {
  DEBUG_PRINTF("%s:\n\r", __FUNCTION__);

  // Throttle mqtt topic speed: check if previous send MQTT
  // is at least MQTT_TOPIC_UPDATE_RATE_MS seconds ago
  //
  uint32_t mqtt_throttle_cur = millis();
  uint32_t mqtt_throttle_elapsed = mqtt_throttle_cur - mqtt_throttle_prev;
  if( mqtt_throttle_elapsed >= MQTT_TOPIC_UPDATE_RATE_MS ) {

    //
    mqtt_throttle_prev = mqtt_throttle_cur;

    // V2.0: the unused s0/s1 stubs of V1.x are gone; add attributes when they are needed.
    // V2.1: timestamp (Unix time of the telegram) only when the time was synchronised.
    // The published telegram holds the 20 s means of the instantaneous values (#100) and has no meter
    // identifiers (#99); p1_buf stays complete for the local users. Without a sample in the window
    // the last telegram is published unchanged. The unmasked telegram is never published.
    static char p1_out[P1_MAX_DATAGRAM_SIZE]; // Averaged, then masked in place
    const char *p1_source = p1_buf;
    if( p1Average.hasWindow() && p1Average.build(p1_out, sizeof(p1_out)) > 0 ) {
      p1_source = p1_out;
    }
    p1Average.reset(); // every publish attempt starts a new window, success or not
    if( p1MaskIds(p1_source, p1_out, sizeof(p1_out)) == 0 ) {
      smLog(SM_LOG_ERROR, "MQTT publish skipped, telegram could not be masked");
      raiseEvent(EV_IDLE);
      return;
    }
    // Timed messages with QoS 1 go through the buffer and leave it at their PUBACK (#14)
    if( p1_time != 0 && app_config.mqtt_qos != 0 ) {
      mqttBufferTelegram((int64_t) p1_time, p1_out);
    } else {
      mqttPublishOnce((int64_t) p1_time, p1_out);
    }

    // Flash LED
    smartLedFlash(GREEN);
  }

  // Always back to idle
  raiseEvent(EV_IDLE);
}

/******************************************************************/
void mqtt_post(void){
  DEBUG_PRINTF("%s:\n\r", __FUNCTION__);
}

/******************************************************************
*
* HTTP Web Server section
*
******************************************************************/

/******************************************************************/
void handleRoot() {
  // V2.4: self-contained page from flash, no external resources
  server.sendHeader("Cache-Control", "no-cache");
  server.sendHeader("Content-Encoding", "gzip");
  server.send_P(200, "text/html", (PGM_P) WEB_UI_GZ, sizeof(WEB_UI_GZ));
}

/******************************************************************/
void appendSeries(String &json, const char *name, float *data) {
  json += "\"";
  json += name;
  json += "\":[";
  for ( uint16_t i=0; i < webDataPointer; i++ ) {
    if ( i > 0 ) json += ',';
    json += data[i];
  }
  json += "],";
}

/******************************************************************/
void handleDataApi() {
  // V2.0: also valid JSON when no data point has been stored yet
  String dataJson;
  dataJson.reserve(3072 + 6 * WEB_PW_SIZE);   // One allocation for the whole answer, less heap fragmentation
  dataJson = "{";
  appendSeries(dataJson, "power_consumption", dataActualPowerConsumption);
  appendSeries(dataJson, "power_production", dataActualPowerProduction);
  appendSeries(dataJson, "energy_consumption1", dataEnergyConsumption1);
  appendSeries(dataJson, "energy_consumption2", dataEnergyConsumption2);
  appendSeries(dataJson, "energy_production1", dataEnergyProduction1);
  appendSeries(dataJson, "energy_production2", dataEnergyProduction2);
  // Time of each sample (unix, 0 = not known) for the time axis of the power chart
  dataJson += "\"sample_unix\":[";
  for ( uint16_t i=0; i < webDataPointer; i++ ) {
    if ( i > 0 ) dataJson += ',';
    dataJson += dataSampleTime[i];
  }
  dataJson += "],";
  // Delivery and return delivery per hour in kWh (null = unknown); the last value is the running hour
  if ( hourHistory.started ) {
    dataJson += "\"hours\":{\"start\":";
    dataJson += (hourHistory.first * 3600UL);
    dataJson += ",\"delivery\":[";
    for ( int pass = 0; pass < 2; pass++ ) {
      const int32_t *bars = pass == 0 ? hourHistory.cons : hourHistory.prod;
      for ( uint32_t i=0; i <= hourHistory.count; i++ ) {
        int32_t wh = i < hourHistory.count ? bars[i]
                   : ( totalsValid ? webHhRunning(&hourHistory, pass == 0 ? totalsLastConsWh : totalsLastProdWh, pass == 1) : WEB_HH_GAP );
        if ( i > 0 ) dataJson += ',';
        if ( wh == WEB_HH_GAP ) dataJson += "null"; else dataJson += String(wh / 1000.0f, 3);
      }
      if ( pass == 0 ) dataJson += "],\"return_delivery\":[";
    }
    dataJson += "]},";
  }
  // Average net power per step in kW (null = unknown); the last value is the running step. += avoids a copy per value
  if ( powerHistory.started ) {
    dataJson += "\"power\":{\"start\":";
    dataJson += powerHistory.first * (uint32_t) WEB_PW_STEP_S;
    dataJson += ",\"step\":";
    dataJson += WEB_PW_STEP_S;
    dataJson += ",\"net\":[";
    for ( uint32_t i=0; i <= powerHistory.count; i++ ) {
      int16_t v = i < powerHistory.count ? powerHistory.net[i] : webPwRunning(&powerHistory);
      if ( i > 0 ) dataJson += ',';
      if ( v == WEB_PW_GAP ) dataJson += "null"; else dataJson += String(v / 100.0f, 2);
    }
    dataJson += "]},";
  }
  dataJson += "\"DSMRVersion\":\"";
  dataJson += DSMRVersion;
  dataJson += "\",\"DSMRTimestamp\":\"";
  dataJson += DSMRTimestamp;
  dataJson += "\",\"firmware_version\":\"";
  dataJson += FW_VERSION;
  dataJson += "\",\"ota\":";
  dataJson += otaStatusJson();
  dataJson += ",\"time_synced\":";
  dataJson += ( timeSynced() ? "true" : "false" );
  char iso[32];
  if( timeSyncLocalIso(iso, sizeof(iso)) ) {
    dataJson += ",\"timestamp\":\"";
    dataJson += iso;
    dataJson += "\",\"unix\":";
    dataJson += timeSyncUnix();
  }
  dataJson += ",\"time\":";
  dataJson += timeSyncJson();
  dataJson += "}";

  server.send(200, "text/json", dataJson);
}

/******************************************************************/
void handleUpdateCheck() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  const char *message = "";
  bool queued = otaRequestManualCheck(&message);
  server.send(queued ? 202 : 409, "text/json", String("{\"ok\":") + ( queued ? "true" : "false" ) +
              ",\"message\":\"" + message + "\"}");
}

void handleUpdateInstall() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  const char *message = "";
  bool started = otaRequestInstall(&message);
  server.send(started ? 202 : 409, "text/json", String("{\"ok\":") + ( started ? "true" : "false" ) +
              ",\"message\":\"" + message + "\"}");
}

// Status page button: drop the connection and connect to the primary server again, TLS first (#141)
void handleApiMqttReconnect() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  static uint32_t requestedAt = 0; // 0 = not yet
  uint32_t now = millis();
  if( requestedAt != 0 && now - requestedAt < MQTT_RECONNECT_REQUEST_MS ) {
    webSendErrorRetry(429, "wait a moment before trying again", MQTT_RECONNECT_REQUEST_MS / 1000);
    return;
  }
  if( WiFi.status() != WL_CONNECTED ) {
    webSendError(409, "no WiFi connection");
    return;
  }
  if( otaIsInstalling() ) {
    webSendError(409, "an update is being installed");
    return;
  }
  requestedAt = now | 1;
  smLog(SM_LOG_INFO, "MQTT reconnect requested");
  mqttErrorSeen = false;
  mqttFailover.init(mqtt_secondary_configured(), now);
  mqtt_policy_begin();
  if( otaIsIdle() ) {
    mqttClientWanted = false;
    heavyGate.start(now); // The handshake (#127)
    mqtt_init(mqttFailover.activeServer());
  } else {
    mqttClientWanted = true; // An update check is running: connect right after it
  }
  server.send(202, "text/json", "{\"ok\":true}");
}

void handleApiTimeSync() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  bool queued = timeSyncRequestNow();
  server.send(queued ? 202 : 409, "application/json", String("{\"ok\":") + ( queued ? "true" : "false" ) +
              ",\"message\":\"" + ( queued ? "time sync requested" : "not possible now (no WiFi or update running)" ) + "\"}");
}

/******************************************************************
*
* JSON API under /api/ (V2.4, issue #9)
*
* The password is optional (WebAuth.cpp). Every POST needs the X-CSRF header and an Origin
* that matches Host. Handlers answer {"ok":true,...} or {"ok":false,"error":"..."}.
* Passwords are never logged or returned.
*
******************************************************************/

#define WEB_BODY_MAX 1024

void webSendJson(int code, const String &body) {
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", body);
}

void webSendErrorRetry(int code, const char *error, uint32_t retryAfter) {
  char buf[160];
  webJsonError(buf, sizeof(buf), error, retryAfter);
  if( retryAfter > 0 ) {
    server.sendHeader("Retry-After", String(retryAfter));
  }
  webSendJson(code, buf);
}

void webSendError(int code, const char *error) {
  webSendErrorRetry(code, error, 0);
}

void webSendOk() {
  char buf[16];
  webJsonOk(buf, sizeof(buf));
  webSendJson(200, buf);
}

// Session id from the Cookie header, empty when absent
String webSid() {
  String cookie = server.header("Cookie");
  int at = cookie.indexOf(WEB_COOKIE_NAME "=");
  while( at > 0 && cookie.charAt(at - 1) != ' ' && cookie.charAt(at - 1) != ';' ) {
    at = cookie.indexOf(WEB_COOKIE_NAME "=", at + 1);
  }
  if( at < 0 ) {
    return "";
  }
  at += strlen(WEB_COOKIE_NAME "=");
  int end = cookie.indexOf(';', at);
  return ( end < 0 ) ? cookie.substring(at) : cookie.substring(at, end);
}

// Origin and CSRF token of a POST; sends the error itself
bool webCheckPost() {
  if( !webOriginOk(server.header("Origin").c_str(), server.hostHeader().c_str()) ) {
    webSendError(403, "origin not allowed");
    return false;
  }
  if( !webAuthCsrfOk(webSid().c_str(), server.header("X-CSRF").c_str()) ) {
    webSendError(403, "csrf token missing or invalid");
    return false;
  }
  return true;
}

// Login required when a password is set; sends the error itself
bool webRequireAuth() {
  if( !webAuthAuthorized(webSid().c_str()) ) {
    webSendError(401, "login required");
    return false;
  }
  return true;
}

bool webReadBody(JsonDocument &doc) {
  const String &body = server.arg("plain");
  if( body.length() > WEB_BODY_MAX ) {
    webSendError(413, "request too large");
    return false;
  }
  if( deserializeJson(doc, body) != DeserializationError::Ok || !doc.is<JsonObject>() ) {
    webSendError(400, "invalid json");
    return false;
  }
  return true;
}

// Number or digits in a string
bool webJsonUint(JsonVariantConst v, long *value) {
  if( v.is<long>() ) {
    *value = v.as<long>();
    return true;
  }
  if( v.is<const char *>() ) {
    return webParseUint(v.as<const char *>(), value);
  }
  return false;
}

String webClientIp() {
  return server.client().remoteIP().toString();
}

void webLockoutLog(WebLoginResult result, uint32_t retryAfter, const char *what) {
  if( result == WEB_LOGIN_BAD_PASSWORD ) {
    smLog(SM_LOG_WARNING, "%s failed from %s", what, webClientIp().c_str());
    if( retryAfter > 0 ) {
      smLog(SM_LOG_WARNING, "Web login locked for %u s", (unsigned) retryAfter);
    }
  } else if( result == WEB_LOGIN_LOCKED ) {
    smLog(SM_LOG_WARNING, "%s refused from %s, locked for %u s", what, webClientIp().c_str(), (unsigned) retryAfter);
  }
}

// Answer for a failed password check
void webSendLoginFailure(WebLoginResult result, uint32_t retryAfter, int badCode, const char *badMessage) {
  if( result == WEB_LOGIN_LOCKED ) {
    webSendErrorRetry(429, "too many attempts, try again later", retryAfter);
  } else {
    webSendErrorRetry(badCode, badMessage, retryAfter);
  }
}

void handleApiStatus() {
  JsonDocument doc;
  doc["signature"] = app_config.mqtt_id;
  doc["name"] = (const char *) deviceName;

  JsonObject wifi = doc["wifi"].to<JsonObject>();
  wifi["connected"] = ( WiFi.status() == WL_CONNECTED );
  wifi["ssid"] = WiFi.SSID();
  wifi["rssi"] = WiFi.RSSI();
  if( txPolicy.haveRssi() ) wifi["rssi_avg"] = txPolicy.rssiAverage();
  wifi["tx_power_dbm"] = serialized(txDbmText(WiFi.getTxPower()));
  if( txPolicy.ceiling < TXP_20DBM ) wifi["tx_max_dbm"] = txpQuarterDbm(txPolicy.ceiling) / 4.0; // After brown-outs
  wifi["ip"] = WiFi.localIP().toString();
  wifi["gateway"] = WiFi.gatewayIP().toString();
  JsonArray wifiDns = wifi["dns"].to<JsonArray>(); // DNS servers in use (0.0.0.0 = not set, left out)
  for( uint8_t i = 0; i < 2; i++ ) {
    if( WiFi.dnsIP(i) != IPAddress((uint32_t) 0) ) wifiDns.add(WiFi.dnsIP(i).toString());
  }

  JsonObject mqtt = doc["mqtt"].to<JsonObject>();
  uint8_t activeServer = mqttFailover.activeServer();
  mqtt["connected"] = (bool) mqttConnected;
  mqtt["qos"] = app_config.mqtt_qos;
  mqtt["host"] = mqtt_server_host(activeServer);
  mqtt["port"] = mqtt_server_port_in_use(activeServer);
  mqtt["tls"] = mqttTlsPolicy[activeServer].stateName(timeSynced());
  mqtt["tls_warning"] = mqtt_tls_warning(activeServer);
  mqtt["active"] = mqtt_role(activeServer);
  JsonArray servers = mqtt["servers"].to<JsonArray>();
  for( uint8_t i = 0; i < 2; i++ ) {
    JsonObject srv = servers.add<JsonObject>();
    srv["role"] = mqtt_role(i);
    srv["host"] = mqtt_server_host(i);
    srv["port"] = mqtt_server_port_in_use(i);
    srv["tls"] = mqttTlsPolicy[i].stateName(timeSynced());
    srv["tls_attempt"] = mqttTlsPolicy[i].retryingAttempt(); // Failed attempts while the next one is waiting, else 0
    srv["tls_warning"] = mqtt_tls_warning(i);
    MqttServerState st = mqttFailover.serverState(i);
    srv["state"] = st == MQTTF_CONNECTED ? "connected" : st == MQTTF_CONNECTING ? "connecting" : st == MQTTF_FAILED ? "failed"
                 : st == MQTTF_STANDBY ? "standby" : "not configured";
    // No client while an update check or download runs: not a connection attempt
    if( i == activeServer && st == MQTTF_CONNECTING && mqttClient == NULL && !otaIsIdle() ) {
      srv["state"] = "paused for update";
    }
    if( i == activeServer && mqttErrorSeen ) {
      srv["lastError"] = String("type ") + mqttErrorType + ", code " + mqttErrorCode;
    } else {
      srv["lastError"] = nullptr;
    }
    const char *lastText = mqttLastStatus.text(i);
    if( lastText != nullptr && st != MQTTF_NOT_CONFIGURED ) {
      srv["last_status"] = lastText;
      srv["last_status_s"] = mqttLastStatus.ageSeconds(i, millis());
    } else {
      srv["last_status"] = nullptr;
      srv["last_status_s"] = nullptr;
    }
  }
  uint32_t published = mqttLastPublishMs;
  if( published != 0 ) {
    mqtt["last_publish_s"] = ( millis() - published ) / 1000;
  } else {
    mqtt["last_publish_s"] = nullptr;
  }
  mqtt["queued"] = (uint32_t) publishBuffer.count();
  mqtt["dropped"] = publishBuffer.dropped();
  mqtt["untimed"] = mqttUntimedCount;
  if( mqttLastAckMs != 0 ) {
    mqtt["last_ack_s"] = ( millis() - mqttLastAckMs ) / 1000;
  } else {
    mqtt["last_ack_s"] = nullptr;
  }
  // Seconds until the next MQTT publish (the 20 s throttle in mqtt_heartbeat)
  {
    uint32_t sincePublish = millis() - mqtt_throttle_prev;
    mqtt["next_publish_s"] = sincePublish >= MQTT_TOPIC_UPDATE_RATE_MS ? 0 : ( MQTT_TOPIC_UPDATE_RATE_MS - sincePublish + 999 ) / 1000;
  }
  if( mqttErrorSeen ) {
    mqtt["last_error"] = String("type ") + mqttErrorType + ", code " + mqttErrorCode;
  } else {
    mqtt["last_error"] = nullptr;
  }

  JsonObject p1Status = doc["p1"].to<JsonObject>();
  if( p1TelegramSeen ) {
    p1Status["last_telegram_s"] = ( millis() - p1LastTelegramMs ) / 1000;
  } else {
    p1Status["last_telegram_s"] = nullptr;
  }
  p1Status["baud"] = p1EffectiveBaud();
  p1Status["baud_set"] = ( app_config.p1_baudrate[0] != '\0' );
  p1Status["telegrams"] = p1TelegramCount;
  if( p1Average.crcSeen() ) p1Status["crc_errors"] = p1Average.wrongCrcCount(); // absent: meter sends no CRC
  p1Status["connected"] = webP1MeterConnected(p1TelegramSeen, millis() - p1LastTelegramMs, P1_SILENCE_WARNING_MS);
  JsonObject scan = p1Status["scan"].to<JsonObject>();
  scan["active"] = p1ScanActive;
  scan["auto"] = p1ScanActive && p1ScanAuto;
  scan["baud"] = p1ScanActive ? p1ScanBaud : 0;
  scan["step"] = p1ScanActive ? p1ScanStep + 1 : 0;
  scan["steps"] = WEB_P1_SCAN_STEPS;
  scan["result"] = p1ScanResult[0] ? p1ScanResult : nullptr;
  if( p1MeterCode[0] != '\0' ) {
    const char *brand = webMeterBrand(p1MeterCode);
    p1Status["meter_brand"] = brand ? brand : p1MeterCode;
    p1Status["meter_model"] = p1MeterModel;
  } else {
    p1Status["meter_brand"] = nullptr;
    p1Status["meter_model"] = nullptr;
  }
  // DSMR version from the telegram (field 1-3:0.2.8, for example "50" = DSMR 5.0), null until seen
  if( p1TelegramSeen && DSMRVersion[0] >= '0' && DSMRVersion[0] <= '9' ) {
    p1Status["dsmr"] = DSMRVersion;
  } else {
    p1Status["dsmr"] = nullptr;
  }

  uint8_t clients = 0;
  JsonObject tcp = doc["tcp"].to<JsonObject>();
  JsonArray tcpList = tcp["list"].to<JsonArray>(); // IP address of each connected client
  JsonArray tcpNameList = tcp["names"].to<JsonArray>(); // DNS name in the same order, "" when unknown
  for( uint8_t i = 0; i < TCP_DATA_SERVER_MAX_CLIENTS; i++ ) {
    if( tcpServerClient[i].connected() ) {
      clients++;
      tcpList.add(tcpServerClient[i].remoteIP().toString());
      tcpNameList.add(tcpNames[i].ip == (uint32_t) tcpServerClient[i].remoteIP() ? (const char *) tcpNames[i].name : "");
    }
  }
  tcp["port"] = app_config.tcp_port;
  tcp["clients"] = clients;

  doc["firmware"] = FW_VERSION;
  doc["uptime_s"] = millis() / 1000;
  doc["wifi"]["mask"] = WiFi.subnetMask().toString();
  if( netTrial ) {
    doc["net_trial"]["left_s"] = netTrialLeft(netTrialMs, millis());
    doc["net_trial"]["applied"] = !netPendingApply;
    doc["net_trial"]["ip"] = netConfig.fixed ? (const char *) netConfig.ip : "";
  }
  doc["heap_free"] = ESP.getFreeHeap();
  doc["heap_block"] = ESP.getMaxAllocHeap(); // Largest free block: a TLS connection needs large ones (#144)
  doc["time"] = serialized(timeSyncJson());
  doc["ota"] = serialized(otaStatusJson());
  doc["password_set"] = webAuthPasswordSet();
  doc["wifi_change"] = serialized(wifiChangeResultJson());

  String json;
  serializeJson(doc, json);
  webSendJson(200, json);
}

void handleApiSession() {
  String sid = webSid();
  JsonDocument doc;
  doc["password_set"] = webAuthPasswordSet();
  doc["logged_in"] = webAuthLoggedIn(sid.c_str());
  doc["csrf"] = webAuthCsrf(sid.c_str());
  String json;
  serializeJson(doc, json);
  webSendJson(200, json);
}

void handleApiLogin() {
  if( !webCheckPost() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  if( !webAuthPasswordSet() ) {
    webSendError(400, "no password is set");
    return;
  }
  char sid[WEB_TOKEN_HEX_SIZE], csrf[WEB_TOKEN_HEX_SIZE];
  uint32_t retryAfter = 0;
  WebLoginResult result = webAuthLogin(body["password"] | "", sid, csrf, &retryAfter);
  if( result == WEB_LOGIN_OK ) {
    char cookie[96];
    webAuthCookie(cookie, sizeof(cookie), sid);
    server.sendHeader("Set-Cookie", cookie);
    JsonDocument doc;
    doc["ok"] = true;
    doc["csrf"] = csrf;
    String json;
    serializeJson(doc, json);
    webSendJson(200, json);
    return;
  }
  webLockoutLog(result, retryAfter, "Web login");
  webSendLoginFailure(result, retryAfter, 401, "wrong password");
}

void handleApiLogout() {
  if( !webCheckPost() ) {
    return;
  }
  webAuthLogout(webSid().c_str());
  char cookie[96];
  webAuthClearCookie(cookie, sizeof(cookie));
  server.sendHeader("Set-Cookie", cookie);
  webSendOk();
}

void handleApiSettings() {
  if( !webRequireAuth() ) {
    return;
  }
  JsonDocument doc;
  doc["password_set"] = webAuthPasswordSet();
  JsonObject mqtt = doc["mqtt"].to<JsonObject>();
  mqtt["host"] = app_config.mqtt_remote_host;
  mqtt["port"] = atoi(app_config.mqtt_remote_port);
  mqtt["user"] = app_config.mqtt_username;
  mqtt["password"]["set"] = ( app_config.mqtt_password[0] != '\0' );
  mqtt["tls"] = app_config.mqtt_tls;
  mqtt["tls_fallback"] = app_config.mqtt_tls_fallback;
  mqtt["plain_port"] = atoi(app_config.mqtt_plain_port);
  mqtt["qos"] = app_config.mqtt_qos;
  JsonObject mqtt2 = doc["mqtt2"].to<JsonObject>();
  mqtt2["host"] = app_config.mqtt2_remote_host;
  mqtt2["port"] = atoi(app_config.mqtt2_remote_port);
  mqtt2["user"] = app_config.mqtt2_username;
  mqtt2["password"]["set"] = ( app_config.mqtt2_password[0] != '\0' );
  mqtt2["tls"] = app_config.mqtt2_tls;
  mqtt2["tls_fallback"] = app_config.mqtt2_tls_fallback;
  mqtt2["plain_port"] = atoi(app_config.mqtt2_plain_port);
  doc["p1"]["baud"] = app_config.p1_baudrate[0] == '\0' ? 0 : p1EffectiveBaud();
  doc["tcp"]["port"] = app_config.tcp_port;
  doc["log"]["level"] = remoteLogLevelName(app_config.log_level);
  doc["net"]["name"] = (const char *) deviceName;
  doc["net"]["mode"] = netConfig.fixed ? "fixed" : "dhcp";
  doc["net"]["ip"] = netConfig.ip;
  doc["net"]["mask"] = netConfig.mask;
  doc["net"]["gateway"] = netConfig.gateway;
  doc["dns"]["primary"] = dnsPrimary;
  doc["dns"]["secondary"] = dnsSecondary;
  doc["dns"]["active"] = WiFi.dnsIP(0).toString();
  doc["updates"]["enabled"] = otaEnabled();
  doc["updates"]["channel"] = otaChannel();
  doc["wifi"]["ssid"] = WiFi.SSID();
  doc["wifi"]["tx_adapt"] = txPolicy.enabled;
  doc["wifi"]["tx_manual_dbm"] = txpQuarterDbm(txPolicy.manual) / 4.0;
  doc["wifi"]["password"]["set"] = ( WiFi.psk().length() > 0 );
  String json;
  serializeJson(doc, json);
  webSendJson(200, json);
}

// Optional tls, tls_fallback and plain_port of one server; missing = unchanged, wrong type or port = false
static bool webTlsSettings(JsonVariant obj, bool *tls, bool *fallback, long *plainPort) {
  if( !obj["tls"].isUnbound() ) {
    if( !obj["tls"].is<bool>() ) return false;
    *tls = obj["tls"].as<bool>();
  }
  if( !obj["tls_fallback"].isUnbound() ) {
    if( !obj["tls_fallback"].is<bool>() ) return false;
    *fallback = obj["tls_fallback"].as<bool>();
  }
  if( !obj["plain_port"].isUnbound() ) {
    long value = 0;
    if( !webJsonUint(obj["plain_port"], &value) || !webValidMqttPort(value) ) return false;
    *plainPort = value;
  }
  return true;
}

void handleApiSettingsMqtt() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  const char *host = body["host"] | "";
  long port = 0;
  if( !webValidMqttHost(host) ) {
    webSendError(400, "invalid host");
    return;
  }
  if( !webJsonUint(body["port"], &port) || !webValidMqttPort(port) ) {
    webSendError(400, "invalid port");
    return;
  }
  bool newTls = app_config.mqtt_tls, newFallback = app_config.mqtt_tls_fallback;
  long plainPort = atol(app_config.mqtt_plain_port);
  if( !webTlsSettings(body, &newTls, &newFallback, &plainPort) ) {
    webSendError(400, "invalid TLS setting");
    return;
  }
  if( newTls != app_config.mqtt_tls && port == atol(app_config.mqtt_remote_port) ) {
    port = mqttPortForTlsToggle(app_config.mqtt_tls, newTls, (int) port); // Port not changed by the client: default of the old mode follows
  }
  bool newUser = body["user"].is<const char *>();
  const char *user = body["user"] | "";
  const char *password = body["password"] | "";
  long newQos = app_config.mqtt_qos; // Omitted = unchanged
  if( !body["qos"].isUnbound() && ( !webJsonUint(body["qos"], &newQos) || newQos > 1 ) ) {
    webSendError(400, "invalid qos");
    return;
  }
  if( !webValidMqttUser(user) ) {
    webSendError(400, "invalid user");
    return;
  }
  if( !webValidMqttPassword(password) ) {
    webSendError(400, "invalid password");
    return;
  }

  // Secondary: omitted = unchanged, null or empty host = remove
  JsonVariant sec = body["secondary"];
  bool hasSec = !body["secondary"].isUnbound();
  bool secRemove = false;
  const char *host2 = "";
  const char *user2 = "";
  const char *password2 = "";
  bool newUser2 = false;
  long port2 = 0;
  bool newTls2 = app_config.mqtt2_tls, newFallback2 = app_config.mqtt2_tls_fallback;
  long plainPort2 = atol(app_config.mqtt2_plain_port);
  if( hasSec && sec.isNull() ) {
    secRemove = true;
  } else if( hasSec && !sec.is<JsonObject>() ) {
    webSendError(400, "invalid secondary");
    return;
  } else if( hasSec ) {
    host2 = sec["host"] | "";
    secRemove = ( host2[0] == '\0' );
    if( !secRemove ) {
      newUser2 = sec["user"].is<const char *>();
      user2 = sec["user"] | "";
      password2 = sec["password"] | "";
      if( !webValidMqttHost(host2) ) {
        webSendError(400, "invalid secondary host");
        return;
      }
      if( !webJsonUint(sec["port"], &port2) || !webValidMqttPort(port2) ) {
        webSendError(400, "invalid secondary port");
        return;
      }
      if( !webTlsSettings(sec, &newTls2, &newFallback2, &plainPort2) ) {
        webSendError(400, "invalid secondary TLS setting");
        return;
      }
      if( newTls2 != app_config.mqtt2_tls && port2 == atol(app_config.mqtt2_remote_port) ) {
        port2 = mqttPortForTlsToggle(app_config.mqtt2_tls, newTls2, (int) port2);
      }
      if( !webValidMqttUser(user2) ) {
        webSendError(400, "invalid secondary user");
        return;
      }
      if( !webValidMqttPassword(password2) ) {
        webSendError(400, "invalid secondary password");
        return;
      }
    }
  }
  const char *finalHost2 = secRemove ? "" : ( host2[0] != '\0' ? host2 : app_config.mqtt2_remote_host );
  long finalPort2 = ( host2[0] != '\0' && !secRemove ) ? port2 : atol(app_config.mqtt2_remote_port);
  if( finalHost2[0] != '\0' && !webMqttServersDistinct(host, port, finalHost2, finalPort2) ) {
    webSendError(400, "primary and secondary server are the same");
    return;
  }

  APP_CONFIG_STRUCT previous = app_config;
  if( secRemove ) {
    app_config.mqtt2_username[0] = '\0';
    app_config.mqtt2_password[0] = '\0';
    app_config.mqtt2_remote_host[0] = '\0';
    app_config.mqtt2_remote_port[0] = '\0';
    app_config.mqtt2_tls = false;
    app_config.mqtt2_tls_fallback = MQTT_TLS_FALLBACK_DEFAULT;
    strcpy(app_config.mqtt2_plain_port, MQTT_PLAIN_PORT_DEFAULT);
  } else if( host2[0] != '\0' ) {
    strlcpy(app_config.mqtt2_remote_host, host2, MQTT_REMOTE_HOST_LENGTH);
    snprintf(app_config.mqtt2_remote_port, MQTT_REMOTE_PORT_LENGTH, "%ld", port2);
    app_config.mqtt2_tls = newTls2;
    app_config.mqtt2_tls_fallback = newFallback2;
    snprintf(app_config.mqtt2_plain_port, MQTT_REMOTE_PORT_LENGTH, "%ld", plainPort2);
    if( newUser2 ) {
      strlcpy(app_config.mqtt2_username, user2, MQTT_USERNAME_LENGTH);
    }
    if( password2[0] != '\0' ) {
      strlcpy(app_config.mqtt2_password, password2, MQTT_PASSWORD_LENGTH);
    }
  }
  strlcpy(app_config.mqtt_remote_host, host, MQTT_REMOTE_HOST_LENGTH);
  snprintf(app_config.mqtt_remote_port, MQTT_REMOTE_PORT_LENGTH, "%ld", port);
  app_config.mqtt_tls = newTls;
  app_config.mqtt_tls_fallback = newFallback;
  app_config.mqtt_qos = (uint8_t) newQos;
  snprintf(app_config.mqtt_plain_port, MQTT_REMOTE_PORT_LENGTH, "%ld", plainPort);
  if( newUser ) {
    strlcpy(app_config.mqtt_username, user, MQTT_USERNAME_LENGTH);
  }
  if( password[0] != '\0' ) { // Empty keeps the stored password
    strlcpy(app_config.mqtt_password, password, MQTT_PASSWORD_LENGTH);
  }
  if( !writeAppConfig(&app_config) ) {
    app_config = previous;
    smLog(SM_LOG_ERROR, "Could not save the configuration");
    webSendError(500, "could not save the settings");
    return;
  }
  smLog(SM_LOG_INFO, "MQTT settings changed");
  if( app_config.mqtt_qos == 0 ) { // Delivery "once" keeps no backlog (#14)
    publishBuffer.clear();
    mqttBuffering = false;
  }
  mqttErrorSeen = false;
  mqttLastPublishMs = 0;
  mqttLastStatus.reset();
  mqttFailover.init(mqtt_secondary_configured(), millis());
  mqtt_policy_begin();
  mqtt_init(mqttFailover.activeServer());
  webSendOk();
}

// Why a scan is not possible now, NULL when it is
static const char *wifiScanRefused(void)
{
  if( otaIsInstalling() ) return "an update is being installed";
  if( netTrial ) return "confirm the network settings first";
  if( wifiChangeActive() ) return "a WiFi change is running";
  return NULL;
}

// Starts a scan in the background; the page polls handleApiWifiScanResult()
void handleApiWifiScan() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  const char *refused = wifiScanRefused();
  if( refused != NULL ) {
    webSendError(409, refused);
    return;
  }
  if( WiFi.scanComplete() != WIFI_SCAN_RUNNING ) {
    WiFi.scanDelete();
    if( WiFi.scanNetworks(true) == WIFI_SCAN_FAILED ) {
      webSendError(500, "the scan could not start");
      return;
    }
  }
  webSendJson(200, "{\"ok\":true}");
}

void handleApiWifiScanResult() {
  if( !webRequireAuth() ) {
    return;
  }
  int found = WiFi.scanComplete();
  if( found == WIFI_SCAN_RUNNING ) {
    webSendJson(200, "{\"busy\":true}");
    return;
  }
  if( found < 0 ) {
    webSendError(409, "the scan failed, try again");
    return;
  }
  WifiScanList list = {};
  for( int i = 0; i < found; i++ ) {
    wifiScanAdd(list, WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
  }
  WiFi.scanDelete();
  JsonDocument doc;
  doc["busy"] = false;
  JsonArray networks = doc["networks"].to<JsonArray>();
  for( uint8_t i = 0; i < list.count; i++ ) {
    JsonObject n = networks.add<JsonObject>();
    n["ssid"] = list.net[i].ssid;
    n["rssi"] = list.net[i].rssi;
    n["secure"] = list.net[i].secure;
  }
  String body;
  serializeJson(doc, body);
  webSendJson(200, body);
}

void handleApiSettingsWifi() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  const char *ssid = body["ssid"] | "";
  const char *password = body["password"] | "";
  if( !webValidSsid(ssid) ) {
    webSendError(400, "the SSID needs 1 to 32 characters");
    return;
  }
  if( !webValidWifiPassword(password) ) {
    webSendError(400, "the WiFi password needs 8 to 63 characters, or none for an open network");
    return;
  }
  if( netTrial ) {
    webSendError(409, "confirm the network settings first");
    return;
  }
  if( wifiChangeActive() ) {
    webSendError(409, "a WiFi change is already running");
    return;
  }
  if( !wifiChangeStart(ssid, password) ) {
    smLog(SM_LOG_ERROR, "Could not store the WiFi change");
    webSendError(500, "could not store the settings");
    return;
  }
  smLogSsid(SM_LOG_INFO, "WiFi change to " REMOTE_LOG_SSID_BEGIN "%s" REMOTE_LOG_SSID_END " requested", ssid);
  // The IP address may change, so answer before the connection drops
  webSendJson(202, "{\"ok\":true,\"applying\":true}");
}

/******************************************************************
*
* Meter search (V2.12): "Check for meter" on the status page. Only when no meter is connected. The
* UART listens at each baud rate of the DSMR specs in turn, starting at 115200 (WEB_P1_SCAN_STEP_MS per
* step, WEB_P1_SCAN_STEPS steps) until a telegram is read; that baud rate is then saved. Without a telegram the configured baud rate
* is restored.
*
******************************************************************/
static void p1ScanApply(uint8_t step)
{
  p1ScanStep = step;
  p1ScanBaud = webP1ScanBaud(step);
  p1ScanStepMs = millis();
  Serial1.end();
  p1_uart_begin_baud(p1ScanBaud);
  p1_msg_state = P1_MSG_S0;
  p1_reset();
  smLog(SM_LOG_INFO, "Meter search: listening at %ld baud (%s), step %u of %d", p1ScanBaud, p1ScanBaud == 9600 ? "7E1" : "8N1",
        (unsigned) step + 1, WEB_P1_SCAN_STEPS);
}

// A telegram was read during the search
void p1ScanFound()
{
  p1ScanActive = false;
  strlcpy(p1ScanResult, "found", sizeof(p1ScanResult));
  if( app_config.p1_baudrate[0] == '\0' || p1ScanBaud != p1EffectiveBaud() ) {
    APP_CONFIG_STRUCT previous = app_config;
    snprintf(app_config.p1_baudrate, P1_BAUDRATE_LENGTH, "%ld", p1ScanBaud);
    if( !writeAppConfig(&app_config) ) {
      app_config = previous;
      smLog(SM_LOG_ERROR, "Meter found at %ld baud but the setting could not be saved", p1ScanBaud);
      return;
    }
  }
  p1Silent = false;
  smLog(SM_LOG_INFO, "Meter found at %ld baud (%s), saved", p1ScanBaud, p1ScanBaud == 9600 ? "7E1" : "8N1");
}

// A telegram was read at the default rate while no baud rate was set, outside a search
void p1SaveDefaultBaud()
{
  APP_CONFIG_STRUCT previous = app_config;
  strlcpy(app_config.p1_baudrate, "115200", P1_BAUDRATE_LENGTH);
  if( !writeAppConfig(&app_config) ) {
    app_config = previous;
    smLog(SM_LOG_ERROR, "Meter read at 115200 baud but the setting could not be saved");
    return;
  }
  smLog(SM_LOG_INFO, "Meter read at 115200 baud (8N1), saved");
}

// Every loop: next step or the end of the search
void p1ScanStepper()
{
  if( !p1ScanActive || millis() - p1ScanStepMs < WEB_P1_SCAN_STEP_MS ) return;
  if( p1ScanStep + 1 < WEB_P1_SCAN_STEPS ) {
    p1ScanApply(p1ScanStep + 1);
    return;
  }
  p1ScanActive = false;
  strlcpy(p1ScanResult, "none", sizeof(p1ScanResult));
  Serial1.end();
  p1_uart_begin();
  p1_msg_state = P1_MSG_S0;
  p1_reset();
  p1LastTelegramMs = millis();
  if( p1ScanAuto ) {
    smLog(SM_LOG_WARNING, "Automatic meter search: none, next try in %lu min", WEB_P1_AUTOSCAN_RETRY_MS / 60000UL);
    return;
  }
  smLog(SM_LOG_WARNING, "Meter search: no telegram at 9600 or 115200 baud, back to %ld baud (cable, meter without P1 port, P1 port not enabled?)",
        p1EffectiveBaud());
}

// Every loop: start the automatic search while no baud rate is set, or stop it when OTA starts
void p1AutoScanStepper()
{
  if( app_config.p1_baudrate[0] != '\0' ) return;
  bool otaIdle = otaIsIdle();
  if( p1ScanActive ) {
    if( p1ScanAuto && !otaIdle ) {
      p1ScanActive = false;
      Serial1.end();
      p1_uart_begin();
      p1_msg_state = P1_MSG_S0;
      p1_reset();
      p1LastTelegramMs = millis();
      smLog(SM_LOG_INFO, "Automatic meter search stopped (update started)");
    }
    return;
  }
  if( !webP1AutoScanDue(true, WiFi.status() == WL_CONNECTED, (WiFi.getMode() & WIFI_AP) != 0, otaIdle, p1ScanActive,
                        webP1MeterConnected(p1TelegramSeen, millis() - p1LastTelegramMs, P1_SILENCE_WARNING_MS),
                        millis(), p1AutoScanRan, millis() - p1AutoScanStartMs) ) return;
  p1AutoScanRan = true;
  p1AutoScanStartMs = millis();
  p1ScanAuto = true;
  p1ScanActive = true;
  p1ScanResult[0] = '\0';
  smLog(SM_LOG_INFO, "Automatic meter search started (no baud rate set)");
  p1ScanApply(0);
}

void handleApiP1Scan() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  if( p1ScanActive ) {
    webSendError(409, "the meter search is already running");
    return;
  }
  if( webP1MeterConnected(p1TelegramSeen, millis() - p1LastTelegramMs, P1_SILENCE_WARNING_MS) ) {
    webSendError(409, "a meter is connected");
    return;
  }
  p1ScanAuto = false;
  p1ScanActive = true;
  p1ScanResult[0] = '\0';
  smLog(SM_LOG_INFO, "Meter search started");
  p1ScanApply(0);
  webSendJson(202, "{\"ok\":true,\"message\":\"meter search started\"}");
}

void handleApiSettingsP1() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  long baud = 0;
  bool baudNull = body["baud"].isNull();
  if( (!baudNull && !webJsonUint(body["baud"], &baud)) || !webValidBaud(baud) ) {
    webSendError(400, "baud must be 115200, 9600 or 0 (not set)");
    return;
  }
  if( p1ScanActive ) {
    webSendError(409, "the meter search is running");
    return;
  }

  APP_CONFIG_STRUCT previous = app_config;
  if( baud == 0 ) {
    app_config.p1_baudrate[0] = '\0';
  } else {
    snprintf(app_config.p1_baudrate, P1_BAUDRATE_LENGTH, "%ld", baud);
  }
  if( !writeAppConfig(&app_config) ) {
    app_config = previous;
    smLog(SM_LOG_ERROR, "Could not save the configuration");
    webSendError(500, "could not save the settings");
    return;
  }
  Serial1.end();
  p1_uart_begin();
  p1_msg_state = P1_MSG_S0;
  p1_reset();
  p1LastTelegramMs = millis();
  p1Silent = false;
  if( baud == 0 ) {
    p1AutoScanRan = false;
    smLog(SM_LOG_INFO, "P1 baud rate not set, searching automatically");
  } else {
    smLog(SM_LOG_INFO, "P1 baud rate changed to %ld (%s)", baud, baud == 9600 ? "7E1" : "8N1");
  }
  webSendOk();
}

void handleApiSettingsLog() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  int level = 0;
  if( !body["level"].is<const char *>() || !remoteLogLevelFromName(body["level"].as<const char *>(), &level) ) {
    webSendError(400, "level must be debug, info, warning or error");
    return;
  }
  APP_CONFIG_STRUCT previous = app_config;
  app_config.log_level = (uint8_t) level;
  if( !writeAppConfig(&app_config) ) {
    app_config = previous;
    smLog(SM_LOG_ERROR, "Could not save the configuration");
    webSendError(500, "could not save the settings");
    return;
  }
  smLog(SM_LOG_INFO, "Remote log level changed to %s", remoteLogLevelName(level));
  webSendOk();
}

void handleApiSettingsTcp() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  long port = 0;
  if( !webJsonUint(body["port"], &port) || !webValidTcpPort(port) ) {
    webSendError(400, "port must be 1024-65535 and not 80");
    return;
  }

  APP_CONFIG_STRUCT previous = app_config;
  app_config.tcp_port = (uint16_t) port;
  if( !writeAppConfig(&app_config) ) {
    app_config = previous;
    smLog(SM_LOG_ERROR, "Could not save the configuration");
    webSendError(500, "could not save the settings");
    return;
  }
  // Answer first: the clients of the old port are dropped below, this one stays on HTTP
  webSendOk();
  tcpServer.end();
  for( uint8_t i = 0; i < TCP_DATA_SERVER_MAX_CLIENTS; i++ ) {
    tcpServerClient[i].stop();
  }
  tcpServer.begin(app_config.tcp_port);
  mdns_service_port_set("_p1data", "_tcp", app_config.tcp_port);
  smLog(SM_LOG_INFO, "TCP data port changed from %u to %u", (unsigned) previous.tcp_port, (unsigned) app_config.tcp_port);
}

void handleApiSettingsNetwork() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  if( netTrial || wifiChangeActive() ) {
    webSendError(409, "another network change is waiting to finish");
    return;
  }
  const char *mode = body["mode"] | "";
  if( strcmp(mode, "dhcp") != 0 && strcmp(mode, "fixed") != 0 ) {
    webSendError(400, "mode must be dhcp or fixed");
    return;
  }
  NetConfig now = netConfig;
  now.fixed = strcmp(mode, "fixed") == 0;
  struct { const char *key; char *to; bool used; } fields[] = {
    { "ip", now.ip, now.fixed }, { "mask", now.mask, now.fixed }, { "gateway", now.gateway, now.fixed },
    { "dns1", now.dns1, true }, { "dns2", now.dns2, true },
  };
  for( auto &field : fields ) {
    if( !field.used ) continue;
    String value = body[field.key] | "";
    value.trim();
    if( value.length() > 15 ) {
      webSendError(400, "not an IPv4 address");
      return;
    }
    strlcpy(field.to, value.c_str(), sizeof(now.ip));
  }
  const char *wrong = netCheck(now);
  if( wrong != NULL ) {
    webSendError(400, wrong);
    return;
  }
  char name[NET_NAME_SIZE];
  strlcpy(name, deviceName, sizeof(name));
  String wanted = body["name"] | (const char *) deviceName; // Absent: keep the name
  wanted.trim();
  if( !netName(wanted.c_str(), name) ) {
    webSendError(400, "device name: 1 to 31 letters, digits or -, not starting or ending with -");
    return;
  }
  bool renamed = strcmp(name, deviceName) != 0;
  if( renamed ) { // Not part of the trial: the kit stays reachable by address
    Preferences prefs;
    bool saved = prefs.begin("net", false) && prefs.putString("name", name) > 0;
    prefs.end();
    if( !saved ) {
      smLog(SM_LOG_ERROR, "Could not save the configuration");
      webSendError(500, "could not save the settings");
      return;
    }
  }
  bool trial = netNeedsTrial(netConfig, now);
  if( ( trial && !netStore(netConfig, "old_", true) ) || !netStore(now, "", false) ) {
    smLog(SM_LOG_ERROR, "Could not save the configuration");
    webSendError(500, "could not save the settings");
    return;
  }
  netConfig = now;
  strlcpy(dnsPrimary, now.dns1, sizeof(dnsPrimary));
  strlcpy(dnsSecondary, now.dns2, sizeof(dnsSecondary));
  if( trial ) {
    netTrial = true;
    netTrialMs = millis();
    netPendingApply = true;
    smLog(SM_LOG_INFO, "Network settings changed to %s, waiting for confirmation", now.fixed ? "a fixed address" : "DHCP");
  } else {
    applyFixedDns(false);
    if( !renamed ) smLog(SM_LOG_INFO, "DNS servers changed");
  }
  if( renamed ) {
    strlcpy(deviceName, name, sizeof(deviceName));
    WiFi.STA.setHostname(deviceName); // The router sees it at the next connection
    smLog(SM_LOG_INFO, "Device name changed"); // Without the name: the log is also sent to the server
  }
  JsonDocument answer;
  answer["ok"] = true;
  answer["trial"] = trial;
  answer["ip"] = now.fixed ? (const char *) now.ip : "";
  answer["name"] = (const char *) deviceName;
  answer["renamed"] = renamed;
  String json;
  serializeJson(answer, json);
  webSendJson(200, json);
  if( renamed ) mdns_hostname_set(deviceName); // After the answer: the browser may be using the old name
}

void handleApiSettingsNetworkConfirm() {
  // No login: it only keeps what a logged-in user just set, and on the new address there is no session yet
  if( !webCheckPost() ) {
    return;
  }
  if( !netTrial || netPendingApply ) {
    webSendError(409, "there is nothing to confirm");
    return;
  }
  Preferences prefs;
  if( !prefs.begin("net", false) || !prefs.remove("trial") ) {
    prefs.end();
    webSendError(500, "could not save the settings");
    return;
  }
  prefs.end();
  netTrial = false;
  smLog(SM_LOG_INFO, "Network settings confirmed");
  webSendOk();
}

void handleApiSettingsTxPower() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  if( !body["adapt"].is<bool>() ) {
    webSendError(400, "adapt must be true or false");
    return;
  }
  bool adapt = body["adapt"].as<bool>();
  TxLevel manual = txPolicy.manual;
  if( !body["level_dbm"].isNull() ) {
    float dbm = body["level_dbm"].as<float>(); // 0 when it is not a number
    uint8_t i = 0;
    while( i < TXP_LEVELS && dbm * 4.0f != (float) txpQuarterDbm((TxLevel) i) ) i++;
    if( i == TXP_LEVELS ) {
      webSendError(400, "level_dbm must be 2, 5, 8.5, 11, 13, 15, 16.5, 18 or 20");
      return;
    }
    manual = (TxLevel) i;
  }
  Preferences prefs;
  if( !prefs.begin("net", false) || prefs.putBool("tx_adapt", adapt) == 0 || prefs.putUChar("tx_manual", txpCode(manual)) == 0 ) {
    prefs.end();
    smLog(SM_LOG_ERROR, "Could not save the configuration");
    webSendError(500, "could not save the settings");
    return;
  }
  prefs.remove("tx_max"); // Saving the settings lifts the limit of brown-outs
  prefs.end();
  txPolicy.ceiling = TXP_20DBM;
  txPolicy.enabled = adapt;
  txPolicy.manual = manual;
  if( adapt ) {
    smLog(SM_LOG_INFO, "Adapt WiFi TX power to signal: on");
  } else {
    smLog(SM_LOG_INFO, "Adapt WiFi TX power to signal: off, chosen %s dBm",
          txpText(txpQuarterDbm(manual)));
  }
  webSendOk();
}

void handleApiSettingsUpdates() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  if( !body["enabled"].is<bool>() ) {
    webSendError(400, "enabled must be true or false");
    return;
  }
  const char *channel = body["channel"] | "";
  if( !webValidChannel(channel) ) {
    webSendError(400, "channel must be stable or beta");
    return;
  }
  bool enabled = body["enabled"].as<bool>();
  otaSaveSettings(enabled, channel);
  smLog(SM_LOG_INFO, "Update settings changed: automatic updates %s, channel %s", enabled ? "on" : "off", channel);
  webSendOk();
}

void handleApiPassword() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  bool remove = body["remove"] | false;
  const char *newPassword = body["new"] | "";
  if( !remove && !webValidPassword(newPassword) ) {
    webSendError(400, "the new password needs 8 to 64 characters");
    return;
  }
  bool had = webAuthPasswordSet();
  if( remove && !had ) {
    webSendError(400, "no password is set");
    return;
  }
  if( had ) {
    uint32_t retryAfter = 0;
    WebLoginResult result = webAuthCheckCurrent(body["current"] | "", &retryAfter);
    if( result != WEB_LOGIN_OK ) {
      webLockoutLog(result, retryAfter, "Web password change");
      webSendLoginFailure(result, retryAfter, 403, "current password is wrong");
      return;
    }
  }

  JsonDocument doc;
  doc["ok"] = true;
  char sid[WEB_TOKEN_HEX_SIZE], csrf[WEB_TOKEN_HEX_SIZE];
  if( remove ) {
    webAuthRemovePassword();
    char cookie[96];
    webAuthClearCookie(cookie, sizeof(cookie));
    server.sendHeader("Set-Cookie", cookie);
    strlcpy(csrf, webAuthCsrf(""), sizeof(csrf)); // Per-boot token again
    smLog(SM_LOG_INFO, "Web password removed");
  } else {
    if( !webAuthSetPassword(newPassword) ) {
      smLog(SM_LOG_ERROR, "Could not store the web password");
      webSendError(500, "could not store the password");
      return;
    }
    webAuthStartSession(sid, csrf); // Changing the password ended all sessions, keep this one
    char cookie[96];
    webAuthCookie(cookie, sizeof(cookie), sid);
    server.sendHeader("Set-Cookie", cookie);
    smLog(SM_LOG_INFO, had ? "Web password changed" : "Web password set");
  }
  doc["password_set"] = webAuthPasswordSet();
  doc["csrf"] = csrf;
  String json;
  serializeJson(doc, json);
  webSendJson(200, json);
}

void handleApiRestart() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  smLog(SM_LOG_INFO, "Restart requested from the web interface");
  webRestartAtMs = ( millis() + 1000 ) | 1; // Answer first, loop() restarts a second later
  webSendJson(202, "{\"ok\":true,\"restarting\":true}");
}

void webApiBegin() {
  static const char *headers[] = { "Cookie", "Origin", "X-CSRF" };
  server.collectHeaders(headers, 3);
  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.on("/api/time/sync", HTTP_POST, handleApiTimeSync);
  server.on("/api/restart", HTTP_POST, handleApiRestart);
  server.on("/api/p1/scan", HTTP_POST, handleApiP1Scan);
  server.on("/api/session", HTTP_GET, handleApiSession);
  server.on("/api/login", HTTP_POST, handleApiLogin);
  server.on("/api/logout", HTTP_POST, handleApiLogout);
  server.on("/api/settings", HTTP_GET, handleApiSettings);
  server.on("/api/settings/mqtt", HTTP_POST, handleApiSettingsMqtt);
  server.on("/api/mqtt/reconnect", HTTP_POST, handleApiMqttReconnect);
  server.on("/api/settings/wifi", HTTP_POST, handleApiSettingsWifi);
  server.on("/api/wifi/scan", HTTP_POST, handleApiWifiScan);
  server.on("/api/wifi/scan", HTTP_GET, handleApiWifiScanResult);
  server.on("/api/settings/txpower", HTTP_POST, handleApiSettingsTxPower);
  server.on("/api/settings/p1", HTTP_POST, handleApiSettingsP1);
  server.on("/api/settings/tcp", HTTP_POST, handleApiSettingsTcp);
  server.on("/api/settings/log", HTTP_POST, handleApiSettingsLog);
  server.on("/api/settings/network", HTTP_POST, handleApiSettingsNetwork);
  server.on("/api/settings/network/confirm", HTTP_POST, handleApiSettingsNetworkConfirm);
  server.on("/api/settings/updates", HTTP_POST, handleApiSettingsUpdates);
  server.on("/api/password", HTTP_POST, handleApiPassword);
}

/******************************************************************/
void handleLoggingApi()
/*
short:      Event log as JSON, oldest entry first
inputs:     optional query parameter level=debug|info|warning|error (minimum level, default debug)
outputs:    {"firmware_version":"..","uptime_ms":..,"total":..,"dropped":..,"entries":[{"uptime_ms":..,"level":"..","message":".."}]}
notes:      Contains no passwords; the kit is only reachable on the local network.
Version :   V2.0
*******************************************************************/
{
  uint8_t minLevel = SM_LOG_DEBUG;
  if( server.hasArg("level") ) {
    String level = server.arg("level");
    bool known = false;
    for( uint8_t l = SM_LOG_DEBUG; l <= SM_LOG_ERROR; l++ ) {
      if( level.equalsIgnoreCase(smLogLevelNames[l]) ) {
        minLevel = l;
        known = true;
      }
    }
    if( !known ) {
      server.send(400, "application/json", "{\"error\":\"level must be debug, info, warning or error\"}");
      return;
    }
  }

  uint16_t stored = smLogTotal < SM_LOG_SIZE ? smLogTotal : SM_LOG_SIZE;
  uint16_t first = ( smLogHead + SM_LOG_SIZE - stored ) % SM_LOG_SIZE;

  JsonDocument doc;
  doc["firmware_version"] = FW_VERSION;
  doc["uptime_ms"] = millis();
  char iso[32];
  if( timeSyncLocalIso(iso, sizeof(iso)) ) {
    doc["timestamp"] = iso;
  }
  doc["time_synced"] = timeSynced();
  doc["total"] = smLogTotal;
  doc["dropped"] = smLogTotal - stored;
  JsonArray entries = doc["entries"].to<JsonArray>();
  uint32_t nowMs = millis();
  uint32_t nowUnix = timeSyncUnix(); // 0 when not synchronised
  for( uint16_t i = 0; i < stored; i++ ) {
    SM_LOG_ENTRY_STRUCT *entry = &smLogEntries[(first + i) % SM_LOG_SIZE];
    if( entry->level < minLevel ) {
      continue;
    }
    JsonObject item = entries.add<JsonObject>();
    item["uptime_ms"] = entry->uptime_ms;
    // Local time of the entry, worked out from its uptime once the time is synchronised
    if( nowUnix != 0 ) {
      uint32_t ageS = (uint32_t) ( nowMs - entry->uptime_ms ) / 1000UL;
      char entryIso[32];
      if( timeSyncLocalIsoAt(entryIso, sizeof(entryIso), nowUnix - ageS) ) {
        item["timestamp"] = entryIso;
      }
    }
    item["level"] = smLogLevelNames[entry->level];
    item["message"] = entry->message;
  }

  String json = "";
  serializeJson(doc, json);
  server.send(200, "application/json", json);
}

/******************************************************************/
void handleNotFound () {
  server.send(404, "text/plain", "404: Not found"); // Send HTTP status 404 (Not Found) when there's no handler for the URI in the request
}

/******************************************************************/
/* Documentation
  - https://github.com/energietransitie/dsmr-info/blob/main/dsmr-p1-specs.csv
  - https://github.com/energietransitie/dsmr-info/blob/main/dsmr-e-meters.csv
  - https://github.com/reneklootwijk/node-dsmr/tree/master
*/
void addWebDataP1(char* p1) {
  char keys[9][10] = {
    "1-3:0.2.8", // DMSR version -> 1-3:0.2.8(50)
    "0-0:1.0.0", // Timestamp    -> 0-0:1.0.0(241221224725W)
    "1-0:1.8.1", // Total consumption tarrif 1 -> 1-0:1.8.1(007812.965*kWh)
    "1-0:1.8.2", // Total consumption tarrif 2 -> 1-0:1.8.2(004695.310*kWh)
    "1-0:2.8.1", // Total production tarrif 1 -> 1-0:2.8.1(002313.919*kWh)
    "1-0:2.8.2", // Total production tarrif 2 -> 1-0:2.8.2(005836.025*kWh)
    "0-0:96.14", // Actual tarrif -> 0-0:96.14.0(0001)
    "1-0:1.7.0", // Actual consumption -> 1-0:1.7.0(00.670*kW)
    "1-0:2.7.0", // Actual production -> 1-0:2.7.0(00.000*kW)
  };

  if ( webDataPointer == WEBSERVERDATALENGTH ) { // shift the values to the left
    for ( uint16_t i=0; i < WEBSERVERDATALENGTH - 1; i++ ) {
      dataSampleTime[i] = dataSampleTime[i+1];
      dataActualPowerConsumption[i] = dataActualPowerConsumption[i+1];
      dataActualPowerProduction[i] = dataActualPowerProduction[i+1];
      dataEnergyConsumption1[i] = dataEnergyConsumption1[i+1];
      dataEnergyConsumption2[i] = dataEnergyConsumption2[i+1];
      dataEnergyProduction1[i] = dataEnergyProduction1[i+1];
      dataEnergyProduction2[i] = dataEnergyProduction2[i+1];
    }
    webDataPointer = WEBSERVERDATALENGTH - 1; // Set pointer to last element
  }

  dataSampleTime[webDataPointer] = timeSyncUnix();
  bool found;
  size_t p1_length = strlen(p1);
  if ( p1_length < 24 ) { // V2.0: ignore incomplete telegrams
    smLog(SM_LOG_WARNING, "Incomplete P1 telegram ignored (%u bytes)", (unsigned) p1_length);
    return;
  }
  for ( uint16_t i=0; i < p1_length - 24; i++ ) { // Process the datagram
    for (uint8_t k=0; k < 9; k++ ) {
      found = true;
      for ( uint8_t j=0; j < 9; j++ ) { // Search for key
        if ( p1[i+j] != keys[k][j] ) {
          found = false;
          break;
        }
      }
      if ( found ) { // found the key
        char temp[20] = "";
        switch (k) {
          case 0:
            strncpy(DSMRVersion, (const char*) p1+i+9+1, 2); // copy version
            break;
          case 1:
            strncpy(DSMRTimestamp, (const char*) p1+i+9+1, 13); // copy timestamp
            break;
          case 2:
            strncpy(temp, (const char*) p1+i+9+1, 10); // copy consumption tarrif 1
            dataEnergyConsumption1[webDataPointer] = atof(temp);
            break;
          case 3:
            strncpy(temp, (const char*) p1+i+9+1, 10); // copy consumption tarrif 2
            dataEnergyConsumption2[webDataPointer] = atof(temp);
            break;
          case 4:
            strncpy(temp, (const char*) p1+i+9+1, 10); // copy production tarrif 1
            dataEnergyProduction1[webDataPointer] = atof(temp);
            break;
          case 5:
            strncpy(temp, (const char*) p1+i+9+1, 10); // copy production tarrif 2
            dataEnergyProduction2[webDataPointer] = atof(temp);
            break;
          case 6:
            strncpy(temp, (const char*) p1+i+9+3, 4); // actual tarrif
            break;
          case 7:
            strncpy(temp, (const char*) p1+i+9+1, 6); // actual consumption
            dataActualPowerConsumption[webDataPointer] = atof(temp);
            break;
          case 8:
            strncpy(temp, (const char*) p1+i+9+1, 6); // actual production
            dataActualPowerProduction[webDataPointer] = atof(temp);
            break;
        }
      }
    }
  }
  webDataPointer++;
}

/******************************************************************
*
* Event log section
*
******************************************************************/

/******************************************************************/
static void smLogAdd(ENUM_SM_LOG_LEVEL level, ENUM_SM_LOG_REMOTE remote, const char *format, va_list args)
{
  SM_LOG_ENTRY_STRUCT *entry = &smLogEntries[smLogHead];
  entry->uptime_ms = millis();
  entry->unix_time = timeSynced() ? timeSyncUnix() : 0;
  entry->level = level;
  entry->remote = remote;
  logVFormat(entry->message, SM_LOG_MESSAGE_SIZE, format, args);
  remoteLogExtractSsid(entry->message, &entry->ssid_start, &entry->ssid_len);

  smLogHead = ( smLogHead + 1 ) % SM_LOG_SIZE;
  smLogTotal++;

  Serial.printf("[%10lu] %-7s %s\n", (unsigned long) entry->uptime_ms, smLogLevelNames[level], entry->message);
}

void smLog(ENUM_SM_LOG_LEVEL level, const char *format, ...)
/*
short:      Add an event to the ring buffer and print it on the USB serial output
inputs:     level, printf format and arguments
outputs:
notes:      Messages longer than SM_LOG_MESSAGE_SIZE - 1 characters are cut off and end in "...". Published to MQTT by
            remoteLogLoop() when the level is high enough (#82); smLogLocal() and smLogAlways() are the variants.
            Never log a secret (password, token, WiFi password) in any of them.
Version :   V2.0
*******************************************************************/
{
  va_list args;
  va_start(args, format);
  smLogAdd(level, SM_LOG_REMOTE_LEVEL, format, args);
  va_end(args);
}

void smLogLocal(ENUM_SM_LOG_LEVEL level, const char *format, ...)
{
  va_list args;
  va_start(args, format);
  smLogAdd(level, SM_LOG_LOCAL_ONLY, format, args);
  va_end(args);
}

void smLogSsid(ENUM_SM_LOG_LEVEL level, const char *format, ...)
{
  va_list args;
  va_start(args, format);
  smLogAdd(level, SM_LOG_REMOTE_LEVEL, format, args);
  va_end(args);
}

void smLogAlways(ENUM_SM_LOG_LEVEL level, const char *format, ...)
{
  va_list args;
  va_start(args, format);
  smLogAdd(level, SM_LOG_REMOTE_ALWAYS, format, args);
  va_end(args);
}

void remoteLogLoop()
/*
short:      Publish new events of the ring buffer on the data topic as {"log":{...}} (#82)
inputs:
outputs:
notes:      Called from loop(). Non-blocking: QoS 0, rate limited, never right after a data message, nothing
            while MQTT is not connected (those events stay in the RAM ring only) and nothing is logged about
            a failing log publication (no feedback loop). Events that were overwritten in the ring are lost.
Version :   V2.5
*******************************************************************/
{
  if( !mqttConnected || mqttClient == NULL || smLogPublished == smLogTotal ) return;
  if( smLogTotal - smLogPublished > SM_LOG_SIZE ) smLogPublished = smLogTotal - SM_LOG_SIZE;
  uint32_t now = millis();
  if( mqttLastPublishMs != 0 && now - mqttLastPublishMs < REMOTE_LOG_DATA_GRACE_MS ) return;
  if( !heavyGate.allow(now) ) return; // Not during or right after a handshake or update check (#127, #130)

  while( smLogPublished != smLogTotal ) {
    const SM_LOG_ENTRY_STRUCT *entry = &smLogEntries[smLogPublished % SM_LOG_SIZE];
    bool wanted = entry->remote == SM_LOG_REMOTE_ALWAYS ||
                  ( entry->remote == SM_LOG_REMOTE_LEVEL && entry->level >= app_config.log_level );
    if( !wanted ) {
      smLogPublished++;
      continue;
    }
    if( !remoteLogLimiter.allow(now) ) return; // Try again later; the entry stays pending
    remoteLogRememberOwn(WiFi.localIP().toString().c_str());
    remoteLogRememberOwn(WiFi.gatewayIP().toString().c_str());
    char payload[REMOTE_LOG_PAYLOAD_MAX];
    char redacted[SM_LOG_MESSAGE_SIZE + 16];
    remoteLogRedactSsid(entry->message, entry->ssid_start, entry->ssid_len, redacted, sizeof(redacted));
    size_t length = remoteLogBuildPayload(payload, sizeof(payload), app_config.mqtt_id, entry->level, redacted,
                                          entry->uptime_ms, entry->unix_time, FW_VERSION);
    if( length > 0 ) {
      esp_mqtt_client_enqueue(mqttClient, mqtt_topic, payload, length, 0, 0, true);
    }
    smLogPublished++;
    return; // One message per pass of loop()
  }
}

/******************************************************************/
void otaLogBridge(int level, const char *message)
{
  smLog((ENUM_SM_LOG_LEVEL) level, "%s", message);
}

static const char *resetReasonName(esp_reset_reason_t reason)
{
  switch( reason ) {
    case ESP_RST_POWERON:    return "power-on";
    case ESP_RST_EXT:        return "external pin";
    case ESP_RST_SW:         return "software restart";
    case ESP_RST_PANIC:      return "crash (panic)";
    case ESP_RST_INT_WDT:    return "interrupt watchdog";
    case ESP_RST_TASK_WDT:   return "task watchdog";
    case ESP_RST_WDT:        return "other watchdog";
    case ESP_RST_DEEPSLEEP:  return "deep sleep";
    case ESP_RST_BROWNOUT:   return "brown-out";
    case ESP_RST_USB:        return "USB";
    case ESP_RST_JTAG:       return "JTAG";
    case ESP_RST_EFUSE:      return "eFuse error";
    case ESP_RST_PWR_GLITCH: return "power glitch";
    case ESP_RST_CPU_LOCKUP: return "CPU lock-up";
    default:                 return "unknown";
  }
}

/******************************************************************/
void logResetReason()
/*
short:      Log the start-up and the reason of the last reset
inputs:
outputs:
notes:      A brown-out points to a supply problem: P1 current limit, buffer capacitor or
            a weak USB adapter (hardware design v3).
Version :   V2.0
*******************************************************************/
{
  esp_reset_reason_t reason = esp_reset_reason();
  switch( reason ) {
    case ESP_RST_BROWNOUT:
      smLogAlways(SM_LOG_WARNING, "Start-up after a brown-out reset (supply voltage too low)");
      break;
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      smLogAlways(SM_LOG_ERROR, "Start-up after a crash or watchdog reset (reason %d, %s)", (int) reason,
            resetReasonName(reason));
      break;
    default:
      smLogAlways(SM_LOG_INFO, "Start-up, firmware %s, reset reason %d (%s)", FW_VERSION, (int) reason,
            resetReasonName(reason));
      break;
  }
}


