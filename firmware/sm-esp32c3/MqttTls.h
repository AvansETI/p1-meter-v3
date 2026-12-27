// Pure logic for MQTT over TLS (docs/design/2026-12-07-mqtt-tls.md, issue #76): config migration, port and toggle,
// error texts and the per-server strict/lenient/plain policy. No Arduino, ESP-IDF or mbedtls dependency, so it runs
// in the host test tests/mqtt_tls_host_test.cpp. The sketch feeds MqttTlsPolicy with millis() (wrap-safe uint32_t)
// and acts on the decision returned by update(): recreate the client in the mode of the decision.
#pragma once

#include <stdint.h>
#include "MqttFailover.h"

#define MQTT_TLS_ATTEMPTS           3         // TLS attempts per connection round before the fallback (#127)
#define MQTT_TLS_ATTEMPT_GAP_MS     5000UL    // Wait after a failed attempt before the next one
#define MQTT_TLS_TIME_WAIT_MS       600000UL  // Without time synchronisation for this long = TLS failure
#define MQTT_TLS_PLAIN_DEFAULT_PORT 1883
#define MQTT_TLS_DEFAULT_PORT       8883
#define MQTT_TLS_LEGACY_PORT_1      11883     // Ports of the default host before TLS (migration, port toggle)
#define MQTT_TLS_LEGACY_PORT_2      1883
#define MQTT_TLS_DEFAULT_HOST       "mqtt.sendlab.nl"

// Equal to the MBEDTLS_X509_BADCERT_* values of esp_tls_cert_verify_flags
#define MQTT_TLS_BADCERT_EXPIRED    0x01      // MBEDTLS_X509_BADCERT_EXPIRED
#define MQTT_TLS_BADCERT_CN_MISMATCH 0x04     // MBEDTLS_X509_BADCERT_CN_MISMATCH
#define MQTT_TLS_BADCERT_NOT_TRUSTED 0x08     // MBEDTLS_X509_BADCERT_NOT_TRUSTED
#define MQTT_TLS_BADCERT_FUTURE     0x200     // MBEDTLS_X509_BADCERT_FUTURE

// Values of esp_mqtt_error_type_t and an ESP-IDF error code used by mqttErrorText()
#define MQTT_TLS_ERR_TYPE_TCP_TRANSPORT      1  // MQTT_ERROR_TYPE_TCP_TRANSPORT
#define MQTT_TLS_ERR_TYPE_CONNECTION_REFUSED 2  // MQTT_ERROR_TYPE_CONNECTION_REFUSED
#define MQTT_TLS_ESP_ERR_HANDSHAKE_FAILED    0x8010  // ESP_ERR_MBEDTLS_SSL_HANDSHAKE_FAILED

struct MqttTlsServerConfig {
  bool tls;
  int port;        // 0 when the port text is not a number
  int plainPort;
  bool fallback;
  bool migrated;
};

// Migration of one server when config.json has no MQTT_TLS key. With the key present nothing changes: tls and
// plainPort are returned as given (the caller keeps its stored fallback) and migrated is false.
MqttTlsServerConfig mqttTlsMigrate(bool primary, const char *host, const char *port, bool tlsKeyPresent,
                                   bool currentTls = false, int currentPlainPort = MQTT_TLS_PLAIN_DEFAULT_PORT,
                                   const char *defaultHost = MQTT_TLS_DEFAULT_HOST);

// Port after switching TLS on or off: only the default of the old mode changes
int mqttPortForTlsToggle(bool oldTls, bool newTls, int port);

bool mqttIsCertificateWarning(int verifyFlags);
// Short text for an MQTT error event; "" when there is nothing to report
const char *mqttErrorText(int type, int espErr, int tlsErr, int verifyFlags);

enum MqttTlsMode {
  MQTTT_STRICT,          // TLS with certificate verification
  MQTTT_LENIENT,         // TLS, certificate problem is a warning
  MQTTT_PLAIN_CHOSEN,    // TLS off by setting
  MQTTT_PLAIN_FALLBACK   // TLS not possible, plain on the plain port
};

enum MqttTlsAction {
  MQTTT_NONE,
  MQTTT_RECONNECT        // Recreate the client in the mode of the decision
};

enum MqttTlsReason {
  MQTTT_REASON_NONE,
  MQTTT_REASON_CERTIFICATE,   // Certificate warning (lenient)
  MQTTT_REASON_NO_TLS,        // No TLS listener, handshake or TCP error
  MQTTT_REASON_TIME_LIMIT     // No time synchronisation within MQTT_TLS_TIME_WAIT_MS
};

struct MqttTlsDecision {
  MqttTlsAction action;
  MqttTlsMode mode;
  bool waitingForTime;   // Do not create the client yet
};

struct MqttTlsPolicy {
  bool tlsWanted;
  bool fallbackEnabled;
  MqttTlsMode mode;          // Mode of the current (or next) connection
  MqttTlsMode baseMode;      // Mode to return to when a strict probe fails
  MqttTlsReason reason;
  bool connected;
  bool probing;
  bool transportError;
  bool pendingReconnect;
  uint8_t attempt;           // Failed TLS attempts in this round (0 when none), at most MQTT_TLS_ATTEMPTS
  bool retryPending;         // A next attempt is waiting for retryAt
  uint32_t retryAt;
  bool failed;               // TLS cannot be established and there is no fallback
  uint8_t probeIndex;
  int verifyFlags;
  uint32_t noConnSince;
  uint32_t waitSince;
  uint32_t probeStartedAt;
  uint32_t nextProbeAt;

  void begin(bool tlsWanted, bool fallbackEnabled, uint32_t nowMs);
  void onConnected(uint32_t nowMs);
  void onDisconnected(uint32_t nowMs);
  void onTlsCertificateFailure(int verifyFlags, uint32_t nowMs);
  // One failed TLS attempt (handshake or TCP error). The next attempt follows after MQTT_TLS_ATTEMPT_GAP_MS; the
  // third failed attempt ends the round at once (fallback, or back to the base mode after a probe). A refused
  // login and a certificate warning are not reported here.
  void onTlsTransportFailure(uint32_t nowMs);
  void onTimeSynced(uint32_t nowMs);
  MqttTlsDecision update(uint32_t nowMs, bool timeSynced);

  bool serverFailed() const { return failed; }
  MqttTlsReason getReason() const { return reason; }
  int getVerifyFlags() const { return verifyFlags; }
  bool isProbing() const { return probing; }
  // Failed attempts of the round while a next attempt is waiting, else 0 (status field tls_attempt)
  uint8_t retryingAttempt() const { return retryPending ? attempt : 0; }
  bool isWaitingForTime(bool timeSynced) const { return isWaiting(timeSynced); }
  // tls_verified, tls_unverified, plain, plain_fallback or waiting_time
  const char *stateName(bool timeSynced) const;

private:
  bool isWaiting(bool timeSynced) const;
  void enterBase(MqttTlsMode newMode, MqttTlsReason newReason, uint32_t nowMs);
  void endProbe(MqttTlsMode newMode, uint32_t nowMs);
  void transportFailed(MqttTlsReason why, uint32_t nowMs);
};
