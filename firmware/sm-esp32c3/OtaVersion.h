// Pure helpers of the OTA update (no Arduino or ESP-IDF dependencies, so they run in the host
// test tests/ota_host_test.cpp): version parsing and comparison, gate and backoff rules,
// manifest rules, URL check, hex parsing.
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define OTA_MIN_CHECK_INTERVAL_S   (5UL * 60UL)
#define OTA_AFTER_VERIFY_DELAY_MS  (30UL * 1000UL) // Check this long after a new image is verified
#define OTA_BACKOFF_MAX_S          (24UL * 3600UL)
#define OTA_BROWNOUT_BLOCK_S       (24UL * 3600UL)
#define OTA_BROWNOUT_POWERON_S     (10UL * 60UL)
#define OTA_CHECK_INTERVAL_S       (24UL * 3600UL)
#define OTA_CHECK_JITTER_S         (6UL * 3600UL)
#define OTA_FAILURES_MAX           10

// Version YEAR.MONTH.N (release, for example 2026.12.0) or YEAR.MONTH.NbM (beta M of the upcoming
// release YEAR.MONTH.N, for example 2026.12.1b13). beta == 0 is a release. A beta is older than its
// own release: 2026.12.0 < 2026.12.1b1 < 2026.12.1b13 < 2026.12.1 < 2026.12.2b1.
struct OtaVersion {
  uint16_t year;
  uint8_t month;
  uint16_t n;
  uint16_t beta;
};

inline bool otaParseNumber(const char **p, uint32_t max, uint32_t *out)
{
  const char *s = *p;
  uint32_t v = 0;
  size_t digits = 0;
  while( *s >= '0' && *s <= '9' ) {
    v = v * 10 + (uint32_t)(*s - '0');
    if( ++digits > 5 || v > max ) return false;
    s++;
  }
  if( digits == 0 || (digits > 1 && **p == '0') ) return false; // no leading zeros
  *p = s;
  *out = v;
  return true;
}

// Strict YEAR.MONTH.N or YEAR.MONTH.NbM: nothing else ("dev", "2026.12", "2026.12.1b0", "2026.12.1b01"
// and "2026.12.1b" are rejected)
inline bool otaParseVersion(const char *s, OtaVersion *v)
{
  if( s == NULL ) return false;
  uint32_t year, month, n;
  if( !otaParseNumber(&s, 9999, &year) || year < 2000 || *s++ != '.' ) return false;
  if( !otaParseNumber(&s, 12, &month) || month < 1 || *s++ != '.' ) return false;
  if( !otaParseNumber(&s, 65535, &n) ) return false;
  uint32_t beta = 0;
  if( *s == 'b' ) {
    s++;
    if( !otaParseNumber(&s, 65535, &beta) || beta < 1 ) return false;
  }
  if( *s != '\0' ) return false;
  v->year = (uint16_t) year;
  v->month = (uint8_t) month;
  v->n = (uint16_t) n;
  v->beta = (uint16_t) beta;
  return true;
}

inline int otaVersionCompare(const OtaVersion &a, const OtaVersion &b)
{
  if( a.year != b.year ) return a.year < b.year ? -1 : 1;
  if( a.month != b.month ) return a.month < b.month ? -1 : 1;
  if( a.n != b.n ) return a.n < b.n ? -1 : 1;
  if( a.beta != b.beta ) {
    if( a.beta == 0 ) return 1;   // the release is newer than its betas
    if( b.beta == 0 ) return -1;
    return a.beta < b.beta ? -1 : 1;
  }
  return 0;
}

inline bool otaVersionIsBeta(const OtaVersion &v)
{
  return v.beta != 0;
}

// Update channels: "stable" (releases only) and "beta" (newest of betas and releases). "prerelease" is
// the old name of "beta" and is still accepted.
inline bool otaChannelValid(const char *channel)
{
  return channel != NULL && ( strcmp(channel, "stable") == 0 || strcmp(channel, "beta") == 0 ||
                              strcmp(channel, "prerelease") == 0 );
}

// Canonical channel name: "prerelease" becomes "beta", anything invalid becomes "stable"
inline const char *otaChannelCanonical(const char *channel)
{
  if( channel != NULL && ( strcmp(channel, "beta") == 0 || strcmp(channel, "prerelease") == 0 ) ) return "beta";
  return "stable";
}

// Failed checks or downloads: min(2^n * 5 min, 24 h)
inline uint32_t otaBackoffSeconds(uint8_t failures)
{
  if( failures > OTA_FAILURES_MAX ) failures = OTA_FAILURES_MAX;
  uint32_t s = (uint32_t)(1UL << failures) * OTA_MIN_CHECK_INTERVAL_S;
  return s > OTA_BACKOFF_MAX_S ? OTA_BACKOFF_MAX_S : s;
}

// Next periodic check: 24 h + 0..6 h (random is any 32-bit random number)
inline uint32_t otaNextCheckDelaySeconds(uint32_t random)
{
  return OTA_CHECK_INTERVAL_S + random % (OTA_CHECK_JITTER_S + 1);
}

// Delay to the next check: the backoff after a failure (failures > 0), else the normal schedule
inline uint32_t otaNextDelaySeconds(uint8_t failures, uint32_t random)
{
  return failures > 0 ? otaBackoffSeconds(failures) : otaNextCheckDelaySeconds(random);
}

enum OtaGate {
  OTA_GATE_OK = 0,
  OTA_GATE_DISABLED,
  OTA_GATE_PENDING_VERIFY,
  OTA_GATE_BROWNOUT,
  OTA_GATE_TOO_SOON,
  OTA_GATE_BACKOFF
};

inline const char *otaGateName(OtaGate g)
{
  switch( g ) {
    case OTA_GATE_OK:       return "ok";
    case OTA_GATE_DISABLED: return "auto-update off";
    case OTA_GATE_PENDING_VERIFY: return "new image not verified yet";
    case OTA_GATE_BROWNOUT: return "brown-out in last 24 h, check the power supply";
    case OTA_GATE_TOO_SOON: return "less than 5 min since last check";
    case OTA_GATE_BACKOFF:  return "backoff after failure";
  }
  return "?";
}

// Gate of a check. now_s and the NVS timestamps are Unix seconds; 0 = never.
// enabled is true for the periodic and boot check when auto-update is on, and always true
// for the manual check. A manual check (the button) skips the minimum interval and the failure
// backoff, so it always runs when asked; the verify and brown-out rules still apply to it.
// pending_verify: the running image is not confirmed yet; no check or download may start, or the
// rollback slot (the last known good image) would be erased.
inline OtaGate otaGate(bool enabled, bool pending_verify, uint32_t now_s, uint32_t last_check_s,
                       uint8_t failures, bool brownout_flag, uint32_t brownout_s, bool manual = false)
{
  if( !enabled ) return OTA_GATE_DISABLED;
  if( pending_verify ) return OTA_GATE_PENDING_VERIFY;
  if( manual ) return OTA_GATE_OK; // the buttons always work, also within 24 h after a brown-out
  if( brownout_flag && !(brownout_s != 0 && now_s >= brownout_s && now_s - brownout_s >= OTA_BROWNOUT_BLOCK_S) ) {
    return OTA_GATE_BROWNOUT;
  }
  uint32_t since = ( last_check_s != 0 && now_s >= last_check_s ) ? now_s - last_check_s : 0;
  if( last_check_s != 0 && since < OTA_MIN_CHECK_INTERVAL_S ) return OTA_GATE_TOO_SOON;
  if( failures > 0 && last_check_s != 0 && since < otaBackoffSeconds(failures) ) return OTA_GATE_BACKOFF;
  return OTA_GATE_OK;
}

// Delay until a check may run again: at least OTA_AFTER_VERIFY_DELAY_MS, and not within the minimum
// interval of the last check. Without a known time (now_s = 0) the gate cannot tell, so wait the full interval.
inline uint32_t otaSoonestCheckDelayS(uint32_t now_s, uint32_t last_check_s)
{
  const uint32_t soonest = OTA_AFTER_VERIFY_DELAY_MS / 1000UL;
  if( now_s == 0 || now_s < last_check_s ) return OTA_MIN_CHECK_INTERVAL_S;
  if( last_check_s == 0 || now_s - last_check_s + soonest >= OTA_MIN_CHECK_INTERVAL_S ) return soonest;
  return OTA_MIN_CHECK_INTERVAL_S - ( now_s - last_check_s );
}

// Power-on reset shortly after a brown-out (supply still unstable): the brown-out block is renewed.
// Both times are Unix seconds.
inline bool otaBrownoutPowerOnRepeat(uint32_t now_s, uint32_t brownout_s)
{
  return now_s < brownout_s || now_s - brownout_s < OTA_BROWNOUT_POWERON_S;
}

enum OtaManifestResult {
  OTA_MANIFEST_NEWER = 0,
  OTA_MANIFEST_BAD_VERSION,       // manifest version is not YEAR.MONTH.N
  OTA_MANIFEST_BAD_RUNNING,       // running version is not YEAR.MONTH.N (dev build)
  OTA_MANIFEST_WRONG_HARDWARE,
  OTA_MANIFEST_NOT_NEWER,
  OTA_MANIFEST_BELOW_MIN_UPGRADE, // running version too old, reflash over USB
  OTA_MANIFEST_ROLLED_BACK,       // version equals or is older than the rolled back version
  OTA_MANIFEST_BETA_ON_STABLE,    // a beta in the manifest of the stable channel
  OTA_MANIFEST_BACK_FROM_BETA     // manual check only: running a beta, stable channel, older release
};

inline const char *otaManifestResultName(OtaManifestResult r)
{
  switch( r ) {
    case OTA_MANIFEST_NEWER:              return "newer";
    case OTA_MANIFEST_BAD_VERSION:        return "invalid manifest version";
    case OTA_MANIFEST_BAD_RUNNING:        return "dev build";
    case OTA_MANIFEST_WRONG_HARDWARE:     return "wrong hardware revision";
    case OTA_MANIFEST_NOT_NEWER:          return "up to date";
    case OTA_MANIFEST_BELOW_MIN_UPGRADE:  return "too old, reflash over USB";
    case OTA_MANIFEST_ROLLED_BACK:        return "rolled back before";
    case OTA_MANIFEST_BETA_ON_STABLE:     return "beta on the stable channel";
    case OTA_MANIFEST_BACK_FROM_BETA:     return "back from beta";
  }
  return "?";
}

inline bool otaHardwareListed(const char *const *list, size_t count, const char *revision)
{
  for( size_t i = 0; i < count; i++ ) {
    if( list[i] != NULL && strcmp(list[i], revision) == 0 ) return true;
  }
  return false;
}

// A rolled back version is retried automatically after 24 h, at most three times (the update button
// installs it at any moment). Time not synchronised yet: stays blocked.
#define OTA_ROLLBACK_RETRY_S    86400UL
#define OTA_ROLLBACK_MAX_AUTO   3

inline bool otaRollbackBlocked(bool set, uint8_t count, uint32_t rolledTs, uint32_t now)
{
  if( !set ) return false;
  if( count >= OTA_ROLLBACK_MAX_AUTO ) return true;
  if( rolledTs == 0 || now == 0 || now < rolledTs ) return true;
  return now - rolledTs < OTA_ROLLBACK_RETRY_S;
}

// min_upgrade_from and rolled_back may be NULL or empty (= not set). allow_beta is false on the
// stable channel: a beta in that manifest is refused, whatever the version order says.
// manual (the check button only): a kit running a beta on the stable channel may go back to the stable
// release even when that is older than the beta (OTA_MANIFEST_BACK_FROM_BETA). Never for a kit on a
// release, never on the beta channel and never in the automatic check. The rolled back version does not
// block it (the caller passes NULL for a manual check anyway), min_upgrade_from still applies.
inline OtaManifestResult otaManifestDecide(const char *running, const char *manifest_version,
                                           bool hardware_ok, const char *min_upgrade_from,
                                           const char *rolled_back, bool allow_beta = true,
                                           bool manual = false)
{
  OtaVersion run, next, other;
  if( !otaParseVersion(manifest_version, &next) ) return OTA_MANIFEST_BAD_VERSION;
  if( !otaParseVersion(running, &run) ) return OTA_MANIFEST_BAD_RUNNING;
  if( !allow_beta && otaVersionIsBeta(next) ) return OTA_MANIFEST_BETA_ON_STABLE;
  if( !hardware_ok ) return OTA_MANIFEST_WRONG_HARDWARE;
  int order = otaVersionCompare(next, run);
  bool back = manual && !allow_beta && order < 0 && otaVersionIsBeta(run) && !otaVersionIsBeta(next);
  if( order <= 0 && !back ) return OTA_MANIFEST_NOT_NEWER;
  if( min_upgrade_from != NULL && min_upgrade_from[0] != '\0' ) {
    if( !otaParseVersion(min_upgrade_from, &other) ) return OTA_MANIFEST_BAD_VERSION;
    if( otaVersionCompare(run, other) < 0 ) return OTA_MANIFEST_BELOW_MIN_UPGRADE;
  }
  if( back ) return OTA_MANIFEST_BACK_FROM_BETA;
  if( rolled_back != NULL && otaParseVersion(rolled_back, &other) && otaVersionCompare(next, other) <= 0 ) {
    return OTA_MANIFEST_ROLLED_BACK;
  }
  return OTA_MANIFEST_NEWER;
}

// Only https URLs of the manifest host: https://<host>/path, no user info, no port, no control
// characters or spaces
inline bool otaUrlAllowed(const char *url, const char *host)
{
  const char prefix[] = "https://";
  size_t hostLen = strlen(host);
  if( url == NULL || strncmp(url, prefix, sizeof(prefix) - 1) != 0 ) return false;
  const char *p = url + sizeof(prefix) - 1;
  for( size_t i = 0; i < hostLen; i++ ) {
    char c = p[i], h = host[i];
    if( c >= 'A' && c <= 'Z' ) c = (char)(c + 32);
    if( h >= 'A' && h <= 'Z' ) h = (char)(h + 32);
    if( c != h ) return false;
  }
  p += hostLen;
  if( *p != '/' ) return false;
  for( ; *p != '\0'; p++ ) {
    if( (unsigned char)*p <= ' ' || *p == 0x7f || *p == '\\' ) return false;
  }
  return true;
}

// 64 hex characters to 32 bytes
inline bool otaParseSha256(const char *hex, uint8_t out[32])
{
  if( hex == NULL || strlen(hex) != 64 ) return false;
  for( size_t i = 0; i < 64; i++ ) {
    char c = hex[i];
    uint8_t v;
    if( c >= '0' && c <= '9' ) v = (uint8_t)(c - '0');
    else if( c >= 'a' && c <= 'f' ) v = (uint8_t)(c - 'a' + 10);
    else if( c >= 'A' && c <= 'F' ) v = (uint8_t)(c - 'A' + 10);
    else return false;
    if( i % 2 == 0 ) out[i / 2] = (uint8_t)(v << 4);
    else out[i / 2] |= v;
  }
  return true;
}

// Plausible time between two P1 telegrams: DSMR 5 sends every second, DSMR 2/4 every 10 s. Shorter
// gaps are two telegrams handled back to back (after a stall), not a rhythm to compare with (#129).
#define OTA_TELEGRAM_MIN_GAP_MS 500UL
#define OTA_TELEGRAM_MAX_GAP_MS 60000UL

// Gap that can serve as the reference interval
inline bool otaPlausibleGap(uint32_t gap_ms)
{
  return gap_ms >= OTA_TELEGRAM_MIN_GAP_MS && gap_ms <= OTA_TELEGRAM_MAX_GAP_MS;
}

// A gap between P1 telegrams longer than 3 intervals; gaps that are too short to be a rhythm
// never count, and nothing counts before an interval is known
inline bool otaGapExceeded(uint32_t gap_ms, uint32_t interval_ms)
{
  return interval_ms != 0 && gap_ms >= OTA_TELEGRAM_MIN_GAP_MS && gap_ms > 3UL * interval_ms;
}

// The telegram rhythm of the meter. Long gaps in a row of about the same length are a new rhythm,
// so an interval learned too short (two telegrams shortly after each other) is corrected (#144).
#define OTA_RHYTHM_RELEARN 3

struct OtaRhythm {
  uint32_t interval_ms = 0;
  uint32_t long_ms = 0;  // Previous long gap
  uint8_t longCount = 0; // Long gaps of about that length in a row

  // True when this gap is to be reported
  bool note(uint32_t gap_ms)
  {
    if( !otaGapExceeded(gap_ms, interval_ms) ) {
      longCount = 0;
      if( otaPlausibleGap(gap_ms) ) interval_ms = gap_ms;
      return false;
    }
    bool alike = longCount > 0 && gap_ms > long_ms - long_ms / 4 && gap_ms < long_ms + long_ms / 4;
    longCount = alike ? longCount + 1 : 1;
    long_ms = gap_ms;
    if( longCount < OTA_RHYTHM_RELEARN || !otaPlausibleGap(gap_ms) ) return true;
    interval_ms = gap_ms;
    longCount = 0;
    return false;
  }
};
