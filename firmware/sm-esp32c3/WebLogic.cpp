// Pure logic of the web interface, see WebLogic.h.
#include "WebLogic.h"
#include "OtaVersion.h"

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
  return baud == 115200 || baud == 9600 || baud == 0;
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

// Primary and secondary server may not be the same host and port; host names are case-insensitive
bool webMqttServersDistinct(const char *host1, long port1, const char *host2, long port2)
{
  if( port1 != port2 ) return true;
  if( host1 == NULL || host2 == NULL ) return host1 != host2;
  for( ; *host1 != '\0' && *host2 != '\0'; host1++, host2++ ) {
    char a = *host1, b = *host2;
    if( a >= 'A' && a <= 'Z' ) a = (char) ( a + 'a' - 'A' );
    if( b >= 'A' && b <= 'Z' ) b = (char) ( b + 'a' - 'A' );
    if( a != b ) return true;
  }
  return *host1 != *host2;
}

bool webValidChannel(const char *channel)
{
  return otaChannelValid(channel);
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

bool webParseMeterIdent(const char *telegram, char *code, char *model)
{
  code[0] = '\0';
  model[0] = '\0';
  if( telegram == NULL || telegram[0] != '/' ) return false;
  const char *p = telegram + 1;
  for( int i = 0; i < 3; i++ ) { // Three letters
    char ch = p[i];
    bool letter = ( ch >= 'A' && ch <= 'Z' ) || ( ch >= 'a' && ch <= 'z' );
    if( !letter ) return false;
    code[i] = ch;
  }
  code[3] = '\0';
  p += 4;                         // Skip the 3 letters and the baud rate character
  if( p[-1] == '\0' ) { code[0] = '\0'; return false; }
  if( *p == '\\' ) {              // "\2" marker of the enhanced identification
    p++;
    if( *p >= '0' && *p <= '9' ) p++;
  }
  size_t n = 0;
  while( p[n] != '\0' && p[n] != '\r' && p[n] != '\n' && n < WEB_METER_MODEL_SIZE - 1 ) {
    unsigned char ch = (unsigned char) p[n];
    model[n] = ( ch >= 0x20 && ch < 0x7f ) ? (char) ch : '?';
    n++;
  }
  model[n] = '\0';
  return true;
}

const char *webMeterBrand(const char *code)
{
  static const struct { const char *id; const char *brand; } brands[] = {
    { "ISK", "Iskra" }, { "KFM", "Kaifa" }, { "KMP", "Kamstrup" }, { "LGF", "Landis+Gyr" },
  };
  if( code == NULL || strlen(code) != 3 ) return NULL;
  char up[4];
  for( int i = 0; i < 3; i++ ) up[i] = ( code[i] >= 'a' && code[i] <= 'z' ) ? (char) (code[i] - 32) : code[i];
  up[3] = '\0';
  for( size_t i = 0; i < sizeof(brands) / sizeof(brands[0]); i++ ) {
    if( strcmp(up, brands[i].id) == 0 ) return brands[i].brand;
  }
  return NULL;
}

void webHhInit(WebHourHistory *q)
{
  memset(q, 0, sizeof(*q));
}

static void hhPush(WebHourHistory *q, int32_t cons, int32_t prod)
{
  if( q->count == WEB_HH_SIZE ) {
    memmove(q->cons, q->cons + 1, (WEB_HH_SIZE - 1) * sizeof(q->cons[0]));
    memmove(q->prod, q->prod + 1, (WEB_HH_SIZE - 1) * sizeof(q->prod[0]));
    q->first++;
    q->count--;
  }
  q->cons[q->count] = cons;
  q->prod[q->count] = prod;
  q->count++;
}

void webHhUpdate(WebHourHistory *q, uint32_t unixS, uint32_t consWh, uint32_t prodWh)
{
  if( unixS == 0 ) return;
  uint32_t hour = unixS / 3600;
  uint32_t running = q->first + q->count;
  if( q->started && hour < running && running * 3600u - unixS <= 60 ) return;  // Small clock correction back: keep
  if( !q->started || hour < running ) {   // First telegram, or the clock stepped back: start again
    webHhInit(q);
    q->started = true;
    q->partialFirst = true;
    q->first = hour;
    q->startCons = consWh;
    q->startProd = prodWh;
    return;
  }
  if( hour == running ) return;
  if( hour - running > WEB_HH_SIZE ) {                 // Longer ago than the window: all gaps
    q->count = 0;
    q->first = hour - WEB_HH_SIZE;
    for( int i = 0; i < WEB_HH_SIZE; i++ ) hhPush(q, WEB_HH_GAP, WEB_HH_GAP);
  } else {
    // The running hour is finished: one bar when this is the next hour and the hour was complete
    bool ok = ( hour == running + 1 ) && !q->partialFirst && consWh >= q->startCons && prodWh >= q->startProd;
    hhPush(q, ok ? (int32_t) (consWh - q->startCons) : WEB_HH_GAP, ok ? (int32_t) (prodWh - q->startProd) : WEB_HH_GAP);
    for( uint32_t g = running + 1; g < hour; g++ ) hhPush(q, WEB_HH_GAP, WEB_HH_GAP);  // Hours without any telegram
  }
  q->partialFirst = false;
  q->startCons = consWh;
  q->startProd = prodWh;
}

int32_t webHhRunning(const WebHourHistory *q, uint32_t nowTotalWh, bool production)
{
  if( !q->started || q->partialFirst ) return WEB_HH_GAP;
  uint32_t start = production ? q->startProd : q->startCons;
  return nowTotalWh >= start ? (int32_t) (nowTotalWh - start) : WEB_HH_GAP;
}

void webPwInit(WebPowerHistory *p)
{
  memset(p, 0, sizeof(*p));
}

static void pwPush(WebPowerHistory *p, int16_t value)
{
  if( p->count == WEB_PW_SIZE ) {
    memmove(p->net, p->net + 1, (WEB_PW_SIZE - 1) * sizeof(p->net[0]));
    p->first++;
    p->count--;
  }
  p->net[p->count++] = value;
}

int16_t webPwRunning(const WebPowerHistory *p)
{
  if( p->samples == 0 ) return WEB_PW_GAP;
  int32_t avg = p->sumW / (int32_t) p->samples;
  int32_t v = ( avg + ( avg < 0 ? -5 : 5 ) ) / 10;
  if( v > INT16_MAX ) return INT16_MAX;
  if( v < -INT16_MAX ) return -INT16_MAX;    // INT16_MIN is the gap marker
  return (int16_t) v;
}

void webPwUpdate(WebPowerHistory *p, uint32_t unixS, int32_t netW)
{
  if( unixS == 0 ) return;
  uint32_t step = unixS / WEB_PW_STEP_S;
  uint32_t running = p->first + p->count;
  if( p->started && step + 1 == running ) return;   // Small clock correction back: do not drop the history
  if( !p->started || step < running ) {             // First telegram, or the clock stepped back: start again
    webPwInit(p);
    p->started = true;
    p->first = step;
  } else if( step > running ) {
    if( step - running > WEB_PW_SIZE ) {            // Longer ago than the window: all gaps
      p->count = 0;
      p->first = step - WEB_PW_SIZE;
      for( int i = 0; i < WEB_PW_SIZE; i++ ) p->net[p->count++] = WEB_PW_GAP;
    } else {
      pwPush(p, webPwRunning(p));
      for( uint32_t g = running + 1; g < step; g++ ) pwPush(p, WEB_PW_GAP);  // Steps without any telegram
    }
    p->sumW = 0;
    p->samples = 0;
  }
  p->sumW += netW;
  p->samples++;
}

// Value of "key(123.456*kWh)" in Wh, false when the key is missing or the value is malformed
static bool p1RegisterWh(const char *telegram, const char *key, uint32_t *wh)
{
  const char *p = strstr(telegram, key);
  if( p == NULL ) return false;
  p += strlen(key);
  if( *p != '(' ) return false;
  p++;
  uint32_t whole = 0, digits = 0;
  while( *p >= '0' && *p <= '9' ) {
    whole = whole * 10 + (uint32_t) (*p - '0');
    if( ++digits > 7 ) return false;
    p++;
  }
  if( digits == 0 ) return false;
  uint32_t frac = 0, fd = 0;
  if( *p == '.' ) {
    p++;
    while( *p >= '0' && *p <= '9' ) {
      if( fd < 3 ) { frac = frac * 10 + (uint32_t) (*p - '0'); fd++; }
      p++;
    }
  }
  while( fd < 3 ) { frac *= 10; fd++; }
  *wh = whole * 1000 + frac;
  return true;
}

bool webParseP1Totals(const char *telegram, uint32_t *consWh, uint32_t *prodWh)
{
  if( telegram == NULL ) return false;
  uint32_t c1, c2, p1, p2;
  if( !p1RegisterWh(telegram, "1-0:1.8.1", &c1) || !p1RegisterWh(telegram, "1-0:1.8.2", &c2) ||
      !p1RegisterWh(telegram, "1-0:2.8.1", &p1) || !p1RegisterWh(telegram, "1-0:2.8.2", &p2) ) return false;
  *consWh = c1 + c2;
  *prodWh = p1 + p2;
  return true;
}


bool webParseP1NetPower(const char *telegram, int32_t *netW)
{
  if( telegram == NULL ) return false;
  uint32_t in, out;                                  // "00.670*kW" parses to 670 W
  if( !p1RegisterWh(telegram, "1-0:1.7.0", &in) || !p1RegisterWh(telegram, "1-0:2.7.0", &out) ) return false;
  *netW = (int32_t) in - (int32_t) out;
  return true;
}

// A meter counts as connected while telegrams keep coming: one was read and the last one is not older
// than the silence limit
bool webP1MeterConnected(bool telegramSeen, uint32_t sinceLastMs, uint32_t silenceLimitMs)
{
  return telegramSeen && sinceLastMs <= silenceLimitMs;
}

bool webP1AutoScanDue(bool baudEmpty, bool wifiConnected, bool inPortal, bool otaIdle, bool scanActive,
                      bool meterConnected, uint32_t uptimeMs, bool hadRun, uint32_t sinceLastRunMs)
{
  if( !baudEmpty || !wifiConnected || inPortal || !otaIdle || scanActive || meterConnected ) return false;
  if( uptimeMs < WEB_P1_AUTOSCAN_DELAY_MS ) return false;
  return !hadRun || sinceLastRunMs >= WEB_P1_AUTOSCAN_RETRY_MS;
}

// Baud rate of a search step: 115200 first, then alternating with 9600
long webP1ScanBaud(uint8_t step)
{
  return ( step % 2 == 0 ) ? 115200 : 9600;
}
