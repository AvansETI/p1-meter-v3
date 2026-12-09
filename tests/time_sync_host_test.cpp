// Host test of TimeSync.h (interval, max age, backoff, zones, ISO 8601 formatting).
//   g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/time_sync_host_test.cpp -o /tmp/time_sync_test && /tmp/time_sync_test
#include <stdio.h>
#include "TimeSync.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

static const char *AMS = TIMESYNC_CET;

static bool isoIs(uint32_t t, const char *tz, const char *expected)
{
  char buf[32];
  bool ok = timeSyncFormatIso(buf, sizeof(buf), t, tz);
  if( !ok || strcmp(buf, expected) != 0 ) printf("  got '%s', expected '%s'\n", buf, expected);
  return ok && strcmp(buf, expected) == 0;
}

static void testInterval()
{
  CHECK(timeSyncIntervalSeconds(0) == 21600);
  CHECK(timeSyncIntervalSeconds(5) == 21600);
  CHECK(timeSyncIntervalSeconds(30) == 21600);  // 1 s / 30 ppm = 33333 s, capped
  CHECK(timeSyncIntervalSeconds(46) == 21600);  // 21739 s, capped
  CHECK(timeSyncIntervalSeconds(100) == 10000);
  CHECK(timeSyncIntervalSeconds(400) == 2500);
  CHECK(timeSyncIntervalSeconds(1000) == 1000);
  CHECK(timeSyncIntervalSeconds(-1000) == 1000);
  CHECK(timeSyncIntervalSeconds(2000) == 500);
  CHECK(timeSyncIntervalSeconds(3334) == 300);
  CHECK(timeSyncIntervalSeconds(100000) == 300);

  // Jittered interval never above the maximum (6 h), nor below 90 % of the floor
  for( double d = 0; d <= 5000; d += 13 ) {
    for( uint32_t r = 0; r < 5000; r += 11 ) {
      uint32_t j = timeSyncNextIntervalSeconds(true, d, r);
      CHECK(j <= TIMESYNC_INTERVAL_MAX_S && j >= TIMESYNC_INTERVAL_MIN_S - TIMESYNC_INTERVAL_MIN_S / 10);
    }
  }
  CHECK(timeSyncNextIntervalSeconds(true, 0, 0xFFFFFFFFUL) <= TIMESYNC_INTERVAL_MAX_S);
  CHECK(timeSyncNextIntervalSeconds(true, 0, 0) == 21600 - 2160);
  // Drift unknown: short first interval, so the first drift estimate follows soon
  CHECK(timeSyncNextIntervalSeconds(false, 0, 0) == 900 - 90);
  CHECK(timeSyncNextIntervalSeconds(false, 0, 0xFFFFFFFFUL) <= 900 + 90);
  CHECK(TIMESYNC_FIRST_INTERVAL_S - TIMESYNC_FIRST_INTERVAL_S / 10 >= 300);

  for( uint32_t base = 300; base <= 21600; base += 300 ) {
    for( uint32_t r = 0; r < 5000; r += 7 ) {
      uint32_t j = timeSyncJitter(base, r);
      CHECK(j >= base - base / 10 && j <= base + base / 10);
    }
    CHECK(timeSyncJitter(base, 0) == base - base / 10);
    CHECK(timeSyncJitter(base, 0xFFFFFFFFUL) <= base + base / 10);
  }
}

static void testMaxAge()
{
  CHECK(timeSyncMaxAgeSeconds(0) == 8UL * 3600UL);
  CHECK(timeSyncMaxAgeSeconds(50) == 8UL * 3600UL);   // 80000 s, capped
  CHECK(timeSyncMaxAgeSeconds(130) == 8UL * 3600UL);  // 30769 s, capped
  CHECK(timeSyncMaxAgeSeconds(150) == 26666);
  CHECK(timeSyncMaxAgeSeconds(180) == 22222);
  // Longest interval plus time-out must stay below the maximum age
  CHECK(TIMESYNC_INTERVAL_MAX_S + 5 < TIMESYNC_MAX_AGE_S);
  CHECK(timeSyncMaxAgeSeconds(200) == 20000);
  CHECK(timeSyncMaxAgeSeconds(400) == 10000);
  CHECK(timeSyncMaxAgeSeconds(-400) == 10000);
  CHECK(timeSyncMaxAgeSeconds(4000) == 1000);
}

static void testBackoff()
{
  CHECK(timeSyncBackoffSeconds(0) == 5);
  CHECK(timeSyncBackoffSeconds(1) == 10);
  CHECK(timeSyncBackoffSeconds(2) == 20);
  CHECK(timeSyncBackoffSeconds(3) == 40);
  CHECK(timeSyncBackoffSeconds(4) == 80);
  CHECK(timeSyncBackoffSeconds(5) == 160);
  CHECK(timeSyncBackoffSeconds(6) == 300);
  CHECK(timeSyncBackoffSeconds(7) == 300);
  CHECK(timeSyncBackoffSeconds(255) == 300);
}

static void testZones()
{
  CHECK(strcmp(timeSyncZonePosix("Europe/Amsterdam"), "CET-1CEST,M3.5.0,M10.5.0/3") == 0);
  CHECK(strcmp(timeSyncZonePosix(TIMESYNC_DEFAULT_ZONE), AMS) == 0);
  CHECK(timeSyncZonePosix("Europe/London") != NULL);
  CHECK(timeSyncZonePosix("Europe/Helsinki") != NULL);
  CHECK(timeSyncZonePosix("UTC") != NULL);
  CHECK(timeSyncZonePosix("Mars/Olympus") == NULL);
  CHECK(timeSyncZonePosix("") == NULL);
  CHECK(timeSyncZonePosix(NULL) == NULL);
}

static void testIso()
{
  CHECK(isoIs(1796220200UL, AMS, "2026-12-02T15:03:20+01:00")); // winter
  CHECK(isoIs(1783000000UL, AMS, "2026-07-02T15:46:40+02:00")); // summer
  CHECK(isoIs(1783000000UL, "UTC0", "2026-07-02T13:46:40+00:00"));
  CHECK(isoIs(1783000000UL, "GMT0BST,M3.5.0/1,M10.5.0", "2026-07-02T14:46:40+01:00"));

  // 2026-03-29: 01:00 UTC is 03:00 CEST, 00:59:59 UTC is still 01:59:59 CET
  CHECK(isoIs(1774746000UL - 1, AMS, "2026-03-29T01:59:59+01:00"));
  CHECK(isoIs(1774746000UL, AMS, "2026-03-29T03:00:00+02:00"));
  // 2026-10-25: 01:00 UTC is 02:00 CET, 00:59:59 UTC is still 02:59:59 CEST
  CHECK(isoIs(1792889999UL, AMS, "2026-10-25T02:59:59+02:00"));
  CHECK(isoIs(1792890000UL, AMS, "2026-10-25T02:00:00+01:00"));

  char small[10];
  CHECK(!timeSyncFormatIso(small, sizeof(small), 0, AMS) && small[0] == '\0');
}

int main()
{
  testInterval();
  testMaxAge();
  testBackoff();
  testZones();
  testIso();
  if( failed == 0 ) printf("All tests passed\n");
  return failed == 0 ? 0 : 1;
}
