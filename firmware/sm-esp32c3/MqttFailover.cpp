// Failover state machine for two MQTT servers, see MqttFailover.h and docs/design/2026-12-04-mqtt-failover.md.
#include "MqttFailover.h"

static const uint32_t probeDelays[MQTT_PROBE_DELAYS] = {
  MQTT_PROBE_DELAY_1_MS, MQTT_PROBE_DELAY_2_MS, MQTT_PROBE_DELAY_3_MS
};
static const uint32_t bothDownBackoff[MQTT_BOTH_DOWN_STEPS] = {
  MQTT_BOTH_DOWN_BACKOFF_1_MS, MQTT_BOTH_DOWN_BACKOFF_2_MS, MQTT_BOTH_DOWN_BACKOFF_3_MS, MQTT_BOTH_DOWN_BACKOFF_4_MS
};

static inline uint32_t elapsed(uint32_t nowMs, uint32_t since)
{
  return (uint32_t) (nowMs - since);
}

static inline bool reached(uint32_t nowMs, uint32_t at)
{
  return (int32_t) (nowMs - at) >= 0;
}

void MqttFailover::init(bool secondaryConfigured, uint32_t nowMs)
{
  secondary = secondaryConfigured;
  active = 0;
  state[0] = MQTTF_CONNECTING;
  state[1] = secondary ? MQTTF_STANDBY : MQTTF_NOT_CONFIGURED;
  connected = false;
  everConnected = false;
  probing = false;
  publishFails = 0;
  probeIndex = 0;
  backoffIndex = 0;
  retryPending = false;
  noConnSince = nowMs;
  switchedAt = nowMs;
  probeStartedAt = nowMs;
  nextProbeAt = nowMs;
  retryAt = nowMs;
  lastError = 0;
}

void MqttFailover::onConnected(uint32_t nowMs)
{
  (void) nowMs;
  connected = true;
  everConnected = true;
  publishFails = 0;
  retryPending = false;
  backoffIndex = 0;
  state[active] = MQTTF_CONNECTED;
  if( probing ) {
    probing = false;
    probeIndex = 0;
  }
  if( active == 0 && secondary ) state[1] = MQTTF_STANDBY;
}

void MqttFailover::onDisconnected(uint32_t nowMs)
{
  if( connected ) noConnSince = nowMs;
  connected = false;
  if( state[active] == MQTTF_CONNECTED ) state[active] = MQTTF_CONNECTING;
}

void MqttFailover::onError(int code)
{
  lastError = code;
}

void MqttFailover::onPublishResult(bool ok)
{
  if( !connected ) return;
  if( ok ) publishFails = 0;
  else if( publishFails < 255 ) publishFails++;
}

MqttFailoverDecision MqttFailover::switchTo(uint8_t server, MqttFailoverReason reason, uint32_t nowMs)
{
  active = server;
  connected = false;
  everConnected = false;
  publishFails = 0;
  retryPending = false;
  noConnSince = nowMs;
  switchedAt = nowMs;
  state[server] = MQTTF_CONNECTING;
  if( server == 1 && reason != MQTTF_REASON_PROBE_FAILED ) {
    probeIndex = 0;
    nextProbeAt = nowMs + probeDelays[0];
  }
  MqttFailoverDecision d = { server == 0 ? MQTTF_SWITCH_TO_PRIMARY : MQTTF_SWITCH_TO_SECONDARY, reason };
  return d;
}

MqttFailoverDecision MqttFailover::update(uint32_t nowMs)
{
  MqttFailoverDecision none = { MQTTF_NONE, MQTTF_REASON_NONE };

  if( probing ) {
    if( connected || elapsed(nowMs, probeStartedAt) < MQTT_PROBE_TIMEOUT_MS ) return none;
    probing = false;
    state[0] = MQTTF_FAILED;
    if( probeIndex < MQTT_PROBE_DELAYS - 1 ) probeIndex++;
    nextProbeAt = nowMs + probeDelays[probeIndex];
    return switchTo(1, MQTTF_REASON_PROBE_FAILED, nowMs);
  }

  MqttFailoverReason reason = MQTTF_REASON_NONE;
  if( connected && publishFails >= MQTT_FAIL_PUBLISHES ) reason = MQTTF_REASON_PUBLISH_FAILED;
  else if( !connected && elapsed(nowMs, noConnSince) >= MQTT_FAIL_AFTER_MS ) reason = MQTTF_REASON_UNREACHABLE;
  if( reason != MQTTF_REASON_NONE ) state[active] = MQTTF_FAILED;

  if( state[active] == MQTTF_FAILED && secondary ) {
    // Dwell does not apply to a server that never connected after the switch
    if( everConnected && elapsed(nowMs, switchedAt) < MQTT_MIN_DWELL_MS ) return none;
    uint8_t other = 1 - active;
    if( state[other] != MQTTF_FAILED ) {
      return switchTo(other, connected ? MQTTF_REASON_PUBLISH_FAILED : MQTTF_REASON_UNREACHABLE, nowMs);
    }
    if( !retryPending ) {
      retryPending = true;
      retryAt = nowMs + bothDownBackoff[backoffIndex];
      if( backoffIndex < MQTT_BOTH_DOWN_STEPS - 1 ) backoffIndex++;
    }
    if( reached(nowMs, retryAt) ) return switchTo(other, MQTTF_REASON_BOTH_DOWN, nowMs);
    return none;
  }

  if( secondary && active == 1 && connected && reached(nowMs, nextProbeAt) ) {
    probing = true;
    probeStartedAt = nowMs;
    return switchTo(0, MQTTF_REASON_PROBE_PRIMARY, nowMs);
  }
  return none;
}
