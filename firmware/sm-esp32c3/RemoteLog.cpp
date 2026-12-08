#include "RemoteLog.h"

#include <stdio.h>
#include <string.h>

static const char *const LEVEL_NAMES[] = { "debug", "info", "warning", "error" };

const char *remoteLogLevelName(int level)
{
  return ( level >= 0 && level <= 3 ) ? LEVEL_NAMES[level] : "error";
}

bool remoteLogLevelFromName(const char *name, int *level)
{
  if( name == NULL ) return false;
  for( int i = 0; i < 4; i++ ) {
    if( strcmp(name, LEVEL_NAMES[i]) == 0 ) {
      if( level != NULL ) *level = i;
      return true;
    }
  }
  return false;
}

// Length of a dotted IPv4 address (four groups of 1-3 digits, each <= 255) at text, 0 = none
static size_t ipv4Length(const char *text)
{
  size_t pos = 0;
  for( int group = 0; group < 4; group++ ) {
    if( group > 0 ) {
      if( text[pos] != '.' ) return 0;
      pos++;
    }
    int digits = 0, value = 0;
    while( text[pos] >= '0' && text[pos] <= '9' && digits < 3 ) {
      value = value * 10 + ( text[pos] - '0' );
      pos++;
      digits++;
    }
    if( digits == 0 || value > 255 ) return 0;
  }
  if( text[pos] >= '0' && text[pos] <= '9' ) return 0; // More digits: not an address
  return pos;
}

void remoteLogSanitize(const char *in, char *out, size_t outSize)
{
  if( out == NULL || outSize == 0 ) return;
  size_t o = 0;
  if( in != NULL ) {
    for( size_t i = 0; in[i] != '\0' && o + 1 < outSize; ) {
      bool boundary = ( i == 0 ) || !( in[i - 1] >= '0' && in[i - 1] <= '9' ) ;
      size_t len = boundary ? ipv4Length(in + i) : 0;
      if( len > 0 ) {
        const char *repl = "<ip>";
        for( size_t r = 0; repl[r] != '\0' && o + 1 < outSize; r++ ) out[o++] = repl[r];
        i += len;
      } else {
        out[o++] = in[i++];
      }
    }
  }
  out[o] = '\0';
}

// Appends text JSON escaped; stops (returns false) when it does not fit
static bool appendEscaped(char *out, size_t outSize, size_t *pos, const char *text)
{
  for( ; *text != '\0'; text++ ) {
    unsigned char c = (unsigned char) *text;
    char piece[8];
    size_t n;
    if( c == '"' || c == '\\' ) {
      piece[0] = '\\'; piece[1] = (char) c; n = 2;
    } else if( c < 0x20 ) {
      n = (size_t) snprintf(piece, sizeof(piece), "\\u%04x", c);
    } else {
      piece[0] = (char) c; n = 1;
    }
    if( *pos + n + 1 > outSize ) return false;
    memcpy(out + *pos, piece, n);
    *pos += n;
  }
  return true;
}

size_t remoteLogBuildPayload(char *out, size_t outSize, const char *signature, int level, const char *message,
                             uint32_t uptimeMs, uint32_t timestamp, const char *fw)
{
  if( out == NULL || outSize == 0 ) return 0;
  char clean[REMOTE_LOG_MESSAGE_MAX * 2];
  remoteLogSanitize(message, clean, sizeof(clean));

  // Everything after the message, so the room needed for it can be reserved
  char tail[96];
  int tailLen;
  if( timestamp != 0 ) {
    tailLen = snprintf(tail, sizeof(tail), "\",\"uptime_ms\":%lu,\"timestamp\":%lu,\"fw\":\"", (unsigned long) uptimeMs,
                       (unsigned long) timestamp);
  } else {
    tailLen = snprintf(tail, sizeof(tail), "\",\"uptime_ms\":%lu,\"fw\":\"", (unsigned long) uptimeMs);
  }
  if( tailLen < 0 || (size_t) tailLen >= sizeof(tail) ) return 0;

  size_t pos = 0;
  int n = snprintf(out, outSize, "{\"log\":{\"signature\":\"");
  if( n < 0 || (size_t) n >= outSize ) return 0;
  pos = (size_t) n;
  if( !appendEscaped(out, outSize, &pos, signature != NULL ? signature : "") ) return 0;
  n = snprintf(out + pos, outSize - pos, "\",\"level\":\"%s\",\"message\":\"", remoteLogLevelName(level));
  if( n < 0 || (size_t) n >= outSize - pos ) return 0;
  pos += (size_t) n;

  // Reserve the tail, the firmware version (escaped, worst case 6 bytes per character) and "}}"
  size_t fwLen = fw != NULL ? strlen(fw) : 0;
  size_t reserve = (size_t) tailLen + fwLen * 6 + 3 + 1;
  if( pos + reserve > outSize ) return 0;
  appendEscaped(out, outSize - reserve, &pos, clean); // The message is shortened when it does not fit
  memcpy(out + pos, tail, (size_t) tailLen);
  pos += (size_t) tailLen;
  if( !appendEscaped(out, outSize - 3, &pos, fw != NULL ? fw : "") ) return 0;
  out[pos++] = '"';
  out[pos++] = '}';
  out[pos++] = '}';
  out[pos] = '\0';
  return pos;
}

bool RemoteLogLimiter::allow(uint32_t nowMs)
{
  uint32_t elapsed = nowMs - refilledMs;
  if( tokens < REMOTE_LOG_BURST && elapsed >= REMOTE_LOG_INTERVAL_MS ) {
    uint32_t add = elapsed / REMOTE_LOG_INTERVAL_MS;
    tokens = (uint8_t) ( tokens + add > REMOTE_LOG_BURST ? REMOTE_LOG_BURST : tokens + add );
    refilledMs += add * REMOTE_LOG_INTERVAL_MS;
  } else if( tokens >= REMOTE_LOG_BURST ) {
    refilledMs = nowMs;
  }
  if( tokens == 0 ) return false;
  tokens--;
  return true;
}
