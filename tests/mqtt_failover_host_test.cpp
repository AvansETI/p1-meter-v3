// Host test of MqttFailover (failure detection, dwell, failback probes, both down, reset, wrap-around).
//   g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/mqtt_failover_host_test.cpp firmware/sm-esp32c3/MqttFailover.cpp -o /tmp/mqtt_failover_test && /tmp/mqtt_failover_test
#include <stdio.h>
#include "MqttFailover.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

#define S 1000UL
#define MIN (60UL * S)

static MqttFailoverAction act(MqttFailover &f, uint32_t t)
{
  return f.update(t).action;
}

// Moves a started failover to the secondary, connected there, at time t (primary fails at t0 + 45 s)
static uint32_t toSecondary(MqttFailover &f, uint32_t t0)
{
  uint32_t t = t0 + MQTT_FAIL_AFTER_MS;
  CHECK(act(f, t - 1) == MQTTF_NONE);
  CHECK(act(f, t) == MQTTF_SWITCH_TO_SECONDARY);
  f.onConnected(t + 2 * S);
  return t;
}

static void testSingleServer()
{
  MqttFailover f;
  f.init(false, 1000);
  CHECK(f.serverState(0) == MQTTF_CONNECTING && f.serverState(1) == MQTTF_NOT_CONFIGURED);
  CHECK(f.reconnectTimeoutMs() == 60 * S);
  CHECK(act(f, 1000 + 10 * MIN) == MQTTF_NONE);
  CHECK(f.serverState(0) == MQTTF_FAILED && f.activeServer() == 0);
  f.onConnected(1000 + 11 * MIN);
  CHECK(f.serverState(0) == MQTTF_CONNECTED);
  for( int i = 0; i < 10; i++ ) f.onPublishResult(false);
  CHECK(act(f, 1000 + 60 * MIN) == MQTTF_NONE && f.activeServer() == 0);
  CHECK(act(f, 1000 + 120 * MIN) == MQTTF_NONE);
}

static void testFailAfterNoConnection()
{
  MqttFailover f;
  f.init(true, 5000);
  CHECK(f.networkTimeoutMs() == 5 * S && f.reconnectTimeoutMs() == 10 * S);
  CHECK(f.serverState(1) == MQTTF_STANDBY);
  f.onError(-2);
  CHECK(act(f, 5000 + MQTT_FAIL_AFTER_MS - 1) == MQTTF_NONE);
  MqttFailoverDecision d = f.update(5000 + MQTT_FAIL_AFTER_MS);
  CHECK(d.action == MQTTF_SWITCH_TO_SECONDARY && d.reason == MQTTF_REASON_UNREACHABLE);
  CHECK(f.activeServer() == 1 && f.serverState(0) == MQTTF_FAILED && f.serverState(1) == MQTTF_CONNECTING);
  CHECK(f.getLastError() == -2);

  // A connect resets the timer, a disconnect starts it again
  f.init(true, 0);
  f.onConnected(10 * S);
  CHECK(act(f, 10 * MIN) == MQTTF_NONE);
  f.onDisconnected(10 * MIN);
  CHECK(act(f, 10 * MIN + MQTT_FAIL_AFTER_MS - 1) == MQTTF_NONE);
  CHECK(act(f, 10 * MIN + MQTT_FAIL_AFTER_MS) == MQTTF_SWITCH_TO_SECONDARY);

  // A quick reconnect never fails
  f.init(true, 0);
  f.onConnected(S);
  f.onDisconnected(10 * MIN);
  f.onConnected(10 * MIN + 20 * S);
  CHECK(act(f, 10 * MIN + 2 * MQTT_FAIL_AFTER_MS) == MQTTF_NONE && f.activeServer() == 0);
}

static void testFailAfterPublishFailures()
{
  MqttFailover f;
  f.init(true, 0);
  f.onConnected(S);
  uint32_t t = 3 * MIN;
  f.onPublishResult(false);
  f.onPublishResult(false);
  CHECK(act(f, t) == MQTTF_NONE);
  f.onPublishResult(true); // Not consecutive: counter restarts
  f.onPublishResult(false);
  f.onPublishResult(false);
  CHECK(act(f, t) == MQTTF_NONE);
  f.onPublishResult(false);
  MqttFailoverDecision d = f.update(t);
  CHECK(d.action == MQTTF_SWITCH_TO_SECONDARY && d.reason == MQTTF_REASON_PUBLISH_FAILED);
  CHECK(f.serverState(0) == MQTTF_FAILED);
}

static void testDwell()
{
  MqttFailover f;
  f.init(true, 0);
  uint32_t t = toSecondary(f, 0);
  uint32_t c = t + 2 * S; // Connected on the secondary
  for( int i = 0; i < 3; i++ ) f.onPublishResult(false);
  CHECK(act(f, c + MQTT_MIN_DWELL_MS - (c - t) - 1) == MQTTF_NONE); // Before 2 minutes on this server
  CHECK(f.serverState(1) == MQTTF_FAILED);
  // The primary is still failed, so this is both down: back off before the switch
  CHECK(act(f, t + MQTT_MIN_DWELL_MS) == MQTTF_NONE);
  CHECK(act(f, t + MQTT_MIN_DWELL_MS + 10 * S) == MQTTF_SWITCH_TO_PRIMARY);

  // Primary that connected and dropped: dwell blocks, then the switch is immediate
  f.init(true, 0);
  f.onConnected(S);
  f.onDisconnected(60 * S);
  CHECK(act(f, 60 * S + MQTT_FAIL_AFTER_MS) == MQTTF_NONE); // Only 105 s on the primary
  CHECK(act(f, MQTT_MIN_DWELL_MS - 1) == MQTTF_NONE);
  CHECK(act(f, MQTT_MIN_DWELL_MS) == MQTTF_SWITCH_TO_SECONDARY);

  // Never connected after the switch: no dwell, next candidate after the normal 45 s
  MqttFailover g;
  g.init(true, 0);
  CHECK(act(g, MQTT_FAIL_AFTER_MS) == MQTTF_SWITCH_TO_SECONDARY);
  CHECK(act(g, 2 * MQTT_FAIL_AFTER_MS - 1) == MQTTF_NONE);
  CHECK(act(g, 2 * MQTT_FAIL_AFTER_MS) == MQTTF_NONE); // Primary failed too: backoff, but no dwell
  CHECK(act(g, 2 * MQTT_FAIL_AFTER_MS + 10 * S) == MQTTF_SWITCH_TO_PRIMARY);
}

static void testFailbackProbes()
{
  MqttFailover f;
  f.init(true, 0);
  uint32_t t = toSecondary(f, 0); // On the secondary since t, connected
  CHECK(act(f, t + 5 * MIN - 1) == MQTTF_NONE);
  MqttFailoverDecision d = f.update(t + 5 * MIN);
  CHECK(d.action == MQTTF_SWITCH_TO_PRIMARY && d.reason == MQTTF_REASON_PROBE_PRIMARY && f.isProbing());

  // Probe 1 fails: back to the secondary after 15 s
  uint32_t p = t + 5 * MIN;
  CHECK(act(f, p + MQTT_PROBE_TIMEOUT_MS - 1) == MQTTF_NONE);
  d = f.update(p + MQTT_PROBE_TIMEOUT_MS);
  CHECK(d.action == MQTTF_SWITCH_TO_SECONDARY && d.reason == MQTTF_REASON_PROBE_FAILED);
  CHECK(!f.isProbing() && f.activeServer() == 1 && f.serverState(0) == MQTTF_FAILED);
  uint32_t r = p + MQTT_PROBE_TIMEOUT_MS;
  f.onConnected(r + 2 * S);

  // Next probes after 10, 15 and 15 minutes
  const uint32_t delays[] = { 10 * MIN, 15 * MIN, 15 * MIN };
  for( int i = 0; i < 3; i++ ) {
    CHECK(act(f, r + delays[i] - 1) == MQTTF_NONE);
    CHECK(act(f, r + delays[i]) == MQTTF_SWITCH_TO_PRIMARY && f.isProbing());
    p = r + delays[i];
    CHECK(act(f, p + MQTT_PROBE_TIMEOUT_MS) == MQTTF_SWITCH_TO_SECONDARY);
    r = p + MQTT_PROBE_TIMEOUT_MS;
    f.onConnected(r + 2 * S);
  }

  // A probe that connects stays on the primary and resets the schedule
  CHECK(act(f, r + 15 * MIN) == MQTTF_SWITCH_TO_PRIMARY);
  p = r + 15 * MIN;
  f.onConnected(p + 3 * S);
  CHECK(!f.isProbing() && f.serverState(0) == MQTTF_CONNECTED && f.serverState(1) == MQTTF_STANDBY);
  CHECK(act(f, p + 20 * MIN) == MQTTF_NONE && f.activeServer() == 0);

  // A new switch to the secondary starts at 5 minutes again
  f.onDisconnected(p + 21 * MIN);
  CHECK(act(f, p + 21 * MIN + MQTT_FAIL_AFTER_MS) == MQTTF_SWITCH_TO_SECONDARY);
  uint32_t s2 = p + 21 * MIN + MQTT_FAIL_AFTER_MS;
  f.onConnected(s2 + 2 * S);
  CHECK(act(f, s2 + 5 * MIN - 1) == MQTTF_NONE);
  CHECK(act(f, s2 + 5 * MIN) == MQTTF_SWITCH_TO_PRIMARY);
}

static void testBothDown()
{
  MqttFailover f;
  f.init(true, 0);
  uint32_t t = MQTT_FAIL_AFTER_MS;
  CHECK(act(f, t) == MQTTF_SWITCH_TO_SECONDARY);
  const uint32_t backoff[] = { 10 * S, 20 * S, 40 * S, 60 * S, 60 * S, 60 * S };
  MqttFailoverAction expected[] = { MQTTF_SWITCH_TO_PRIMARY, MQTTF_SWITCH_TO_SECONDARY };
  for( int i = 0; i < 6; i++ ) {
    t += MQTT_FAIL_AFTER_MS; // Current server failed: wait for the backoff, no reboot, only switch actions
    CHECK(act(f, t) == MQTTF_NONE);
    CHECK(act(f, t + backoff[i] - 1) == MQTTF_NONE);
    MqttFailoverDecision d = f.update(t + backoff[i]);
    CHECK(d.action == expected[i % 2] && d.reason == MQTTF_REASON_BOTH_DOWN);
    t += backoff[i];
  }
  CHECK(f.serverState(0) == MQTTF_FAILED || f.serverState(1) == MQTTF_FAILED);

  // Connecting ends the outage and resets the backoff
  f.onConnected(t + S);
  CHECK(f.serverState(f.activeServer()) == MQTTF_CONNECTED);
  f.onDisconnected(t + 10 * MIN);
  uint32_t u = t + 10 * MIN + MQTT_FAIL_AFTER_MS;
  CHECK(act(f, u) == MQTTF_NONE); // The other server is still marked failed: backoff starts at 10 s again
  CHECK(act(f, u + 10 * S) != MQTTF_NONE);
}

static void testReset()
{
  MqttFailover f;
  f.init(true, 0);
  toSecondary(f, 0);
  CHECK(f.activeServer() == 1);
  f.init(true, 10 * MIN);
  CHECK(f.activeServer() == 0 && !f.isProbing());
  CHECK(f.serverState(0) == MQTTF_CONNECTING && f.serverState(1) == MQTTF_STANDBY);
  CHECK(act(f, 10 * MIN + MQTT_FAIL_AFTER_MS - 1) == MQTTF_NONE);
  CHECK(act(f, 10 * MIN + MQTT_FAIL_AFTER_MS) == MQTTF_SWITCH_TO_SECONDARY);

  f.init(false, 20 * MIN); // Secondary removed
  CHECK(f.serverState(1) == MQTTF_NOT_CONFIGURED);
  CHECK(act(f, 40 * MIN) == MQTTF_NONE && f.activeServer() == 0);
}

static void testWrapAround()
{
  uint32_t t0 = 0xFFFFFFFFUL - 20 * S;
  MqttFailover f;
  f.init(true, t0);
  CHECK(act(f, t0 + 44 * S) == MQTTF_NONE); // Now wrapped past zero
  CHECK(act(f, t0 + 45 * S) == MQTTF_SWITCH_TO_SECONDARY);
  uint32_t t = t0 + 45 * S;
  f.onConnected(t + S);
  CHECK(act(f, t + 5 * MIN - 1) == MQTTF_NONE);
  CHECK(act(f, t + 5 * MIN) == MQTTF_SWITCH_TO_PRIMARY);
}

int main()
{
  testSingleServer();
  testFailAfterNoConnection();
  testFailAfterPublishFailures();
  testDwell();
  testFailbackProbes();
  testBothDown();
  testReset();
  testWrapAround();
  if( failed == 0 ) printf("All MQTT failover tests passed\n");
  return failed == 0 ? 0 : 1;
}
