// Password, sessions and CSRF token of the web interface (docs/design/2026-12-02-web-interface.md,
// issue #9). The password is optional: without one everything is allowed and the per-boot CSRF
// token is the only protection against other websites. Hash and salt are in NVS namespace "web",
// sessions only in RAM. The rules (validation, rate limit, session table) are in WebLogic.h.
#pragma once

#include <Arduino.h>
#include "WebLogic.h"

#define WEB_COOKIE_NAME "sid"

enum WebLoginResult { WEB_LOGIN_OK, WEB_LOGIN_BAD_PASSWORD, WEB_LOGIN_LOCKED, WEB_LOGIN_NO_PASSWORD };

// Early in setup(): opens the NVS namespace and creates the per-boot CSRF token
void webAuthInit();

bool webAuthPasswordSet();
// PBKDF2-HMAC-SHA256, new random salt. Drops all sessions. False when it could not be stored.
bool webAuthSetPassword(const char *password);
// Removes the password and drops all sessions
void webAuthRemovePassword();
// Hash check only: no rate limit, no logging
bool webAuthVerify(const char *password);

// Login with the rate limit. retryAfter is set for WEB_LOGIN_LOCKED and on a bad password that
// starts or extends the delay. On success sid and csrf (WEB_TOKEN_HEX_SIZE bytes each) are filled.
WebLoginResult webAuthLogin(const char *password, char *sid, char *csrf, uint32_t *retryAfter);
// Rate-limited check of the current password for a change; same result codes as a login
WebLoginResult webAuthCheckCurrent(const char *password, uint32_t *retryAfter);
// New session for a user who just proved the password (set or change). sid/csrf as above.
void webAuthStartSession(char *sid, char *csrf);
void webAuthLogout(const char *sid);

// No password set, or a valid session (refreshes its idle timer)
bool webAuthAuthorized(const char *sid);
bool webAuthLoggedIn(const char *sid);
// Token for GET /api/session: of the session when logged in, otherwise the per-boot token
const char *webAuthCsrf(const char *sid);
// X-CSRF header check against webAuthCsrf(sid)
bool webAuthCsrfOk(const char *sid, const char *header);

// "sid=<token>; HttpOnly; SameSite=Strict; Path=/" and the same cookie expired
void webAuthCookie(char *buf, size_t size, const char *sid);
void webAuthClearCookie(char *buf, size_t size);

// Factory reset: erases the whole namespace (password, salt)
void webAuthWipe();
