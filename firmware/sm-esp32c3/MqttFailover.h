// Failover state machine for two MQTT servers (docs/design/2026-12-04-mqtt-failover.md, issue #12).
// No Arduino or ESP-IDF dependency, so it runs in the host test tests/mqtt_failover_host_test.cpp.
// The sketch feeds it events with millis() and acts on the action returned by update():
// stop the client and start a new one with the other server. Time is wrap-safe (uint32_t millis).
#pragma once

#include <stdint.h>

#define MQTT_FAIL_AFTER_MS          45000UL   // No connection for this long = server failed
#define MQTT_FAIL_PUBLISHES         3         // Consecutive failed publishes on a connected server = failed
#define MQTT_MIN_DWELL_MS           120000UL  // Minimum time on a server before failing over away from it
#define MQTT_PROBE_TIMEOUT_MS       15000UL   // A failback probe returns to the secondary after this
#define MQTT_PROBE_DELAYS           3
#define MQTT_PROBE_DELAY_1_MS       300000UL  // Probes of the primary: 5 min, 10 min, then every 15 min
#define MQTT_PROBE_DELAY_2_MS       600000UL
#define MQTT_PROBE_DELAY_3_MS       900000UL
#define MQTT_BOTH_DOWN_STEPS        4
#define MQTT_BOTH_DOWN_BACKOFF_1_MS 10000UL   // Both down: 10 s, 20 s, 40 s, 60 s (max) between attempts
#define MQTT_BOTH_DOWN_BACKOFF_2_MS 20000UL
#define MQTT_BOTH_DOWN_BACKOFF_3_MS 40000UL
#define MQTT_BOTH_DOWN_BACKOFF_4_MS 60000UL
#define MQTT_CONNECT_TIMEOUT_MS     5000UL    // Client timeouts with a secondary configured
#define MQTT_RECONNECT_TIMEOUT_MS   10000UL
#define MQTT_RECONNECT_SINGLE_MS    60000UL   // Client reconnect time with one server (as before)

enum MqttFailoverAction {
  MQTTF_NONE,
  MQTTF_SWITCH_TO_PRIMARY,
  MQTTF_SWITCH_TO_SECONDARY
};

enum MqttFailoverReason {
  MQTTF_REASON_NONE,
  MQTTF_REASON_UNREACHABLE,     // No connection within MQTT_FAIL_AFTER_MS
  MQTTF_REASON_PUBLISH_FAILED,  // MQTT_FAIL_PUBLISHES publishes failed in a row
  MQTTF_REASON_PROBE_PRIMARY,   // Failback probe of the primary
  MQTTF_REASON_PROBE_FAILED,    // Probe did not connect in time, back to the secondary
  MQTTF_REASON_BOTH_DOWN        // Both servers failed, trying the other one after the backoff
};

enum MqttServerState {
  MQTTF_NOT_CONFIGURED,
  MQTTF_STANDBY,
  MQTTF_CONNECTING,
  MQTTF_CONNECTED,
  MQTTF_FAILED
};

struct MqttFailoverDecision {
  MqttFailoverAction action;
  MqttFailoverReason reason;
};

struct MqttFailover {
  bool secondary;
  uint8_t active;            // 0 = primary, 1 = secondary
  MqttServerState state[2];
  bool connected;            // Active client is connected
  bool everConnected;        // Active server connected since the last switch
  bool probing;
  uint8_t publishFails;
  uint8_t probeIndex;
  uint8_t backoffIndex;
  bool retryPending;         // Both down: waiting for retryAt
  uint32_t noConnSince;      // Start of the current time without connection
  uint32_t switchedAt;
  uint32_t probeStartedAt;
  uint32_t nextProbeAt;
  uint32_t retryAt;
  int lastError;

  // Start (or restart after a settings change): primary active, first start
  void init(bool secondaryConfigured, uint32_t nowMs);
  void onConnected(uint32_t nowMs);
  void onDisconnected(uint32_t nowMs);
  void onError(int code);
  void onPublishResult(bool ok);
  // Call regularly; the action tells the sketch to recreate the client with the other server
  MqttFailoverDecision update(uint32_t nowMs);

  uint8_t activeServer() const { return active; }
  MqttServerState serverState(uint8_t server) const { return server < 2 ? state[server] : MQTTF_NOT_CONFIGURED; }
  bool isProbing() const { return probing; }
  int getLastError() const { return lastError; }
  uint32_t networkTimeoutMs() const { return MQTT_CONNECT_TIMEOUT_MS; }
  uint32_t reconnectTimeoutMs() const { return secondary ? MQTT_RECONNECT_TIMEOUT_MS : MQTT_RECONNECT_SINGLE_MS; }

private:
  MqttFailoverDecision switchTo(uint8_t server, MqttFailoverReason reason, uint32_t nowMs);
};
