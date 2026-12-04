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

// Web interface: optional password, sessions, validation (V2.4)
#include "WebAuth.h"
#include "WebLogic.h"
#include "WifiChange.h"

// Failover between two MQTT servers (#12)
#include "MqttFailover.h"
#include "WebUi.h"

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
#define SM_LOG_SIZE         40
#define SM_LOG_MESSAGE_SIZE 96
typedef enum { SM_LOG_DEBUG, SM_LOG_INFO, SM_LOG_WARNING, SM_LOG_ERROR } ENUM_SM_LOG_LEVEL;
const char *smLogLevelNames[] = { "debug", "info", "warning", "error" };
typedef struct {
   uint32_t uptime_ms;
   ENUM_SM_LOG_LEVEL level;
   char message[SM_LOG_MESSAGE_SIZE];
} SM_LOG_ENTRY_STRUCT;
SM_LOG_ENTRY_STRUCT smLogEntries[SM_LOG_SIZE];
uint16_t smLogHead = 0;  // Next write position in the ring buffer
uint32_t smLogTotal = 0; // Number of events since start-up (entries beyond SM_LOG_SIZE are dropped)
void smLog(ENUM_SM_LOG_LEVEL level, const char *format, ...);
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
   char     p1_baudrate[P1_BAUDRATE_LENGTH];
   uint16_t tcp_port;  // Key TCP_PORT of the config file, missing = TCP_PORT_DEFAULT
} APP_CONFIG_STRUCT;

APP_CONFIG_STRUCT app_config;

// Datagram P1 buffer
#define P1_MAX_DATAGRAM_SIZE 2048
char p1_buf[P1_MAX_DATAGRAM_SIZE]; // Complete P1 telegram
char *p1;
uint32_t p1_time = 0; // Unix time (UTC, s) at which p1_buf was received, 0 = time not synchronised

// ESP-IDF MQTT client. Its in and out buffers must hold the JSON payload: the telegram plus the
// escaping of the line endings (\r\n) can take up to twice P1_MAX_DATAGRAM_SIZE.
#define MQTT_CLIENT_BUFFER_SIZE (2 * P1_MAX_DATAGRAM_SIZE + 256)
esp_mqtt_client_handle_t mqttClient = NULL;
MqttFailover mqttFailover; // Which server the client uses, fed from loop() and mqtt_heartbeat()
// Status led while initialising (see initBlinkBegin())
#define INIT_BLINK_MAX_MS 120000UL
static bool initBlinkActive = false, initBlinkOn = false;
static uint32_t initBlinkStartMs = 0, initBlinkWrittenMs = 0;
void initBlinkBegin();
void initBlinkUpdate();

// DNS servers: default 8.8.8.8 and 1.1.1.1 instead of the ones from DHCP, because the router resolver was
// slow or failing in the first minutes after start-up (NTP and MQTT could not resolve/connect). Changeable
// on the settings page (NVS namespace "net"); both empty = use the DHCP ones. Local host names are not
// resolved by public DNS servers (mDNS is not affected).
#define DNS_DEFAULT_PRIMARY   "8.8.8.8"
#define DNS_DEFAULT_SECONDARY "1.1.1.1"
static char dnsPrimary[16] = DNS_DEFAULT_PRIMARY;
static char dnsSecondary[16] = DNS_DEFAULT_SECONDARY;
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
volatile bool mqttErrorSeen = false;   // An MQTT error happened since start-up (for /api/status)
volatile uint32_t mqttLastPublishMs = 0; // millis() of the last queued publish, 0 = none yet

// TCP/IP server to implement the P1 datagram provider variables
WiFiServer tcpServer; // TCP/IP server, started in setup() on app_config.tcp_port
WiFiClient tcpServerClient[TCP_DATA_SERVER_MAX_CLIENTS]; // TCP/IP connected clients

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
void handleApiTimeSync(); // Handle POST /api/time/sync (manual time sync)
void handleApiP1Scan(); // Handle POST /api/p1/scan (search for a meter: try the DSMR baud rates)
void webApiBegin(); // Register the /api/ routes (web section below)

// Varibles to store the P1 data that is provided to the webpage
char DSMRVersion[5] = "-";
char DSMRTimestamp[14] = "-";
uint32_t dataSampleTime[WEBSERVERDATALENGTH];           // Unix time of each sample, 0 = clock not synchronised
WebQuarterHistory quarterHistory;                       // Delivery and return delivery per quarter of an hour
uint32_t quarterLastConsWh = 0, quarterLastProdWh = 0;  // Meter totals (tariff 1 + 2) of the last telegram
bool quarterTotalsValid = false;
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
void mqtt_post(void);

void mqtt_init(uint8_t server);
const char *mqtt_role(uint8_t server);
const char *mqtt_server_host(uint8_t server);
const char *mqtt_server_port(uint8_t server);
void validateSecondaryMqtt(void);
void mqtt_failover_update(void);
bool mqtt_secondary_configured(void);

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
    strcpy(app_config.p1_baudrate, "115200");
    app_config.tcp_port = TCP_PORT_DEFAULT;
    writeAppConfig(&app_config);
  }

  wifiManager.setMinimumSignalQuality(20);
  wifiManager.setTimeout(300);
  wifiManager.setSaveConfigCallback(saveConfigCallback);
  shouldSaveConfig = false;

  // Adds some parameters to the default webpage
  WiFiManagerParameter wmp_text("<br/>MQTT setting:</br>");
  wifiManager.addParameter(&wmp_text);
  WiFiManagerParameter custom_mqtt_username("mqtt_username", "Username", app_config.mqtt_username, MQTT_USERNAME_LENGTH);
  WiFiManagerParameter custom_mqtt_password("mqtt_password", "Password", app_config.mqtt_password, MQTT_PASSWORD_LENGTH);
  WiFiManagerParameter custom_mqtt_remote_host("mqtt_remote_host", "Host", app_config.mqtt_remote_host, MQTT_REMOTE_HOST_LENGTH);
  WiFiManagerParameter custom_mqtt_remote_port("mqtt_remote_port", "Port", app_config.mqtt_remote_port, MQTT_REMOTE_PORT_LENGTH);
  WiFiManagerParameter wmp_text2("<br/>Secondary MQTT server (optional):</br>");
  WiFiManagerParameter custom_mqtt2_username("mqtt2_username", "Username", app_config.mqtt2_username, MQTT_USERNAME_LENGTH);
  WiFiManagerParameter custom_mqtt2_password("mqtt2_password", "Password", app_config.mqtt2_password, MQTT_PASSWORD_LENGTH);
  WiFiManagerParameter custom_mqtt2_remote_host("mqtt2_remote_host", "Host", app_config.mqtt2_remote_host, MQTT_REMOTE_HOST_LENGTH);
  WiFiManagerParameter custom_mqtt2_remote_port("mqtt2_remote_port", "Port", app_config.mqtt2_remote_port, MQTT_REMOTE_PORT_LENGTH);
  WiFiManagerParameter custom_p1_baudrate("p1_baudrate", "Baudrate", app_config.p1_baudrate, P1_BAUDRATE_LENGTH);

  wifiManager.addParameter(&custom_mqtt_username);
  wifiManager.addParameter(&custom_mqtt_password);
  wifiManager.addParameter(&custom_mqtt_remote_host);
  wifiManager.addParameter(&custom_mqtt_remote_port);
  wifiManager.addParameter(&wmp_text2);
  wifiManager.addParameter(&custom_mqtt2_username);
  wifiManager.addParameter(&custom_mqtt2_password);
  wifiManager.addParameter(&custom_mqtt2_remote_host);
  wifiManager.addParameter(&custom_mqtt2_remote_port);
  wifiManager.addParameter(&custom_p1_baudrate);

  // Automatic updates (V2.2), stored by otaSaveSettings() in the NVS namespace "ota"
  WiFiManagerParameter wmp_ota_text("<br/>Firmware updates:</br>");
  wifiManager.addParameter(&wmp_ota_text);
  WiFiManagerParameter custom_ota_enabled("ota_enabled", "Automatic updates (on or off)", otaEnabled() ? "on" : "off", 4,
                                          "pattern=\"on|off\"");
  WiFiManagerParameter custom_ota_channel("ota_channel", "Update channel: stable or beta", otaChannel(), 12,
                                          "pattern=\"stable|beta|prerelease\"");
  wifiManager.addParameter(&custom_ota_enabled);
  wifiManager.addParameter(&custom_ota_channel);

  // Add the unit ID to the webpage
  char fd_str[128]="<p>Your EMON ID: <b>";
  strcat(fd_str, app_config.mqtt_id);
  strcat(fd_str, "</b> Make a SCREENSHOT - you will need this info later!</p>");
  WiFiManagerParameter mqqt_topic_text(fd_str);
  wifiManager.addParameter(&mqqt_topic_text);

  // No 802.11b rates, also while connecting and for the configuration portal (see below)
  WiFi.onEvent([](arduino_event_id_t event, arduino_event_info_t info) {
    if( event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED ) wifiLastReason = info.wifi_sta_disconnected.reason;
  });
  WiFi.mode(WIFI_STA);
  esp_wifi_config_11b_rate(WIFI_IF_STA, true);
  wifiManager.setAPCallback(configPortalStarted);
  // A failed connection is retried before the portal opens (a router may still hold the old association
  // after a restart, for instance after an update)
  wifiManager.setConnectRetries(3);
  wifiManager.setConnectTimeout(20);

  // Diagnostics: are the stored WiFi credentials and the configuration there?
  bool storedWifi = wifiHasStoredCredentials();
  esp_err_t nvsState = nvs_flash_init(); // Already initialised by the core: ESP_OK
  smLog(SM_LOG_INFO, "Start-up: NVS %s, stored WiFi %s (%s), configuration file %s",
        nvsState == ESP_OK ? "ok" : esp_err_to_name(nvsState), storedWifi ? "yes" : "no",
        storedWifi ? WiFi.SSID().c_str() : "-", configFileRead ? "read" : "not found, defaults used");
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
  WiFi.setTxPower(WIFI_POWER_19_5dBm); // Back to the default after the configuration portal
  esp_wifi_config_11b_rate(WIFI_IF_STA, true);
  smLog(SM_LOG_INFO, "WiFi connected to %s, IP %s, RSSI %d dBm", WiFi.SSID().c_str(),
        WiFi.localIP().toString().c_str(), WiFi.RSSI());

  // Start-up order: DNS works, then the clock is set over NTP, and only then the rest (update check,
  // MQTT, web server). At most 10 s for DNS plus 3 x 5 s for NTP; without answers the kit starts
  // anyway and keeps trying in the background (timeSyncLoop()).
  loadDnsSettings();
  applyFixedDns(true);
  initBlinkBegin();
  timeSyncSetWaitHook(initBlinkUpdate);
  timeSyncBegin(otaLogBridge);
  timeSyncStartup(10000, 5000);

  //
  // Update config if needed
  //
  if(shouldSaveConfig) {
    strlcpy(app_config.mqtt_username, custom_mqtt_username.getValue(), MQTT_USERNAME_LENGTH);
    strlcpy(app_config.mqtt_password, custom_mqtt_password.getValue(), MQTT_PASSWORD_LENGTH);
    strlcpy(app_config.mqtt_remote_host, custom_mqtt_remote_host.getValue(), MQTT_REMOTE_HOST_LENGTH);
    strlcpy(app_config.mqtt_remote_port, custom_mqtt_remote_port.getValue(), MQTT_REMOTE_PORT_LENGTH);
    strlcpy(app_config.mqtt2_username, custom_mqtt2_username.getValue(), MQTT_USERNAME_LENGTH);
    strlcpy(app_config.mqtt2_password, custom_mqtt2_password.getValue(), MQTT_PASSWORD_LENGTH);
    strlcpy(app_config.mqtt2_remote_host, custom_mqtt2_remote_host.getValue(), MQTT_REMOTE_HOST_LENGTH);
    strlcpy(app_config.mqtt2_remote_port, custom_mqtt2_remote_port.getValue(), MQTT_REMOTE_PORT_LENGTH);
    validateSecondaryMqtt();
    strlcpy(app_config.p1_baudrate, custom_p1_baudrate.getValue(), P1_BAUDRATE_LENGTH);
    if( !writeAppConfig(&app_config) ) {
      smLog(SM_LOG_ERROR, "Could not save the configuration");
    }
    otaSaveSettings(strcmp(custom_ota_enabled.getValue(), "off") != 0, custom_ota_channel.getValue());
  }

  // Update check before MQTT starts (hard 5 s budget, nothing at all when auto-update is off)
  otaBootCheck();

  mqttFailover.init(mqtt_secondary_configured(), millis());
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
  if( mqtt_secondary_configured() ) {
    Serial.printf("\tmqtt2_username  : %s\n", app_config.mqtt2_username);
    Serial.printf("\tmqtt2_remote_host: %s\n", app_config.mqtt2_remote_host);
    Serial.printf("\tmqtt2_remote_port: %s\n", app_config.mqtt2_remote_port);
  } else {
    Serial.printf("\tmqtt2 (secondary): none\n");
  }
  Serial.printf("\tIP address      : %s\n", WiFi.localIP().toString().c_str());

  Serial.printf("DSMR settings\n");
  Serial.printf("\tP1 Baudrate     : %s baud\n", app_config.p1_baudrate);

  // Setup mDNS Service
  if ( MDNS.begin("diy_smartmeter") ) {
    MDNS.addService("http", "tcp", 80);     // Webserver
    MDNS.addService("p1data", "tcp", app_config.tcp_port); // TCP/IP P1 data provider server
    Serial.printf("mDNS\n");
    Serial.printf("\tmDNS URL        : %s\n", "diy_smartmeter.local");
    Serial.printf("\tWeb server      : %s\n", "diy_smartmeter.local:80");
    Serial.printf("\tData server     : diy_smartmeter.local:%u\n", (unsigned) app_config.tcp_port);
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
    if( WiFi.status() == WL_CONNECTED ) applyFixedDns(false);
  }

  // Factory reset: button held for FACTORY_RESET_HOLD_MS
  checkFactoryReset();

  // WiFi change from the web interface (non-blocking)
  wifiChangeLoop();

  // NTP sync, paused while an OTA download runs (state checked once per second)
  static uint32_t otaCheckedMs = 0;
  static bool otaDownloading = false;
  if( millis() - otaCheckedMs >= 1000 ) {
    otaCheckedMs = millis();
    otaDownloading = ( otaStatusJson().indexOf("downloading") >= 0 );
  }
  timeSyncLoop(otaDownloading);

  // Log WiFi loss and recovery (the ESP32 reconnects by itself)
  bool wifiConnected = ( WiFi.status() == WL_CONNECTED );
  if( wifiChangeActive() ) {
    wifiWasConnected = wifiConnected; // The change logs its own result
  } else if( wifiConnected != wifiWasConnected ) {
    if( wifiConnected ) {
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

    // Handle HTTP web server (mDNS runs in its own task on the ESP32)
    server.handleClient(); // Listen for HTTP requests from clients

    // Handle the TCP data server clients
    uint8_t i = 0;
    bool foundOpenWiFiClient = false;
    WiFiClient client = tcpServer.accept();
    if (client) { // we have a new client
      while ( !foundOpenWiFiClient && i < TCP_DATA_SERVER_MAX_CLIENTS ) {
        if ( !tcpServerClient[i].connected() ) {
          tcpServerClient[i] = client;
          tcpServerClient[i].setNoDelay(true);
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
    if( p1ScanActive ) p1ScanFound();
    webParseMeterIdent(p1_buf, p1MeterCode, p1MeterModel);
    otaNotifyTelegram();
    p1_time = timeSyncUnix();
    quarterTotalsValid = webParseP1Totals(p1_buf, &quarterLastConsWh, &quarterLastProdWh);
    if( quarterTotalsValid ) webQhUpdate(&quarterHistory, p1_time, quarterLastConsWh, quarterLastProdWh);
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

  // Warn once when the meter stops sending
  if( !p1Silent && millis() - p1LastTelegramMs > P1_SILENCE_WARNING_MS ) {
    smLog(SM_LOG_WARNING, "No P1 telegram for %d s (cable, baudrate %s?)", P1_SILENCE_WARNING_MS / 1000, app_config.p1_baudrate);
    p1Silent = true;
  }

  // Over-the-air update, in small steps. Only starts or reboots with no publish in flight and
  // no partial P1 telegram in the buffer.
  otaStep(mqttConnected, mqttClient != NULL && esp_mqtt_client_get_outbox_size(mqttClient) > 0,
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
        mqttErrorSeen = true;
        mqttEventFlags |= MQTT_EV_ERROR;
      }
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

  const char *role = mqtt_role(mqttFailover.activeServer());
  const char *host = mqtt_server_host(mqttFailover.activeServer());
  const char *port = mqtt_server_port(mqttFailover.activeServer());
  uint32_t now = millis();

  if( flags & MQTT_EV_ERROR ) {
    mqttFailover.onError(mqttErrorCode);
    smLog(SM_LOG_ERROR, "MQTT %s %s:%s error type %d, code %d, retry in %d s", role, host, port,
          mqttErrorType, mqttErrorCode, (int) (mqttFailover.reconnectTimeoutMs() / 1000));
  }
  if( flags & MQTT_EV_DISCONNECTED ) {
    mqttFailover.onDisconnected(now);
    smLog(SM_LOG_WARNING, "MQTT disconnected from %s %s:%s", role, host, port);
    smartLedFlash(RED); // Added to see when MQTT is not connected (#26)
  }
  if( flags & MQTT_EV_CONNECTED ) {
    bool probe = mqttFailover.isProbing();
    mqttFailover.onConnected(now);
    if( probe ) {
      smLog(SM_LOG_INFO, "MQTT primary reachable again, switching back");
    }
    smLog(SM_LOG_INFO, "MQTT connected to %s %s:%s", role, host, port);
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

/******************************************************************/
void validateSecondaryMqtt(void)
/*
short:      Check the secondary server of app_config (portal input); an invalid or identical one is cleared
inputs:
outputs:
notes:      An empty host means no secondary. The log never contains the values (password).
Version :   V2.5
*******************************************************************/
{
  if( app_config.mqtt2_remote_host[0] != '\0' ) {
    char *end = NULL;
    long port = strtol(app_config.mqtt2_remote_port, &end, 10);
    long port1 = atol(app_config.mqtt_remote_port);
    const char *problem = NULL;
    if( !webValidMqttHost(app_config.mqtt2_remote_host) ) {
      problem = "invalid host";
    } else if( end == app_config.mqtt2_remote_port || *end != '\0' || !webValidMqttPort(port) ) {
      problem = "invalid port";
    } else if( !webValidMqttUser(app_config.mqtt2_username) ) {
      problem = "invalid user";
    } else if( !webValidMqttPassword(app_config.mqtt2_password) ) {
      problem = "invalid password";
    } else if( !webMqttServersDistinct(app_config.mqtt_remote_host, port1, app_config.mqtt2_remote_host, port) ) {
      problem = "same as the primary server";
    }
    if( problem == NULL ) {
      return;
    }
    smLog(SM_LOG_WARNING, "Secondary MQTT server dropped: %s", problem);
  }
  app_config.mqtt2_username[0] = '\0';
  app_config.mqtt2_password[0] = '\0';
  app_config.mqtt2_remote_host[0] = '\0';
  app_config.mqtt2_remote_port[0] = '\0';
}

/******************************************************************/
void mqtt_failover_update(void)
/*
short:      Let the failover state machine decide and switch the client to the other server
inputs:
outputs:
notes:      Called from loop(); one log entry per switch with the reason
Version :   V2.5
*******************************************************************/
{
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
  mqtt_init(to);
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
*******************************************************************/
{
  if( mqttClient != NULL ) {
    esp_mqtt_client_stop(mqttClient);
    esp_mqtt_client_destroy(mqttClient);
    mqttClient = NULL;
  }
  mqttConnected = false;
  mqttEventFlags = 0;

  esp_mqtt_client_config_t cfg = {};
  bool second = ( server == 1 );
  cfg.broker.address.hostname = second ? app_config.mqtt2_remote_host : app_config.mqtt_remote_host;
  cfg.broker.address.port = atoi(second ? app_config.mqtt2_remote_port : app_config.mqtt_remote_port);
  cfg.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
  cfg.credentials.username = second ? app_config.mqtt2_username : app_config.mqtt_username;
  cfg.credentials.client_id = app_config.mqtt_id;
  cfg.credentials.authentication.password = second ? app_config.mqtt2_password : app_config.mqtt_password;
  cfg.session.disable_clean_session = 0;
  if( mqtt_secondary_configured() ) {
    cfg.network.timeout_ms = mqttFailover.networkTimeoutMs(); // Short connect timeout only with a secondary; one server stays as before
  }
  cfg.network.reconnect_timeout_ms = mqttFailover.reconnectTimeoutMs();
  cfg.buffer.size = MQTT_CLIENT_BUFFER_SIZE;
  cfg.buffer.out_size = MQTT_CLIENT_BUFFER_SIZE;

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

  deleteAppConfig(); // Delete config file if exists

  JsonDocument doc;
  doc["MQTT_USERNAME"] = app_config->mqtt_username;
  doc["MQTT_PASSWORD"] = app_config->mqtt_password;
  doc["MQTT_HOST"] = app_config->mqtt_remote_host;
  doc["MQTT_PORT"] = app_config->mqtt_remote_port;
  doc["MQTT2_USERNAME"] = app_config->mqtt2_username;
  doc["MQTT2_PASSWORD"] = app_config->mqtt2_password;
  doc["MQTT2_HOST"] = app_config->mqtt2_remote_host;
  doc["MQTT2_PORT"] = app_config->mqtt2_remote_port;
  doc["P1_BAUDRATE"]= app_config->p1_baudrate;
  doc["TCP_PORT"] = app_config->tcp_port;

  File configFile = LittleFS.open("/config.json","w");
  if( configFile ) {
     serializeJson(doc, configFile);
     configFile.close();
     retval = true;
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
  p1_uart_begin_baud(atol(app_config.p1_baudrate));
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
void applyFixedDns(bool logIt)
/*
short:      Use the configured DNS servers (default 8.8.8.8 and 1.1.1.1)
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

    // Construct json object and publish: {"datagram":{"signature":"...","timestamp":1767225600,"p1":"..."}}
    // V2.0: the unused s0/s1 stubs of V1.x are gone; add attributes when they are needed.
    // V2.1: timestamp (Unix time of the telegram) only when the time was synchronised.
    JsonDocument doc;
    JsonObject root = doc.to<JsonObject>();

    JsonObject datagram = root["datagram"].to<JsonObject>();
    datagram["signature"] = app_config.mqtt_id;
    if( p1_time != 0 ) {
      datagram["timestamp"] = p1_time;
    }
    datagram["p1"] = p1_buf;

    String payload = "";
    serializeJson(doc, payload);
    // QoS 1 for timed messages, QoS 0 otherwise. Enqueue does not block; nothing is queued
    // while disconnected, so no stale QoS 1 messages pile up in memory.
    int qos = ( p1_time != 0 ) ? 1 : 0;
    bool published = false;
    if( !mqttConnected ) {
      smLog(SM_LOG_ERROR, "MQTT publish failed (%u bytes, not connected)", (unsigned) payload.length());
    } else if( esp_mqtt_client_enqueue(mqttClient, mqtt_topic, payload.c_str(), payload.length(), qos, 0, true) < 0 ) {
      smLog(SM_LOG_ERROR, "MQTT enqueue failed (%u bytes, qos %d, connected %d)", (unsigned) payload.length(), qos, (int) mqttConnected);
    } else {
      published = true;
    }
    mqttFailover.onPublishResult(published);

    if( mqttConnected ) {
      mqttLastPublishMs = millis() | 1; // never 0 once published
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
  server.send_P(200, "text/html", WEB_UI_HTML);
}

/******************************************************************/
void appendSeries(String &json, const char *name, float *data) {
  json = json + "\"" + name + "\":[";
  for ( uint16_t i=0; i < webDataPointer; i++ ) {
    if ( i > 0 ) json = json + ",";
    json = json + data[i];
  }
  json = json + "],";
}

/******************************************************************/
void handleDataApi() {
  // V2.0: also valid JSON when no data point has been stored yet
  String dataJson = "{";
  appendSeries(dataJson, "power_consumption", dataActualPowerConsumption);
  appendSeries(dataJson, "power_production", dataActualPowerProduction);
  appendSeries(dataJson, "energy_consumption1", dataEnergyConsumption1);
  appendSeries(dataJson, "energy_consumption2", dataEnergyConsumption2);
  appendSeries(dataJson, "energy_production1", dataEnergyProduction1);
  appendSeries(dataJson, "energy_production2", dataEnergyProduction2);
  // Time of each sample (unix, 0 = not known) for the time axis of the power chart
  dataJson = dataJson + "\"sample_unix\":[";
  for ( uint16_t i=0; i < webDataPointer; i++ ) {
    if ( i > 0 ) dataJson = dataJson + ",";
    dataJson = dataJson + dataSampleTime[i];
  }
  dataJson = dataJson + "],";
  // Delivery and return delivery per quarter in kWh (null = unknown); the last value is the running quarter
  if ( quarterHistory.started ) {
    dataJson = dataJson + "\"quarters\":{\"start\":" + (quarterHistory.first * 900UL) + ",\"delivery\":[";
    for ( int pass = 0; pass < 2; pass++ ) {
      const int32_t *bars = pass == 0 ? quarterHistory.cons : quarterHistory.prod;
      for ( uint32_t i=0; i <= quarterHistory.count; i++ ) {
        int32_t wh = i < quarterHistory.count ? bars[i]
                   : ( quarterTotalsValid ? webQhRunning(&quarterHistory, pass == 0 ? quarterLastConsWh : quarterLastProdWh, pass == 1) : WEB_QH_GAP );
        if ( i > 0 ) dataJson = dataJson + ",";
        if ( wh == WEB_QH_GAP ) dataJson = dataJson + "null"; else dataJson = dataJson + String(wh / 1000.0f, 3);
      }
      if ( pass == 0 ) dataJson = dataJson + "],\"return_delivery\":[";
    }
    dataJson = dataJson + "]},";
  }
  dataJson = dataJson + "\"DSMRVersion\":\"" + DSMRVersion +
             "\",\"DSMRTimestamp\":\"" + DSMRTimestamp +
             "\",\"firmware_version\":\"" + FW_VERSION +
             "\",\"ota\":" + otaStatusJson() + ",\"time_synced\":" + ( timeSynced() ? "true" : "false" );
  char iso[32];
  if( timeSyncLocalIso(iso, sizeof(iso)) ) {
    dataJson = dataJson + ",\"timestamp\":\"" + iso + "\",\"unix\":" + timeSyncUnix();
  }
  dataJson = dataJson + ",\"time\":" + timeSyncJson() + "}";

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

  JsonObject wifi = doc["wifi"].to<JsonObject>();
  wifi["connected"] = ( WiFi.status() == WL_CONNECTED );
  wifi["ssid"] = WiFi.SSID();
  wifi["rssi"] = WiFi.RSSI();
  wifi["ip"] = WiFi.localIP().toString();

  JsonObject mqtt = doc["mqtt"].to<JsonObject>();
  uint8_t activeServer = mqttFailover.activeServer();
  mqtt["connected"] = (bool) mqttConnected;
  mqtt["host"] = mqtt_server_host(activeServer);
  mqtt["port"] = atoi(mqtt_server_port(activeServer));
  mqtt["active"] = mqtt_role(activeServer);
  JsonArray servers = mqtt["servers"].to<JsonArray>();
  for( uint8_t i = 0; i < 2; i++ ) {
    JsonObject srv = servers.add<JsonObject>();
    srv["role"] = mqtt_role(i);
    srv["host"] = mqtt_server_host(i);
    srv["port"] = atoi(mqtt_server_port(i));
    MqttServerState st = mqttFailover.serverState(i);
    srv["state"] = st == MQTTF_CONNECTED ? "connected" : st == MQTTF_CONNECTING ? "connecting" : st == MQTTF_FAILED ? "failed"
                 : st == MQTTF_STANDBY ? "standby" : "not configured";
    if( i == activeServer && mqttErrorSeen ) {
      srv["lastError"] = String("type ") + mqttErrorType + ", code " + mqttErrorCode;
    } else {
      srv["lastError"] = nullptr;
    }
  }
  uint32_t published = mqttLastPublishMs;
  if( published != 0 ) {
    mqtt["last_publish_s"] = ( millis() - published ) / 1000;
  } else {
    mqtt["last_publish_s"] = nullptr;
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
  p1Status["baud"] = atol(app_config.p1_baudrate);
  p1Status["telegrams"] = p1TelegramCount;
  p1Status["connected"] = webP1MeterConnected(p1TelegramSeen, millis() - p1LastTelegramMs, P1_SILENCE_WARNING_MS);
  JsonObject scan = p1Status["scan"].to<JsonObject>();
  scan["active"] = p1ScanActive;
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
  for( uint8_t i = 0; i < TCP_DATA_SERVER_MAX_CLIENTS; i++ ) {
    if( tcpServerClient[i].connected() ) {
      clients++;
      tcpList.add(tcpServerClient[i].remoteIP().toString());
    }
  }
  tcp["port"] = app_config.tcp_port;
  tcp["clients"] = clients;

  doc["firmware"] = FW_VERSION;
  doc["uptime_s"] = millis() / 1000;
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
  JsonObject mqtt2 = doc["mqtt2"].to<JsonObject>();
  mqtt2["host"] = app_config.mqtt2_remote_host;
  mqtt2["port"] = atoi(app_config.mqtt2_remote_port);
  mqtt2["user"] = app_config.mqtt2_username;
  mqtt2["password"]["set"] = ( app_config.mqtt2_password[0] != '\0' );
  doc["p1"]["baud"] = atol(app_config.p1_baudrate);
  doc["tcp"]["port"] = app_config.tcp_port;
  doc["dns"]["primary"] = dnsPrimary;
  doc["dns"]["secondary"] = dnsSecondary;
  doc["dns"]["active"] = WiFi.dnsIP(0).toString();
  doc["updates"]["enabled"] = otaEnabled();
  doc["updates"]["channel"] = otaChannel();
  doc["wifi"]["ssid"] = WiFi.SSID();
  doc["wifi"]["password"]["set"] = ( WiFi.psk().length() > 0 );
  String json;
  serializeJson(doc, json);
  webSendJson(200, json);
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
  bool newUser = body["user"].is<const char *>();
  const char *user = body["user"] | "";
  const char *password = body["password"] | "";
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
  } else if( host2[0] != '\0' ) {
    strlcpy(app_config.mqtt2_remote_host, host2, MQTT_REMOTE_HOST_LENGTH);
    snprintf(app_config.mqtt2_remote_port, MQTT_REMOTE_PORT_LENGTH, "%ld", port2);
    if( newUser2 ) {
      strlcpy(app_config.mqtt2_username, user2, MQTT_USERNAME_LENGTH);
    }
    if( password2[0] != '\0' ) {
      strlcpy(app_config.mqtt2_password, password2, MQTT_PASSWORD_LENGTH);
    }
  }
  strlcpy(app_config.mqtt_remote_host, host, MQTT_REMOTE_HOST_LENGTH);
  snprintf(app_config.mqtt_remote_port, MQTT_REMOTE_PORT_LENGTH, "%ld", port);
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
  mqttErrorSeen = false;
  mqttLastPublishMs = 0;
  mqttFailover.init(mqtt_secondary_configured(), millis());
  mqtt_init(mqttFailover.activeServer());
  webSendOk();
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
  if( wifiChangeActive() ) {
    webSendError(409, "a WiFi change is already running");
    return;
  }
  if( !wifiChangeStart(ssid, password) ) {
    smLog(SM_LOG_ERROR, "Could not store the WiFi change");
    webSendError(500, "could not store the settings");
    return;
  }
  smLog(SM_LOG_INFO, "WiFi change to %s requested", ssid);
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
  if( p1ScanBaud != atol(app_config.p1_baudrate) ) {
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
  smLog(SM_LOG_WARNING, "Meter search: no telegram at 9600 or 115200 baud, back to %s baud (cable, meter without P1 port, P1 port not enabled?)",
        app_config.p1_baudrate);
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
  if( !webJsonUint(body["baud"], &baud) || !webValidBaud(baud) ) {
    webSendError(400, "baud must be 115200 or 9600");
    return;
  }
  if( p1ScanActive ) {
    webSendError(409, "the meter search is running");
    return;
  }

  APP_CONFIG_STRUCT previous = app_config;
  snprintf(app_config.p1_baudrate, P1_BAUDRATE_LENGTH, "%ld", baud);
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
  smLog(SM_LOG_INFO, "P1 baud rate changed to %ld (%s)", baud, baud == 9600 ? "7E1" : "8N1");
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

void handleApiSettingsDns() {
  if( !webCheckPost() || !webRequireAuth() ) {
    return;
  }
  JsonDocument body;
  if( !webReadBody(body) ) {
    return;
  }
  String d1 = body["dns1"] | "";
  String d2 = body["dns2"] | "";
  d1.trim();
  d2.trim();
  if( d1.length() > 15 || d2.length() > 15 ) {
    webSendError(400, "not an IPv4 address");
    return;
  }
  if( d1.length() == 0 && d2.length() > 0 ) {
    webSendError(400, "fill in the primary server first");
    return;
  }
  if( ( d1.length() > 0 && !webValidDnsAddress(d1.c_str()) ) || ( d2.length() > 0 && !webValidDnsAddress(d2.c_str()) ) ) {
    webSendError(400, "DNS servers must be IPv4 addresses such as 8.8.8.8");
    return;
  }
  Preferences prefs;
  if( !prefs.begin("net", false) ) {
    webSendError(500, "could not save the settings");
    return;
  }
  prefs.putString("dns1", d1);
  prefs.putString("dns2", d2);
  prefs.end();
  strlcpy(dnsPrimary, d1.c_str(), sizeof(dnsPrimary));
  strlcpy(dnsSecondary, d2.c_str(), sizeof(dnsSecondary));
  applyFixedDns(false);
  if( d1.length() == 0 ) {
    smLog(SM_LOG_INFO, "DNS servers: using the ones from DHCP (applies at the next reconnect or reboot)");
  } else {
    smLog(SM_LOG_INFO, "DNS servers changed to %s and %s", dnsPrimary, dnsSecondary[0] ? dnsSecondary : "-");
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

void webApiBegin() {
  static const char *headers[] = { "Cookie", "Origin", "X-CSRF" };
  server.collectHeaders(headers, 3);
  server.on("/api/status", HTTP_GET, handleApiStatus);
  server.on("/api/time/sync", HTTP_POST, handleApiTimeSync);
  server.on("/api/p1/scan", HTTP_POST, handleApiP1Scan);
  server.on("/api/session", HTTP_GET, handleApiSession);
  server.on("/api/login", HTTP_POST, handleApiLogin);
  server.on("/api/logout", HTTP_POST, handleApiLogout);
  server.on("/api/settings", HTTP_GET, handleApiSettings);
  server.on("/api/settings/mqtt", HTTP_POST, handleApiSettingsMqtt);
  server.on("/api/settings/wifi", HTTP_POST, handleApiSettingsWifi);
  server.on("/api/settings/p1", HTTP_POST, handleApiSettingsP1);
  server.on("/api/settings/tcp", HTTP_POST, handleApiSettingsTcp);
  server.on("/api/settings/dns", HTTP_POST, handleApiSettingsDns);
  server.on("/api/settings/updates", HTTP_POST, handleApiSettingsUpdates);
  server.on("/api/password", HTTP_POST, handleApiPassword);
}

/******************************************************************/
void handleLoggingApi()
/*
short:      Event log as JSON, oldest entry first
inputs:     optional query parameter level=debug|info|warning|error (minimum level, default debug)
outputs:    {"uptime_ms":..,"total":..,"dropped":..,"entries":[{"uptime_ms":..,"level":"..","message":".."}]}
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
void smLog(ENUM_SM_LOG_LEVEL level, const char *format, ...)
/*
short:      Add an event to the ring buffer and print it on the USB serial output
inputs:     level, printf format and arguments
outputs:
notes:      Messages longer than SM_LOG_MESSAGE_SIZE - 1 characters are truncated.
Version :   V2.0
*******************************************************************/
{
  SM_LOG_ENTRY_STRUCT *entry = &smLogEntries[smLogHead];
  entry->uptime_ms = millis();
  entry->level = level;

  va_list args;
  va_start(args, format);
  vsnprintf(entry->message, SM_LOG_MESSAGE_SIZE, format, args);
  va_end(args);

  smLogHead = ( smLogHead + 1 ) % SM_LOG_SIZE;
  smLogTotal++;

  Serial.printf("[%10lu] %-7s %s\n", (unsigned long) entry->uptime_ms, smLogLevelNames[level], entry->message);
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
      smLog(SM_LOG_WARNING, "Start-up after a brown-out reset (supply voltage too low)");
      break;
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      smLog(SM_LOG_ERROR, "Start-up after a crash or watchdog reset (reason %d, %s)", (int) reason,
            resetReasonName(reason));
      break;
    default:
      smLog(SM_LOG_INFO, "Start-up, firmware %s, reset reason %d (%s)", FW_VERSION, (int) reason,
            resetReasonName(reason));
      break;
  }
}


