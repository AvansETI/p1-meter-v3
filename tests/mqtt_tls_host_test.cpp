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

#define GAP MQTT_TLS_ATTEMPT_GAP_MS

// Three failed TLS attempts, each new attempt 5 s after the previous failure and failing 1 s later.
// Returns the time of the third failure; the decision (fallback or failure) follows from update().
static uint32_t failRound(MqttTlsPolicy &p, uint32_t t)
{
  p.onTlsTransportFailure(t);
  CHECK(p.retryingAttempt() == 1);
  CHECK(act(p, t + GAP - 1) == MQTTT_NONE);
  t += GAP;
  CHECK(act(p, t) == MQTTT_RECONNECT);
  t += S;
  p.onTlsTransportFailure(t);
  CHECK(p.retryingAttempt() == 2);
  CHECK(act(p, t + GAP - 1) == MQTTT_NONE);
  t += GAP;
  CHECK(act(p, t) == MQTTT_RECONNECT);
  t += S;
  p.onTlsTransportFailure(t);
  CHECK(p.retryingAttempt() == 0);
  return t;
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
  uint32_t t = failRound(p, t0 + 1 * S);
  MqttTlsDecision d = p.update(t, true); // Third failed attempt: fallback at once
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
  uint32_t t = failRound(p, 0);
  p.update(t, true);
  t += 5 * MIN;
  CHECK(act(p, t) == MQTTT_RECONNECT);
  p.onTlsCertificateFailure(MQTT_TLS_BADCERT_EXPIRED, t + S);
  MqttTlsDecision d = p.update(t + S, true);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_LENIENT);
}

static void testFallbackOff()
{
  MqttTlsPolicy p;
  p.begin(true, false, 0);
  uint32_t t = failRound(p, 1 * S);
  MqttTlsDecision d = p.update(t, true);
  CHECK(d.action == MQTTT_NONE && d.mode == MQTTT_STRICT && p.serverFailed());
  p.onConnected(t + S);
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
  CHECK(act(p, t0 + 9 * MIN + S + GAP - 1) == MQTTT_NONE);
  CHECK(act(p, t0 + 9 * MIN + S + GAP) == MQTTT_RECONNECT);
}


// #127: success on the second or third attempt keeps TLS and resets the counter
static void testAttemptsSucceed(uint32_t t0)
{
  MqttTlsPolicy p;
  p.begin(true, true, t0);
  p.onTlsTransportFailure(t0 + S);
  CHECK(act(p, t0 + S + GAP) == MQTTT_RECONNECT);
  p.onConnected(t0 + S + GAP + S);
  CHECK(strcmp(p.stateName(true), "tls_verified") == 0 && p.retryingAttempt() == 0);
  CHECK(act(p, t0 + 10 * MIN) == MQTTT_NONE);

  // After a disconnect the counter starts at 1 again: two failures and a success on the third attempt
  uint32_t t = t0 + 10 * MIN;
  p.onDisconnected(t);
  p.onTlsTransportFailure(t + S);
  CHECK(act(p, t + S + GAP) == MQTTT_RECONNECT);
  p.onTlsTransportFailure(t + 2 * S + GAP);
  CHECK(act(p, t + 2 * S + 2 * GAP) == MQTTT_RECONNECT);
  p.onConnected(t + 3 * S + 2 * GAP);
  CHECK(strcmp(p.stateName(true), "tls_verified") == 0 && p.retryingAttempt() == 0);
  p.onDisconnected(t + 20 * S);
  p.onTlsTransportFailure(t + 21 * S);
  CHECK(p.retryingAttempt() == 1); // Not 3: the counter was reset by the connection
}

// A certificate warning and a refused login are no failed attempt
static void testAttemptsNotCounted()
{
  MqttTlsPolicy p;
  p.begin(true, true, 0);
  p.onTlsCertificateFailure(MQTT_TLS_BADCERT_NOT_TRUSTED, S);
  MqttTlsDecision d = p.update(S, true);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_LENIENT && p.retryingAttempt() == 0);
  CHECK(act(p, 10 * MIN) == MQTTT_RECONNECT); // The probe, no retry
  p.begin(true, true, 0);
  CHECK(act(p, 5 * MIN) == MQTTT_NONE && p.retryingAttempt() == 0); // Refused login reports nothing
}

// A probe from the fallback gets its own three attempts; a failing round returns to the fallback
static void testProbeAttempts()
{
  MqttTlsPolicy p;
  p.begin(true, true, 0);
  uint32_t t = failRound(p, S);
  p.update(t, true);
  p.onConnected(t + S);
  uint32_t at = t + 5 * MIN;
  CHECK(act(p, at) == MQTTT_RECONNECT && p.isProbing());
  p.onDisconnected(at);
  p.onTlsTransportFailure(at + 1 * S);
  CHECK(p.isProbing() && p.retryingAttempt() == 1);
  CHECK(act(p, at + 1 * S + GAP) == MQTTT_RECONNECT && p.isProbing());
  p.onTlsTransportFailure(at + 2 * S + GAP);
  CHECK(p.isProbing() && p.retryingAttempt() == 2);
  // The probe timeout (15 s) is shorter than three attempts that take their time: back to the fallback
  MqttTlsDecision d = p.update(at + MQTT_PROBE_TIMEOUT_MS, true);
  CHECK(d.action == MQTTT_RECONNECT && d.mode == MQTTT_PLAIN_FALLBACK && !p.isProbing());
  CHECK(p.retryingAttempt() == 0);

  // Next probe: the counter starts at 1 again
  uint32_t next = at + MQTT_PROBE_TIMEOUT_MS + 10 * MIN;
  CHECK(act(p, next) == MQTTT_RECONNECT && p.isProbing());
  p.onTlsTransportFailure(next + S);
  CHECK(p.retryingAttempt() == 1);

  // Three quick failures in a probe end it at once
  p.onDisconnected(next);
  CHECK(act(p, next + S + GAP) == MQTTT_RECONNECT);
  p.onTlsTransportFailure(next + S + GAP + 1);
  CHECK(act(p, next + S + 2 * GAP + 1) == MQTTT_RECONNECT);
  p.onTlsTransportFailure(next + S + 2 * GAP + 2);
  d = p.update(next + S + 2 * GAP + 2, true);
  CHECK(d.mode == MQTTT_PLAIN_FALLBACK && !p.isProbing());
}

// Plain modes ignore a TCP error
static void testPlainIgnoresFailures()
{
  MqttTlsPolicy p;
  p.begin(false, true, 0);
  p.onTlsTransportFailure(S);
  CHECK(p.retryingAttempt() == 0 && act(p, 10 * MIN) == MQTTT_NONE);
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
  testAttemptsSucceed(1000);
  testAttemptsSucceed(0xFFFFFFFFUL - 20 * S);
  testAttemptsNotCounted();
  testProbeAttempts();
  testPlainIgnoresFailures();
  testTimeWait(1000);
  testTimeWait(0xFFFFFFFFUL - 5 * MIN);
  if( failed ) printf("%d checks failed\n", failed);
  else printf("mqtt_tls_host_test OK\n");
  return failed ? 1 : 0;
}
