// Pure logic of the remote event log (docs/design/2026-12-08-remote-log.md, issue #82): level names,
// removal of network details, JSON payload and rate limit. No Arduino or ESP-IDF dependency, so it runs
// in the host test tests/remote_log_host_test.cpp.
#pragma once

#include <stdint.h>
#include <stddef.h>
#include "LogFormat.h"

#define REMOTE_LOG_PAYLOAD_MAX   448   // Maximum size of a published log message (bytes, with terminator)
#define REMOTE_LOG_MESSAGE_MAX   LOG_MESSAGE_SIZE
#define REMOTE_LOG_BURST         3     // Messages that may follow each other without a pause
#define REMOTE_LOG_INTERVAL_MS   2000  // After the burst: one message per interval
#define REMOTE_LOG_DATA_GRACE_MS 500   // No log message this soon after a data message (data has priority)
#define SEND_GAP_MS              250   // Between sends that would follow each other directly (#130)

// Level numbers: 0 debug, 1 info, 2 warning, 3 error (same order as ENUM_SM_LOG_LEVEL)
const char *remoteLogLevelName(int level);                  // "debug".."error", "error" when out of range
bool remoteLogLevelFromName(const char *name, int *level);  // false when the name is unknown

// WiFi name in a log message (#96): the caller wraps it in these markers, the log stores the message without
// them and remembers where the name is. Locally the name is shown; published messages get the placeholder.
#define REMOTE_LOG_SSID_BEGIN       "\x01"
#define REMOTE_LOG_SSID_END         "\x02"
#define REMOTE_LOG_SSID_PLACEHOLDER "<wifi ssid>"

// Removes the markers from message in place. start/len = the marked span (len 0 = none, also when empty).
// A message cut off before the end marker has its span run to the end.
void remoteLogExtractSsid(char *message, uint8_t *start, uint8_t *len);

// Copies in to out with the span (start, len) replaced by the placeholder; len 0 copies unchanged.
void remoteLogRedactSsid(const char *in, uint8_t start, uint8_t len, char *out, size_t outSize);

// Remembers an address of the kit's own network (IP, gateway), also when it is a public one
void remoteLogRememberOwn(const char *address);

// Copies in to out and replaces private, local and own IPv4 addresses with "<ip>" and MAC addresses with "<mac>".
// Public server addresses (NTP, MQTT) stay readable (#126). out is always terminated.
void remoteLogSanitize(const char *in, char *out, size_t outSize);

// Builds {"log":{"signature":..,"level":..,"message":..,"uptime_ms":..,["timestamp":..,]"fw":..}}.
// timestamp = 0 is left out. The message is sanitised and JSON escaped; it is shortened (not the
// structure) when the result would not fit. Returns the length, 0 when even the fixed part does not fit.
size_t remoteLogBuildPayload(char *out, size_t outSize, const char *signature, int level, const char *message,
                             uint32_t uptimeMs, uint32_t timestamp, const char *fw);

// Token bucket: REMOTE_LOG_BURST messages SEND_GAP_MS apart, then one per REMOTE_LOG_INTERVAL_MS
struct RemoteLogLimiter {
  uint8_t tokens = REMOTE_LOG_BURST;
  uint32_t refilledMs = 0;
  bool sent = false;
  uint32_t sentMs = 0;
  bool allow(uint32_t nowMs);
};
