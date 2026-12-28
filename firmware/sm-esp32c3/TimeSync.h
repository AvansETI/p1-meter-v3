// NTP time sync with drift monitoring and local timestamps (docs/design/2026-12-02-ntp-time-sync.md,
// issue #13). The pure helpers below (interval, max age, backoff, time zones, ISO 8601) have no
// Arduino or ESP-IDF dependency, so they run in the host test tests/time_sync_host_test.cpp.
// The SNTP client itself is in TimeSync.cpp.
#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>

#define TIMESYNC_INTERVAL_MIN_S     300UL
#define TIMESYNC_INTERVAL_MAX_S     21600UL
#define TIMESYNC_FIRST_INTERVAL_S   900UL   // Until the drift is known (first drift estimate needs >= 300 s)
#define TIMESYNC_TARGET_S           1.0     // Offset that may build up between two syncs
#define TIMESYNC_MIN_DRIFT_PPM      5.0
#define TIMESYNC_MAX_AGE_S          (8UL * 3600UL)
#define TIMESYNC_ERROR_BOUND_S      4.0     // 1 s under the 5 s requirement
#define TIMESYNC_MIN_AGE_DRIFT_PPM  50.0
#define TIMESYNC_BACKOFF_BASE_S     5UL
#define TIMESYNC_BACKOFF_MAX_S      300UL
#define TIMESYNC_DEFAULT_ZONE       "Europe/Amsterdam"

// Seconds until the next sync for a drift estimate, before jitter
inline uint32_t timeSyncIntervalSeconds(double driftPpm)
{
  double d = fabs(driftPpm);
  if( d < TIMESYNC_MIN_DRIFT_PPM ) d = TIMESYNC_MIN_DRIFT_PPM;
  double s = TIMESYNC_TARGET_S / d * 1e6;
  if( s < (double) TIMESYNC_INTERVAL_MIN_S ) return TIMESYNC_INTERVAL_MIN_S;
  if( s > (double) TIMESYNC_INTERVAL_MAX_S ) return TIMESYNC_INTERVAL_MAX_S;
  return (uint32_t) s;
}

// +-10 % jitter, random is any 32-bit random value
inline uint32_t timeSyncJitter(uint32_t seconds, uint32_t random)
{
  uint32_t span = seconds / 10;
  return seconds - span + random % (2 * span + 1);
}

// Next interval: drift based (a short fixed one while the drift is unknown), with jitter, never above TIMESYNC_INTERVAL_MAX_S
inline uint32_t timeSyncNextIntervalSeconds(bool driftKnown, double driftPpm, uint32_t random)
{
  uint32_t base = driftKnown ? timeSyncIntervalSeconds(driftPpm) : TIMESYNC_FIRST_INTERVAL_S;
  uint32_t s = timeSyncJitter(base, random);
  return ( s > TIMESYNC_INTERVAL_MAX_S ) ? TIMESYNC_INTERVAL_MAX_S : s;
}

// Longest time since the last good sync for which the time still counts as synchronised
inline uint32_t timeSyncMaxAgeSeconds(double driftPpm)
{
  double d = fabs(driftPpm);
  if( d < TIMESYNC_MIN_AGE_DRIFT_PPM ) d = TIMESYNC_MIN_AGE_DRIFT_PPM;
  double s = TIMESYNC_ERROR_BOUND_S / d * 1e6;
  return ( s >= (double) TIMESYNC_MAX_AGE_S ) ? TIMESYNC_MAX_AGE_S : (uint32_t) s;
}

// Retry delay after n failed syncs in a row: 5 s, 10 s, 20 s, 40 s, ... up to 300 s
inline uint32_t timeSyncBackoffSeconds(uint8_t failures)
{
  if( failures >= 6 ) return TIMESYNC_BACKOFF_MAX_S;
  uint32_t s = TIMESYNC_BACKOFF_BASE_S << failures;
  return ( s > TIMESYNC_BACKOFF_MAX_S ) ? TIMESYNC_BACKOFF_MAX_S : s;
}

struct TimeSyncZone {
  const char *name;
  const char *posix;
};

#define TIMESYNC_CET   "CET-1CEST,M3.5.0,M10.5.0/3"
#define TIMESYNC_WET   "WET0WEST,M3.5.0/1,M10.5.0"
#define TIMESYNC_EET   "EET-2EEST,M3.5.0/3,M10.5.0/4"

static const TimeSyncZone timeSyncZones[] = {
  { "Europe/Amsterdam",  TIMESYNC_CET },
  { "Europe/Brussels",   TIMESYNC_CET },
  { "Europe/Berlin",     TIMESYNC_CET },
  { "Europe/Paris",      TIMESYNC_CET },
  { "Europe/Madrid",     TIMESYNC_CET },
  { "Europe/Rome",       TIMESYNC_CET },
  { "Europe/Vienna",     TIMESYNC_CET },
  { "Europe/Zurich",     TIMESYNC_CET },
  { "Europe/Copenhagen", TIMESYNC_CET },
  { "Europe/Stockholm",  TIMESYNC_CET },
  { "Europe/Oslo",       TIMESYNC_CET },
  { "Europe/Warsaw",     TIMESYNC_CET },
  { "Europe/London",     "GMT0BST,M3.5.0/1,M10.5.0" },
  { "Europe/Lisbon",     TIMESYNC_WET },
  { "Europe/Helsinki",   TIMESYNC_EET },
  { "Europe/Athens",     TIMESYNC_EET },
  { "UTC",               "UTC0" },
};

// POSIX TZ rule of a zone name, NULL when the name is unknown
inline const char *timeSyncZonePosix(const char *name)
{
  if( name == NULL ) return NULL;
  for( size_t i = 0; i < sizeof(timeSyncZones) / sizeof(timeSyncZones[0]); i++ ) {
    if( strcmp(name, timeSyncZones[i].name) == 0 ) return timeSyncZones[i].posix;
  }
  return NULL;
}

// Days since 1970-01-01 of a civil date
inline int64_t timeSyncDaysFromCivil(int64_t y, unsigned m, unsigned d)
{
  y -= m <= 2;
  int64_t era = ( y >= 0 ? y : y - 399 ) / 400;
  unsigned yoe = (unsigned) ( y - era * 400 );
  unsigned doy = ( 153 * ( m + ( m > 2 ? -3 : 9 ) ) + 2 ) / 5 + d - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int64_t) doe - 719468;
}

// "YYYY-MM-DDTHH:MM:SS+01:00" for a Unix time (UTC) in the zone given as POSIX TZ rule.
// buf needs at least 26 bytes. Returns false (and an empty string) when it does not fit.
inline bool timeSyncFormatIso(char *buf, size_t size, uint32_t unixTime, const char *posixTz)
{
  if( size > 0 ) buf[0] = '\0';
  if( size < 26 ) return false;
  setenv("TZ", posixTz, 1);
  tzset();
  time_t t = (time_t) unixTime;
  struct tm lt;
  if( localtime_r(&t, &lt) == NULL ) return false;
  int64_t localSeconds = timeSyncDaysFromCivil(lt.tm_year + 1900, (unsigned) lt.tm_mon + 1, (unsigned) lt.tm_mday) * 86400
                         + lt.tm_hour * 3600 + lt.tm_min * 60 + lt.tm_sec;
  int32_t offsetMin = (int32_t) ( ( localSeconds - (int64_t) unixTime ) / 60 );
  char sign = ( offsetMin < 0 ) ? '-' : '+';
  if( offsetMin < 0 ) offsetMin = -offsetMin;
  snprintf(buf, size, "%04d-%02d-%02dT%02d:%02d:%02d%c%02d:%02d", lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday,
           lt.tm_hour, lt.tm_min, lt.tm_sec, sign, (int) ( offsetMin / 60 ), (int) ( offsetMin % 60 ));
  return true;
}

#if defined(ARDUINO) || defined(ESP_PLATFORM)
#include <Arduino.h>

typedef void (*TimeSyncLogFn)(int level, const char *message); // Levels as OTA_LOG_*

struct TimeSyncStatus {
  bool synced;
  bool everSynced;
  bool driftKnown;
  uint32_t lastSyncUnix; // UTC s of the last good sync, 0 = none
  int32_t lastOffsetMs;
  float driftPpm;
  uint32_t intervalS;
  char zone[32];
  char server[48];
};

// After WiFi is up: loads the NVS settings (namespace "time"); SNTP is started by timeSyncStartup()
void timeSyncBegin(TimeSyncLogFn logFn);

// Start-up sequence, right after timeSyncBegin(): first wait (at most dnsMs) until DNS resolves the NTP
// servers, then ask each server in turn (at most attemptMs per server) until the clock is set. Blocks at
// most dnsMs + 3 * attemptMs; the kit starts without time when nothing answers (sync then continues in
// timeSyncLoop()). Returns true when the clock is synchronised.
// Called every ~50-500 ms while timeSyncStartup() waits (e.g. to blink a status led). May be NULL.
void timeSyncSetWaitHook(void (*hook)(void));

bool timeSyncStartup(uint32_t dnsMs, uint32_t attemptMs);

// Call every loop(). paused: no sync now (an OTA download is running).
void timeSyncLoop(bool paused);

// Sync now (web button): asks the current server straight away and ignores a pending retry delay.
// False when that is not possible now (no WiFi, or an OTA download is running).
bool timeSyncRequestNow();

// Settings: servers srv1..3 and zone name tz (NVS namespace "time"), used from the next start
void timeSyncSaveSettings(const char *srv1, const char *srv2, const char *srv3, const char *zone);

// Over a software restart the clock runs on. timeSyncKeep() before it: false when not synchronised.
// timeSyncRestore() after timeSyncBegin() makes the clock count as synchronised again, ageS after its last sync.
bool timeSyncKeep(uint32_t *ageS, float *ppm, bool *ppmKnown);
void timeSyncRestore(uint32_t ageS, float ppm, bool ppmKnown);

// Time is synchronised: last sync succeeded and is not older than the maximum age
bool timeSynced();

// Unix time (UTC, s), 0 when not synchronised
uint32_t timeSyncUnix();

// Local time as ISO 8601 with offset, false (empty string) when not synchronised. buf >= 26 bytes.
bool timeSyncLocalIso(char *buf, size_t size);
// Local ISO 8601 time of an arbitrary Unix time (false when the time is not synchronised)
bool timeSyncLocalIsoAt(char *buf, size_t size, uint32_t unixTime);

void timeSyncStatus(TimeSyncStatus *status);

// {"zone":"..","synced":true,"last_sync":"..",..}
String timeSyncJson();
#endif
