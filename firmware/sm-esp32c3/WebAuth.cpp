// Password hashing, sessions and CSRF token of the web interface, see WebAuth.h.
#include "WebAuth.h"

#if defined(ARDUINO) || defined(ESP_PLATFORM)

#include <Preferences.h>
#include "esp_random.h"
#include "mbedtls/pkcs5.h"
#include "mbedtls/md.h"

#define WA_NAMESPACE    "web"
#define WA_KEY          "pwhash"   // 16 byte salt + 32 byte hash
#define WA_SALT_BYTES   16
#define WA_HASH_BYTES   32
#define WA_ITERATIONS   8000       // About 100 ms on the ESP32-C3, only at login

static Preferences prefs;
static bool passwordSet = false;
static WebSessionTable sessions;
static WebLoginState loginState;
static char bootCsrf[WEB_TOKEN_HEX_SIZE];

static uint32_t nowSeconds()
{
  return millis() / 1000;
}

static void randomBytes(uint8_t *out, size_t n)
{
  esp_fill_random(out, n);
}

static bool hashPassword(const char *password, const uint8_t *salt, uint8_t *hash)
{
  return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const unsigned char *) password, strlen(password),
                                       salt, WA_SALT_BYTES, WA_ITERATIONS, WA_HASH_BYTES, hash) == 0;
}

void webAuthInit()
{
  webSessionInit(&sessions);
  webLoginSuccess(&loginState);

  uint8_t r[WEB_TOKEN_BYTES];
  randomBytes(r, sizeof(r));
  for( size_t i = 0; i < sizeof(r); i++ ) sprintf(bootCsrf + 2 * i, "%02x", r[i]);

  prefs.begin(WA_NAMESPACE, false);
  passwordSet = ( prefs.getBytesLength(WA_KEY) == WA_SALT_BYTES + WA_HASH_BYTES );
}

bool webAuthPasswordSet()
{
  return passwordSet;
}

bool webAuthSetPassword(const char *password)
{
  uint8_t blob[WA_SALT_BYTES + WA_HASH_BYTES];
  randomBytes(blob, WA_SALT_BYTES);
  if( !hashPassword(password, blob, blob + WA_SALT_BYTES) ) return false;
  if( prefs.putBytes(WA_KEY, blob, sizeof(blob)) != sizeof(blob) ) return false;
  passwordSet = true;
  webSessionClear(&sessions);
  webLoginSuccess(&loginState);
  return true;
}

void webAuthRemovePassword()
{
  prefs.remove(WA_KEY);
  passwordSet = false;
  webSessionClear(&sessions);
  webLoginSuccess(&loginState);
}

bool webAuthVerify(const char *password)
{
  uint8_t blob[WA_SALT_BYTES + WA_HASH_BYTES];
  if( !passwordSet || password == NULL ||
      prefs.getBytes(WA_KEY, blob, sizeof(blob)) != sizeof(blob) ) return false;
  uint8_t hash[WA_HASH_BYTES];
  if( !hashPassword(password, blob, hash) ) return false;
  return webConstTimeEqual(hash, WA_HASH_BYTES, blob + WA_SALT_BYTES, WA_HASH_BYTES);
}

WebLoginResult webAuthCheckCurrent(const char *password, uint32_t *retryAfter)
{
  *retryAfter = 0;
  if( !passwordSet ) return WEB_LOGIN_NO_PASSWORD;
  uint32_t now = nowSeconds();
  *retryAfter = webLoginRetryAfter(&loginState, now);
  if( *retryAfter > 0 ) return WEB_LOGIN_LOCKED;

  if( webAuthVerify(password) ) {
    webLoginSuccess(&loginState);
    return WEB_LOGIN_OK;
  }
  webLoginFailure(&loginState, now);
  *retryAfter = webLoginRetryAfter(&loginState, now);
  return WEB_LOGIN_BAD_PASSWORD;
}

void webAuthStartSession(char *sid, char *csrf)
{
  uint8_t r[WEB_RANDOM_BYTES];
  randomBytes(r, sizeof(r));
  WebSession *s = webSessionCreate(&sessions, nowSeconds(), r);
  strcpy(sid, s->token);
  strcpy(csrf, s->csrf);
}

WebLoginResult webAuthLogin(const char *password, char *sid, char *csrf, uint32_t *retryAfter)
{
  WebLoginResult result = webAuthCheckCurrent(password, retryAfter);
  if( result == WEB_LOGIN_OK ) webAuthStartSession(sid, csrf);
  return result;
}

void webAuthLogout(const char *sid)
{
  webSessionRemove(&sessions, sid);
}

bool webAuthLoggedIn(const char *sid)
{
  return passwordSet && webSessionFind(&sessions, sid, nowSeconds()) != NULL;
}

bool webAuthAuthorized(const char *sid)
{
  return !passwordSet || webAuthLoggedIn(sid);
}

const char *webAuthCsrf(const char *sid)
{
  WebSession *s = passwordSet ? webSessionFind(&sessions, sid, nowSeconds()) : NULL;
  return ( s != NULL ) ? s->csrf : bootCsrf;
}

bool webAuthCsrfOk(const char *sid, const char *header)
{
  return webCsrfOk(webAuthCsrf(sid), header);
}

void webAuthCookie(char *buf, size_t size, const char *sid)
{
  snprintf(buf, size, WEB_COOKIE_NAME "=%s; HttpOnly; SameSite=Strict; Path=/", sid);
}

void webAuthClearCookie(char *buf, size_t size)
{
  snprintf(buf, size, WEB_COOKIE_NAME "=; HttpOnly; SameSite=Strict; Path=/; Max-Age=0");
}

void webAuthWipe()
{
  prefs.clear();
  passwordSet = false;
  webSessionClear(&sessions);
}

#endif
