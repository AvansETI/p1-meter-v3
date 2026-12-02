// Pure logic of the web interface, see WebLogic.h.
#include "WebLogic.h"

#include <stdio.h>
#include <string.h>

static bool printableText(const char *s, size_t maxLen, size_t minLen)
{
  if( s == NULL ) return false;
  size_t n = strlen(s);
  if( n < minLen || n > maxLen ) return false;
  for( size_t i = 0; i < n; i++ ) {
    unsigned char c = (unsigned char) s[i];
    if( c < 0x20 || c == 0x7F ) return false;
  }
  return true;
}

bool webParseUint(const char *text, long *value)
{
  if( text == NULL || text[0] == '\0' || strlen(text) > 9 ) return false;
  long v = 0;
  for( const char *p = text; *p; p++ ) {
    if( *p < '0' || *p > '9' ) return false;
    v = v * 10 + ( *p - '0' );
  }
  *value = v;
  return true;
}

bool webValidDnsAddress(const char *text)
{
  if( text == NULL ) return false;
  unsigned parts[4];
  int n = 0;
  const char *p = text;
  while( n < 4 ) {
    if( *p < '0' || *p > '9' ) return false;
    unsigned v = 0;
    int digits = 0;
    while( *p >= '0' && *p <= '9' ) {
      v = v * 10 + (unsigned) ( *p - '0' );
      if( ++digits > 3 || v > 255 ) return false;
      p++;
    }
    parts[n++] = v;
    if( n < 4 ) {
      if( *p != '.' ) return false;
      p++;
    }
  }
  if( *p != '\0' ) return false;
  bool allZero = ( parts[0] | parts[1] | parts[2] | parts[3] ) == 0;
  bool allOnes = parts[0] == 255 && parts[1] == 255 && parts[2] == 255 && parts[3] == 255;
  return !allZero && !allOnes;
}

bool webValidTcpPort(long port)
{
  return port >= WEB_TCP_PORT_MIN && port <= WEB_TCP_PORT_MAX && port != 80;
}

bool webValidBaud(long baud)
{
  return baud == 115200 || baud == 9600;
}

bool webValidSsid(const char *ssid)
{
  return ssid != NULL && strlen(ssid) >= 1 && strlen(ssid) <= WEB_SSID_MAX;
}

bool webValidWifiPassword(const char *pw)
{
  if( pw == NULL ) return false;
  size_t n = strlen(pw);
  return n == 0 || ( n >= WEB_WIFI_PASSWORD_MIN && n <= WEB_WIFI_PASSWORD_MAX );
}

bool webValidPassword(const char *pw)
{
  return pw != NULL && strlen(pw) >= WEB_PASSWORD_MIN && strlen(pw) <= WEB_PASSWORD_MAX;
}

bool webValidMqttHost(const char *host)
{
  if( host == NULL ) return false;
  size_t n = strlen(host);
  if( n < 1 || n > WEB_MQTT_HOST_MAX ) return false;
  for( size_t i = 0; i < n; i++ ) {
    char c = host[i];
    bool ok = ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) ||
              c == '.' || c == '-' || c == '_';
    if( !ok ) return false;
  }
  return true;
}

bool webValidMqttPort(long port)
{
  return port >= 1 && port <= 65535;
}

bool webValidMqttUser(const char *user)
{
  return printableText(user, WEB_MQTT_USER_MAX, 0);
}

bool webValidMqttPassword(const char *pw)
{
  return printableText(pw, WEB_MQTT_PASSWORD_MAX, 0);
}

bool webValidChannel(const char *channel)
{
  return channel != NULL && ( strcmp(channel, "stable") == 0 || strcmp(channel, "prerelease") == 0 );
}

uint32_t webLoginDelaySeconds(uint32_t failures)
{
  if( failures < WEB_LOGIN_FREE_FAILURES ) return 0;
  uint32_t shift = failures - WEB_LOGIN_FREE_FAILURES;
  if( shift >= 5 ) return WEB_LOGIN_DELAY_MAX_S; // 30 s << 5 is already above the maximum
  uint32_t s = (uint32_t) WEB_LOGIN_DELAY_BASE_S << shift;
  return ( s > WEB_LOGIN_DELAY_MAX_S ) ? WEB_LOGIN_DELAY_MAX_S : s;
}

uint32_t webLoginRetryAfter(const WebLoginState *state, uint32_t nowS)
{
  uint32_t delay = webLoginDelaySeconds(state->failures);
  if( delay == 0 ) return 0;
  uint32_t elapsed = nowS - state->lastFailureS;
  return ( elapsed >= delay ) ? 0 : delay - elapsed;
}

void webLoginFailure(WebLoginState *state, uint32_t nowS)
{
  // Failures older than the window do not count, unless the delay phase has started
  if( state->failures > 0 && state->failures < WEB_LOGIN_FREE_FAILURES &&
      nowS - state->firstFailureS >= WEB_LOGIN_WINDOW_S ) {
    state->failures = 0;
  }
  if( state->failures == 0 ) state->firstFailureS = nowS;
  if( state->failures < 1000 ) state->failures++;
  state->lastFailureS = nowS;
}

void webLoginSuccess(WebLoginState *state)
{
  state->failures = 0;
  state->firstFailureS = 0;
  state->lastFailureS = 0;
}

bool webConstTimeEqual(const uint8_t *a, size_t aLen, const uint8_t *b, size_t bLen)
{
  uint8_t diff = ( aLen != bLen ) ? 1 : 0;
  size_t n = ( aLen < bLen ) ? aLen : bLen;
  for( size_t i = 0; i < n; i++ ) diff |= a[i] ^ b[i];
  return diff == 0;
}

bool webCsrfOk(const char *expected, const char *header)
{
  if( expected == NULL || header == NULL || expected[0] == '\0' || header[0] == '\0' ) return false;
  return webConstTimeEqual((const uint8_t *) expected, strlen(expected),
                           (const uint8_t *) header, strlen(header));
}

static char lower(char c)
{
  return ( c >= 'A' && c <= 'Z' ) ? c + ( 'a' - 'A' ) : c;
}

bool webOriginOk(const char *origin, const char *host)
{
  if( origin == NULL || origin[0] == '\0' ) return true;
  if( host == NULL || host[0] == '\0' ) return false;

  const char *p;
  if( strncmp(origin, "http://", 7) == 0 ) p = origin + 7;
  else if( strncmp(origin, "https://", 8) == 0 ) p = origin + 8;
  else return false; // Includes "null"

  size_t n = strlen(p);
  size_t h = strlen(host);
  if( n != h || n == 0 ) return false;
  for( size_t i = 0; i < n; i++ ) {
    if( lower(p[i]) != lower(host[i]) ) return false;
  }
  return true;
}

static void toHex(char *out, const uint8_t *bytes, size_t n)
{
  static const char digits[] = "0123456789abcdef";
  for( size_t i = 0; i < n; i++ ) {
    out[2 * i] = digits[bytes[i] >> 4];
    out[2 * i + 1] = digits[bytes[i] & 0x0F];
  }
  out[2 * n] = '\0';
}

static bool sessionExpired(const WebSession *s, uint32_t nowS)
{
  return nowS - s->lastSeenS >= WEB_SESSION_IDLE_S;
}

void webSessionInit(WebSessionTable *table)
{
  memset(table, 0, sizeof(*table));
}

WebSession *webSessionCreate(WebSessionTable *table, uint32_t nowS, const uint8_t *random)
{
  WebSession *slot = NULL;
  for( int i = 0; i < WEB_SESSION_MAX; i++ ) {
    WebSession *s = &table->sessions[i];
    if( s->used && sessionExpired(s, nowS) ) s->used = false;
    if( !s->used && slot == NULL ) slot = s;
  }
  if( slot == NULL ) { // Full: drop the oldest
    slot = &table->sessions[0];
    for( int i = 1; i < WEB_SESSION_MAX; i++ ) {
      if( table->sessions[i].seq < slot->seq ) slot = &table->sessions[i];
    }
  }
  slot->used = true;
  slot->seq = ++table->nextSeq;
  slot->lastSeenS = nowS;
  toHex(slot->token, random, WEB_TOKEN_BYTES);
  toHex(slot->csrf, random + WEB_TOKEN_BYTES, WEB_TOKEN_BYTES);
  return slot;
}

WebSession *webSessionFind(WebSessionTable *table, const char *token, uint32_t nowS)
{
  if( token == NULL || strlen(token) != WEB_TOKEN_HEX_SIZE - 1 ) return NULL;
  WebSession *found = NULL;
  for( int i = 0; i < WEB_SESSION_MAX; i++ ) {
    WebSession *s = &table->sessions[i];
    if( !s->used ) continue;
    if( sessionExpired(s, nowS) ) {
      s->used = false;
      continue;
    }
    if( webConstTimeEqual((const uint8_t *) s->token, WEB_TOKEN_HEX_SIZE - 1,
                          (const uint8_t *) token, WEB_TOKEN_HEX_SIZE - 1) ) {
      found = s;
    }
  }
  if( found != NULL ) found->lastSeenS = nowS;
  return found;
}

void webSessionRemove(WebSessionTable *table, const char *token)
{
  if( token == NULL ) return;
  for( int i = 0; i < WEB_SESSION_MAX; i++ ) {
    WebSession *s = &table->sessions[i];
    if( s->used && strcmp(s->token, token) == 0 ) s->used = false;
  }
}

void webSessionClear(WebSessionTable *table)
{
  for( int i = 0; i < WEB_SESSION_MAX; i++ ) table->sessions[i].used = false;
}

size_t webJsonOk(char *buf, size_t size)
{
  int n = snprintf(buf, size, "{\"ok\":true}");
  return ( n < 0 || (size_t) n >= size ) ? 0 : (size_t) n;
}

size_t webJsonError(char *buf, size_t size, const char *error, uint32_t retryAfterS)
{
  if( size == 0 ) return 0;
  size_t o = 0;
  const char *head = "{\"ok\":false,\"error\":\"";
  for( const char *p = head; *p && o + 1 < size; p++ ) buf[o++] = *p;
  for( const char *p = error ? error : ""; *p && o + 7 < size; p++ ) {
    unsigned char c = (unsigned char) *p;
    if( c == '"' || c == '\\' ) {
      buf[o++] = '\\';
      buf[o++] = (char) c;
    } else if( c < 0x20 ) {
      o += snprintf(buf + o, size - o, "\\u%04x", c);
    } else {
      buf[o++] = (char) c;
    }
  }
  if( retryAfterS > 0 ) {
    o += snprintf(buf + o, size - o, "\",\"retry_after\":%u}", (unsigned) retryAfterS);
  } else {
    o += snprintf(buf + o, size - o, "\"}");
  }
  if( o >= size ) { // Truncated: keep valid JSON
    snprintf(buf, size, "{\"ok\":false}");
    return strlen(buf);
  }
  return o;
}

WebWifiPhase webWifiNext(WebWifiPhase phase, WebWifiEvent event)
{
  switch( phase ) {
    case WEB_WIFI_IDLE:
      return ( event == WEB_WIFI_EV_START ) ? WEB_WIFI_PENDING : phase;
    case WEB_WIFI_PENDING:
      return ( event == WEB_WIFI_EV_SETTLED ) ? WEB_WIFI_TRYING_NEW : phase;
    case WEB_WIFI_TRYING_NEW:
      if( event == WEB_WIFI_EV_CONNECTED ) return WEB_WIFI_IDLE;
      return ( event == WEB_WIFI_EV_TIMEOUT ) ? WEB_WIFI_RESTORING_OLD : phase;
    case WEB_WIFI_RESTORING_OLD:
      if( event == WEB_WIFI_EV_CONNECTED ) return WEB_WIFI_IDLE;
      return ( event == WEB_WIFI_EV_TIMEOUT ) ? WEB_WIFI_GIVE_UP : phase;
    default:
      return phase;
  }
}
