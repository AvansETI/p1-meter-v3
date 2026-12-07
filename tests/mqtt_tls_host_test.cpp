// Host test of MqttTls (migration, port toggle, error texts, strict/lenient/plain policy, time wait, wrap-around).
//   g++ -std=c++17 -Wall -Wextra -Ifirmware/sm-esp32c3 tests/mqtt_tls_host_test.cpp firmware/sm-esp32c3/MqttTls.cpp firmware/sm-esp32c3/MqttFailover.cpp -o /tmp/mqtt_tls_test && /tmp/mqtt_tls_test
#include <stdio.h>
#include <string.h>
#include "MqttTls.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

#define S 1000UL
#define MIN (60UL * S)

static void testMigration()
{
  MqttTlsServerConfig c = mqttTlsMigrate(true, "mqtt.sendlab.nl", "11883", false);
  CHECK(c.migrated && c.tls && c.port == 8883 && c.plainPort == 11883 && c.fallback);
  c = mqttTlsMigrate(true, "MQTT.SendLab.NL", "1883", false);
  CHECK(c.migrated && c.tls && c.port == 8883 && c.plainPort == 1883);
  c = mqttTlsMigrate(true, "broker.example.com", "11883", false);
  CHECK(c.migrated && !c.tls && c.port == 11883 && c.plainPort == 11883 && c.fallback);
  c = mqttTlsMigrate(true, "mqtt.sendlab.nl", "1884", false);
  CHECK(c.migrated && !c.tls && c.port == 1884 && c.plainPort == 1884);
  c = mqttTlsMigrate(false, "mqtt.sendlab.nl", "11883", false);
  CHECK(c.migrated && !c.tls && c.port == 11883 && c.plainPort == 11883);
  c = mqttTlsMigrate(true, "mqtt.sendlab.nl", "11883", true, false, 1883);
  CHECK(!c.migrated && !c.tls && c.port == 11883 && c.plainPort == 1883);
  c = mqttTlsMigrate(true, "mqtt.sendlab.nl", "8883", true, true, 1884);
  CHECK(!c.migrated && c.tls && c.port == 8883 && c.plainPort == 1884);
  c = mqttTlsMigrate(true, "mqtt.sendlab.nl", "", false);
  CHECK(c.migrated && !c.tls && c.port == 0 && c.plainPort == 1883);
}

static void testPortToggle()
{
  CHECK(mqttPortForTlsToggle(true, false, 8883) == 1883);
  CHECK(mqttPortForTlsToggle(false, true, 1883) == 8883);
  CHECK(mqttPortForTlsToggle(false, true, 11883) == 8883);
  CHECK(mqttPortForTlsToggle(true, false, 8884) == 8884);
  CHECK(mqttPortForTlsToggle(false, true, 1884) == 1884);
  CHECK(mqttPortForTlsToggle(true, false, 1883) == 1883);
  CHECK(mqttPortForTlsToggle(false, false, 8883) == 8883);
  CHECK(mqttPortForTlsToggle(true, true, 1883) == 1883);
}

static void testErrorText()
{
  CHECK(strcmp(mqttErrorText(1, 0, 0, MQTT_TLS_BADCERT_EXPIRED), "certificate expired / not yet valid") == 0);
  CHECK(strcmp(mqttErrorText(1, 0, 0, MQTT_TLS_BADCERT_FUTURE), "certificate expired / not yet valid") == 0);
  CHECK(strcmp(mqttErrorText(1, 0, 0, MQTT_TLS_BADCERT_CN_MISMATCH), "host name mismatch") == 0);
  CHECK(strcmp(mqttErrorText(1, 0, 0, MQTT_TLS_BADCERT_NOT_TRUSTED), "certificate not trusted") == 0);
  CHECK(strcmp(mqttErrorText(1, 0, -0x7780, 0), "TLS handshake failed") == 0);
  CHECK(strcmp(mqttErrorText(1, 0x8010, 0, 0), "TLS handshake failed") == 0);
  CHECK(strcmp(mqttErrorText(2, 0, 0, 0), "connection refused") == 0);
  CHECK(strcmp(mqttErrorText(1, 0, 0, 0), "TCP error") == 0);
  CHECK(strcmp(mqttErrorText(0, 0, 0, 0), "") == 0);
  CHECK(mqttIsCertificateWarning(0x01) && mqttIsCertificateWarning(0x04) && mqttIsCertificateWarning(0x08) &&
        mqttIsCertificateWarning(0x200));
  CHECK(!mqttIsCertificateWarning(0) && !mqttIsCertificateWarning(0x02));
}

static MqttTlsAction act(MqttTlsPolicy &p, uint32_t t, bool synced = true)
{
  return p.update(t, synced).action;
}

static void testStrictAndPlainChosen()
{
  MqttTlsPolicy p;
  p.begin(true, true, 1000);
  MqttTlsDecision d = p.update(1000, true);
  CHECK(d.action == MQTTT_NONE && d.mode == MQTTT_STRICT && !d.waitingForTime);
  p.onConnected(2000);
  CHECK(strcmp(p.stateName(true), "tls_verified") == 0);
  CHECK(act(p, 2 * MIN) == MQTTT_NONE && !p.serverFailed());

  p.begin(false, true, 0);
  p.onTlsTransportFailure(0);
  CHECK(act(p, 10 * MIN, false) == MQTTT_NONE);
  CHECK(!p.update(10 * MIN, false).waitingForTime && p.update(10 * MIN, false).mode == MQTTT_PLAIN_CHOSEN);
  CHECK(strcmp(p.stateName(false), "plain") == 0);
}

static void testLenientProbes(uint32_t t0)
{
  MqttTlsPolicy p;
  p.begin(true, true, t0);
  p.onTlsCertificateFailure(MQTT_TLS_BADCERT_NOT_TRUSTED, t0 + 2 * S);
  uint32_t t = t0 + 2 * S;
  MqttTlsDecision d = p.update(t, true);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_LENIENT);
  CHECK(p.getReason() == MQTTT_REASON_CERTIFICATE && p.getVerifyFlags() == MQTT_TLS_BADCERT_NOT_TRUSTED);
  p.onConnected(t + 1 * S);
  CHECK(strcmp(p.stateName(true), "tls_unverified") == 0);
  CHECK(act(p, t + 10 * S) == MQTTT_NONE);

  // Probe at 5 min, fails (certificate still bad), next at 10 min, then 15 min
  uint32_t delays[4] = { 5 * MIN, 10 * MIN, 15 * MIN, 15 * MIN };
  uint32_t at = t;
  for( int i = 0; i < 4; i++ ) {
    CHECK(act(p, at + delays[i] - 1) == MQTTT_NONE);
    at += delays[i];
    d = p.update(at, true);
    CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_STRICT && p.isProbing());
    CHECK(strcmp(p.stateName(true), "tls_unverified") == 0);
    p.onDisconnected(at);
    p.onTlsCertificateFailure(MQTT_TLS_BADCERT_NOT_TRUSTED, at + 1 * S);
    d = p.update(at + 1 * S, true);
    CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_LENIENT && !p.isProbing());
    p.onConnected(at + 2 * S);
    at += 1 * S;
  }

  // Next probe connects: back to strict, no more probing
  CHECK(act(p, at + 15 * MIN - 1) == MQTTT_NONE);
  at += 15 * MIN;
  CHECK(act(p, at) == MQTTT_RECONNECT);
  p.onConnected(at + 1 * S);
  CHECK(p.update(at + 1 * S, true).mode == MQTTT_STRICT);
  CHECK(strcmp(p.stateName(true), "tls_verified") == 0 && p.getReason() == MQTTT_REASON_NONE);
  CHECK(act(p, at + 30 * MIN) == MQTTT_NONE);
}

static void testProbeTimeoutFromLenient()
{
  MqttTlsPolicy p;
  p.begin(true, true, 0);
  p.onTlsCertificateFailure(MQTT_TLS_BADCERT_CN_MISMATCH, 0);
  p.update(0, true);
  CHECK(act(p, 5 * MIN) == MQTTT_RECONNECT);
  CHECK(act(p, 5 * MIN + MQTT_PROBE_TIMEOUT_MS - 1) == MQTTT_NONE);
  MqttTlsDecision d = p.update(5 * MIN + MQTT_PROBE_TIMEOUT_MS, true);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_LENIENT && !p.isProbing());
  CHECK(act(p, 5 * MIN + MQTT_PROBE_TIMEOUT_MS + 10 * MIN - 1) == MQTTT_NONE);
  CHECK(act(p, 5 * MIN + MQTT_PROBE_TIMEOUT_MS + 10 * MIN) == MQTTT_RECONNECT);
}

static void testTransportFallback(uint32_t t0)
{
  MqttTlsPolicy p;
  p.begin(true, true, t0);
  p.onTlsTransportFailure(t0 + 1 * S);
  CHECK(act(p, t0 + MQTT_FAIL_AFTER_MS - 1) == MQTTT_NONE);
  MqttTlsDecision d = p.update(t0 + MQTT_FAIL_AFTER_MS, true);
  uint32_t t = t0 + MQTT_FAIL_AFTER_MS;
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_PLAIN_FALLBACK && !p.serverFailed());
  CHECK(p.getReason() == MQTTT_REASON_NO_TLS && strcmp(p.stateName(true), "plain_fallback") == 0);
  p.onConnected(t + 1 * S);

  // Probe from plain: fails by timeout, then connects
  CHECK(act(p, t + 5 * MIN - 1) == MQTTT_NONE);
  d = p.update(t + 5 * MIN, true);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_STRICT);
  CHECK(strcmp(p.stateName(true), "plain_fallback") == 0);
  p.onDisconnected(t + 5 * MIN);
  d = p.update(t + 5 * MIN + MQTT_PROBE_TIMEOUT_MS, true);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_PLAIN_FALLBACK);
  uint32_t at = t + 5 * MIN + MQTT_PROBE_TIMEOUT_MS;
  CHECK(act(p, at + 10 * MIN - 1) == MQTTT_NONE);
  CHECK(act(p, at + 10 * MIN) == MQTTT_RECONNECT);
  p.onConnected(at + 10 * MIN + S);
  CHECK(strcmp(p.stateName(true), "tls_verified") == 0);
}

static void testProbeFromPlainWithCertificateProblem()
{
  MqttTlsPolicy p;
  p.begin(true, true, 0);
  p.onTlsTransportFailure(0);
  p.update(MQTT_FAIL_AFTER_MS, true);
  uint32_t t = MQTT_FAIL_AFTER_MS + 5 * MIN;
  CHECK(act(p, t) == MQTTT_RECONNECT);
  p.onTlsCertificateFailure(MQTT_TLS_BADCERT_EXPIRED, t + S);
  MqttTlsDecision d = p.update(t + S, true);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_LENIENT);
}

static void testFallbackOff()
{
  MqttTlsPolicy p;
  p.begin(true, false, 0);
  p.onTlsTransportFailure(1 * S);
  CHECK(act(p, MQTT_FAIL_AFTER_MS - 1) == MQTTT_NONE && !p.serverFailed());
  MqttTlsDecision d = p.update(MQTT_FAIL_AFTER_MS, true);
  CHECK(d.action == MQTTT_NONE && d.mode == MQTTT_STRICT && p.serverFailed());
  p.onConnected(MQTT_FAIL_AFTER_MS + S);
  CHECK(!p.serverFailed());

  // Refused login (no transport failure reported) never fails TLS
  p.begin(true, true, 0);
  CHECK(act(p, 10 * MIN) == MQTTT_NONE && !p.serverFailed() && p.update(10 * MIN, true).mode == MQTTT_STRICT);
}

static void testTimeWait(uint32_t t0)
{
  MqttTlsPolicy p;
  p.begin(true, true, t0);
  MqttTlsDecision d = p.update(t0, false);
  CHECK(d.action == MQTTT_NONE && d.waitingForTime && strcmp(p.stateName(false), "waiting_time") == 0);
  CHECK(p.update(t0 + MQTT_TLS_TIME_WAIT_MS - 1, false).waitingForTime && !p.serverFailed());
  d = p.update(t0 + MQTT_TLS_TIME_WAIT_MS, false);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_PLAIN_FALLBACK && !d.waitingForTime);
  CHECK(p.getReason() == MQTTT_REASON_TIME_LIMIT);
  // No probes while the time is not synced, one as soon as it is
  CHECK(act(p, t0 + MQTT_TLS_TIME_WAIT_MS + 20 * MIN, false) == MQTTT_NONE);
  d = p.update(t0 + MQTT_TLS_TIME_WAIT_MS + 20 * MIN, true);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_STRICT);

  // Fallback off: keep waiting, failure reported
  p.begin(true, false, t0);
  d = p.update(t0 + MQTT_TLS_TIME_WAIT_MS, false);
  CHECK(d.action == MQTTT_NONE && d.waitingForTime && p.serverFailed());

  // Time synced before the limit: no failure, the 45 s count starts at the sync
  p.begin(true, true, t0);
  CHECK(p.update(t0 + 9 * MIN, false).waitingForTime);
  p.onTimeSynced(t0 + 9 * MIN);
  d = p.update(t0 + 9 * MIN, true);
  CHECK(d.action == MQTTT_NONE && d.mode == MQTTT_STRICT && !d.waitingForTime);
  p.onTlsTransportFailure(t0 + 9 * MIN + S);
  CHECK(act(p, t0 + 9 * MIN + MQTT_FAIL_AFTER_MS - 1) == MQTTT_NONE);
  CHECK(act(p, t0 + 9 * MIN + MQTT_FAIL_AFTER_MS) == MQTTT_RECONNECT);
}

int main()
{
  testMigration();
  testPortToggle();
  testErrorText();
  testStrictAndPlainChosen();
  testLenientProbes(1000);
  testLenientProbes(0xFFFFFFFFUL - 30 * S);   // millis wraps during the test
  testProbeTimeoutFromLenient();
  testTransportFallback(1000);
  testTransportFallback(0xFFFFFFFFUL - 20 * S);
  testProbeFromPlainWithCertificateProblem();
  testFallbackOff();
  testTimeWait(1000);
  testTimeWait(0xFFFFFFFFUL - 5 * MIN);
  if( failed ) printf("%d checks failed\n", failed);
  else printf("mqtt_tls_host_test OK\n");
  return failed ? 1 : 0;
}
