// Pure logic for MQTT over TLS, see MqttTls.h and docs/design/2026-12-07-mqtt-tls.md.
#include "MqttTls.h"

#include <stdlib.h>
#include <strings.h>

static const uint32_t probeDelays[MQTT_PROBE_DELAYS] = {
  MQTT_PROBE_DELAY_1_MS, MQTT_PROBE_DELAY_2_MS, MQTT_PROBE_DELAY_3_MS
};

static inline uint32_t elapsed(uint32_t nowMs, uint32_t since)
{
  return (uint32_t) (nowMs - since);
}

static inline bool reached(uint32_t nowMs, uint32_t at)
{
  return (int32_t) (nowMs - at) >= 0;
}

static int parsePort(const char *s)
{
  if( !s || !*s ) return 0;
  char *end = nullptr;
  long v = strtol(s, &end, 10);
  if( *end != '\0' || v < 1 || v > 65535 ) return 0;
  return (int) v;
}

MqttTlsServerConfig mqttTlsMigrate(bool primary, const char *host, const char *port, bool tlsKeyPresent,
                                   bool currentTls, int currentPlainPort, const char *defaultHost)
{
  int p = parsePort(port);
  MqttTlsServerConfig c = { currentTls, p, currentPlainPort, true, false };
  if( tlsKeyPresent ) return c;

  c.migrated = true;
  c.tls = false;
  c.plainPort = p ? p : MQTT_TLS_PLAIN_DEFAULT_PORT;
  if( primary && host && defaultHost && strcasecmp(host, defaultHost) == 0 &&
      (p == MQTT_TLS_LEGACY_PORT_1 || p == MQTT_TLS_LEGACY_PORT_2) ) {
    c.tls = true;
    c.port = MQTT_TLS_DEFAULT_PORT;
  }
  return c;
}

int mqttPortForTlsToggle(bool oldTls, bool newTls, int port)
{
  if( oldTls == newTls ) return port;
  if( !newTls ) return port == MQTT_TLS_DEFAULT_PORT ? MQTT_TLS_PLAIN_DEFAULT_PORT : port;
  return (port == MQTT_TLS_LEGACY_PORT_1 || port == MQTT_TLS_LEGACY_PORT_2) ? MQTT_TLS_DEFAULT_PORT : port;
}

static const int certFlags = MQTT_TLS_BADCERT_EXPIRED | MQTT_TLS_BADCERT_FUTURE | MQTT_TLS_BADCERT_CN_MISMATCH |
                             MQTT_TLS_BADCERT_NOT_TRUSTED;

bool mqttIsCertificateWarning(int verifyFlags)
{
  return (verifyFlags & certFlags) != 0;
}

const char *mqttErrorText(int type, int espErr, int tlsErr, int verifyFlags)
{
  if( verifyFlags & (MQTT_TLS_BADCERT_EXPIRED | MQTT_TLS_BADCERT_FUTURE) ) return "certificate expired / not yet valid";
  if( verifyFlags & MQTT_TLS_BADCERT_CN_MISMATCH ) return "host name mismatch";
  if( verifyFlags & MQTT_TLS_BADCERT_NOT_TRUSTED ) return "certificate not trusted";
  if( type == MQTT_TLS_ERR_TYPE_CONNECTION_REFUSED ) return "connection refused";
  if( type == MQTT_TLS_ERR_TYPE_TCP_TRANSPORT ) {
    if( tlsErr != 0 || espErr == MQTT_TLS_ESP_ERR_HANDSHAKE_FAILED ) return "TLS handshake failed";
    return "TCP error";
  }
  return "";
}

void MqttTlsPolicy::begin(bool wanted, bool fallback, uint32_t nowMs)
{
  tlsWanted = wanted;
  fallbackEnabled = fallback;
  mode = baseMode = wanted ? MQTTT_STRICT : MQTTT_PLAIN_CHOSEN;
  reason = MQTTT_REASON_NONE;
  connected = false;
  probing = false;
  transportError = false;
  pendingReconnect = false;
  attempt = 0;
  retryPending = false;
  retryAt = nowMs;
  failed = false;
  probeIndex = 0;
  verifyFlags = 0;
  noConnSince = nowMs;
  waitSince = nowMs;
  probeStartedAt = nowMs;
  nextProbeAt = nowMs;
}

bool MqttTlsPolicy::isWaiting(bool timeSynced) const
{
  return tlsWanted && mode == MQTTT_STRICT && !probing && !connected && !timeSynced;
}

// Lenient or plain fallback: strict is probed again from the first delay on
void MqttTlsPolicy::enterBase(MqttTlsMode newMode, MqttTlsReason newReason, uint32_t nowMs)
{
  mode = baseMode = newMode;
  reason = newReason;
  probing = false;
  transportError = false;
  pendingReconnect = true;
  attempt = 0;
  retryPending = false;
  failed = false;
  probeIndex = 0;
  noConnSince = nowMs;
  nextProbeAt = nowMs + probeDelays[0];
}

void MqttTlsPolicy::endProbe(MqttTlsMode newMode, uint32_t nowMs)
{
  probing = false;
  mode = baseMode = newMode;
  transportError = false;
  pendingReconnect = true;
  attempt = 0;
  retryPending = false;
  noConnSince = nowMs;
  if( probeIndex < MQTT_PROBE_DELAYS - 1 ) probeIndex++;
  nextProbeAt = nowMs + probeDelays[probeIndex];
}

void MqttTlsPolicy::onConnected(uint32_t nowMs)
{
  (void) nowMs;
  connected = true;
  transportError = false;
  attempt = 0;
  retryPending = false;
  failed = false;
  if( probing ) {
    probing = false;
    mode = baseMode = MQTTT_STRICT;
    reason = MQTTT_REASON_NONE;
    verifyFlags = 0;
    probeIndex = 0;
  } else if( mode == MQTTT_STRICT ) {
    reason = MQTTT_REASON_NONE;
    verifyFlags = 0;
  }
}

void MqttTlsPolicy::onDisconnected(uint32_t nowMs)
{
  if( connected ) {
    noConnSince = nowMs;
    waitSince = nowMs;
  }
  connected = false;
}

void MqttTlsPolicy::onTlsCertificateFailure(int flags, uint32_t nowMs)
{
  if( !mqttIsCertificateWarning(flags) ) {
    onTlsTransportFailure(nowMs);
    return;
  }
  if( mode != MQTTT_STRICT ) return;
  verifyFlags = flags;
  if( probing ) {
    // TLS works on the server, so a probe from plain fallback continues lenient
    endProbe(baseMode == MQTTT_PLAIN_FALLBACK ? MQTTT_LENIENT : baseMode, nowMs);
    reason = MQTTT_REASON_CERTIFICATE;
    return;
  }
  enterBase(MQTTT_LENIENT, MQTTT_REASON_CERTIFICATE, nowMs);
}

void MqttTlsPolicy::onTlsTransportFailure(uint32_t nowMs)
{
  if( mode == MQTTT_PLAIN_CHOSEN || mode == MQTTT_PLAIN_FALLBACK ) return;
  transportError = true;
  if( attempt < MQTT_TLS_ATTEMPTS ) attempt++;
  if( attempt < MQTT_TLS_ATTEMPTS ) {
    retryPending = true;
    retryAt = nowMs + MQTT_TLS_ATTEMPT_GAP_MS;
    return;
  }
  // Third failed attempt: the round ends now, not after MQTT_FAIL_AFTER_MS
  retryPending = false;
  if( probing ) endProbe(baseMode, nowMs);
  else transportFailed(MQTTT_REASON_NO_TLS, nowMs);
}

void MqttTlsPolicy::onTimeSynced(uint32_t nowMs)
{
  if( tlsWanted && mode == MQTTT_STRICT && !probing && !connected ) noConnSince = nowMs;
}

void MqttTlsPolicy::transportFailed(MqttTlsReason why, uint32_t nowMs)
{
  if( fallbackEnabled ) enterBase(MQTTT_PLAIN_FALLBACK, why, nowMs);
  else {
    reason = why;
    failed = true;
  }
}

MqttTlsDecision MqttTlsPolicy::update(uint32_t nowMs, bool timeSynced)
{
  bool waiting = isWaiting(timeSynced);

  // Next TLS attempt in the same mode (also during a probe)
  if( !waiting && retryPending && !connected && reached(nowMs, retryAt) ) {
    retryPending = false;
    pendingReconnect = true;
  }

  if( waiting ) {
    if( elapsed(nowMs, waitSince) >= MQTT_TLS_TIME_WAIT_MS ) {
      transportFailed(MQTTT_REASON_TIME_LIMIT, nowMs);
      waiting = isWaiting(timeSynced);
    }
  } else if( probing ) {
    if( !connected && elapsed(nowMs, probeStartedAt) >= MQTT_PROBE_TIMEOUT_MS ) {
      MqttTlsMode back = baseMode;
      endProbe(back, nowMs);
    }
  } else if( (mode == MQTTT_LENIENT || mode == MQTTT_PLAIN_FALLBACK) && timeSynced && reached(nowMs, nextProbeAt) ) {
    probing = true;
    probeStartedAt = nowMs;
    connected = false;
    transportError = false;
    attempt = 0;
    retryPending = false;
    mode = MQTTT_STRICT;
    pendingReconnect = true;
  }

  MqttTlsDecision d = { pendingReconnect ? MQTTT_RECONNECT : MQTTT_NONE, mode, waiting };
  pendingReconnect = false;
  return d;
}

const char *MqttTlsPolicy::stateName(bool timeSynced) const
{
  if( isWaiting(timeSynced) ) return "waiting_time";
  MqttTlsMode shown = probing ? baseMode : mode;
  switch( shown ) {
    case MQTTT_LENIENT:        return "tls_unverified";
    case MQTTT_PLAIN_CHOSEN:   return "plain";
    case MQTTT_PLAIN_FALLBACK: return "plain_fallback";
    default:                   return "tls_verified";
  }
}
