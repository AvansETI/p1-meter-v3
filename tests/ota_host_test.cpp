// Host test of OtaVersion.h (version, gate, backoff, manifest rules, URL check).
//   g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/ota_host_test.cpp -o /tmp/ota_test && /tmp/ota_test
#include <stdio.h>
#include "OtaVersion.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

static int cmp(const char *a, const char *b)
{
  OtaVersion x, y;
  if( !otaParseVersion(a, &x) || !otaParseVersion(b, &y) ) return 99;
  return otaVersionCompare(x, y);
}

static void testVersions()
{
  OtaVersion v;
  CHECK(otaParseVersion("2026.12.0", &v) && v.year == 2026 && v.month == 12 && v.n == 0);
  CHECK(!otaParseVersion("dev", &v));
  CHECK(!otaParseVersion("2026.12", &v));
  CHECK(!otaParseVersion("2026.12.0.1", &v));
  CHECK(!otaParseVersion("2026.13.0", &v));
  CHECK(!otaParseVersion("2026.00.1", &v));
  CHECK(!otaParseVersion("2026.1.01", &v));
  CHECK(!otaParseVersion("2026.1.x", &v));
  CHECK(!otaParseVersion("v2026.1.1", &v));
  CHECK(!otaParseVersion("", &v));
  CHECK(!otaParseVersion(NULL, &v));
  CHECK(cmp("2026.12.0", "2026.12.0") == 0);
  CHECK(cmp("2026.12.9", "2026.12.10") < 0); // integers, not strings
  CHECK(cmp("2026.9.5", "2026.10.0") < 0);
  CHECK(cmp("2027.1.0", "2026.12.99") > 0);
}

static void testSoonestCheck()
{
  CHECK(otaSoonestCheckDelayS(1000, 0) == 30);   // never checked
  CHECK(otaSoonestCheckDelayS(1090, 1000) == 210); // checked 90 s ago
  CHECK(otaSoonestCheckDelayS(1280, 1000) == 30);  // nearly 5 min ago
  CHECK(otaSoonestCheckDelayS(5000, 1000) == 30);  // long ago
  CHECK(otaSoonestCheckDelayS(0, 1000) == 300);    // time not known
  CHECK(otaSoonestCheckDelayS(0, 0) == 300);
  CHECK(otaSoonestCheckDelayS(900, 1000) == 300);  // clock went back
}

static void testBetaVersions()
{
  OtaVersion v;
  CHECK(otaParseVersion("2026.12.1b13", &v) && v.n == 1 && v.beta == 13 && otaVersionIsBeta(v));
  CHECK(otaParseVersion("2026.12.1", &v) && v.beta == 0 && !otaVersionIsBeta(v));
  CHECK(!otaParseVersion("2026.12.1b0", &v));
  CHECK(!otaParseVersion("2026.12.1b01", &v));
  CHECK(!otaParseVersion("2026.12.1b", &v));
  CHECK(!otaParseVersion("2026.12.1b1x", &v));
  CHECK(!otaParseVersion("2026.12.1B1", &v));
  CHECK(!otaParseVersion("2026.12.1-b1", &v));
  CHECK(!otaParseVersion("2026.12.1b1b2", &v));
  CHECK(!otaParseVersion("2026.12.1b70000", &v));
  CHECK(!otaParseVersion("2026.12b1", &v));
  CHECK(cmp("2026.12.1b9", "2026.12.1b10") < 0); // integers, not strings
  CHECK(cmp("2026.12.1b12", "2026.12.1b13") < 0);
  CHECK(cmp("2026.12.0", "2026.12.1b1") < 0);
  CHECK(cmp("2026.12.1b13", "2026.12.1") < 0);
  CHECK(cmp("2026.12.1", "2026.12.2b1") < 0);
  CHECK(cmp("2026.12.2b1", "2026.12.1") > 0);
  CHECK(cmp("2026.12.1b3", "2026.12.1b3") == 0);
  CHECK(otaChannelValid("stable") && otaChannelValid("beta") && otaChannelValid("prerelease"));
  CHECK(!otaChannelValid("") && !otaChannelValid(NULL) && !otaChannelValid("Beta"));
  CHECK(strcmp(otaChannelCanonical("prerelease"), "beta") == 0);
  CHECK(strcmp(otaChannelCanonical("beta"), "beta") == 0);
  CHECK(strcmp(otaChannelCanonical("stable"), "stable") == 0);
  CHECK(strcmp(otaChannelCanonical("junk"), "stable") == 0);
  CHECK(strcmp(otaChannelCanonical(NULL), "stable") == 0);
}

static void testBetaManifest()
{
  // Beta channel: newest of beta and final
  CHECK(otaManifestDecide("2026.12.1b12", "2026.12.1b13", true, "", NULL) == OTA_MANIFEST_NEWER);
  CHECK(otaManifestDecide("2026.12.1b13", "2026.12.1", true, "", NULL) == OTA_MANIFEST_NEWER);
  CHECK(otaManifestDecide("2026.12.0", "2026.12.1b1", true, "", NULL) == OTA_MANIFEST_NEWER);
  // A kit on the final release does not move to an older beta of that release
  CHECK(otaManifestDecide("2026.12.1", "2026.12.1b13", true, "", NULL) == OTA_MANIFEST_NOT_NEWER);
  CHECK(otaManifestDecide("2026.12.1b13", "2026.12.1b13", true, "", NULL) == OTA_MANIFEST_NOT_NEWER);
  // Stable channel: a beta is ignored, the final release is installed
  CHECK(otaManifestDecide("2026.12.0", "2026.12.1b1", true, "", NULL, false) == OTA_MANIFEST_BETA_ON_STABLE);
  CHECK(otaManifestDecide("2026.12.0", "2026.12.1", true, "", NULL, false) == OTA_MANIFEST_NEWER);
  // min_upgrade_from and rolled_back_version use the same ordering
  CHECK(otaManifestDecide("2026.12.1b2", "2026.12.1b5", true, "2026.12.1b3", NULL) == OTA_MANIFEST_BELOW_MIN_UPGRADE);
  CHECK(otaManifestDecide("2026.12.1b3", "2026.12.1b5", true, "2026.12.1b3", NULL) == OTA_MANIFEST_NEWER);
  CHECK(otaManifestDecide("2026.12.0", "2026.12.1b5", true, "", "2026.12.1b5") == OTA_MANIFEST_ROLLED_BACK);
  CHECK(otaManifestDecide("2026.12.0", "2026.12.1b4", true, "", "2026.12.1b5") == OTA_MANIFEST_ROLLED_BACK);
  // A rolled back beta does not block the next beta or the final release
  CHECK(otaManifestDecide("2026.12.0", "2026.12.1b6", true, "", "2026.12.1b5") == OTA_MANIFEST_NEWER);
  CHECK(otaManifestDecide("2026.12.0", "2026.12.1", true, "", "2026.12.1b5") == OTA_MANIFEST_NEWER);
  // Invalid beta strings in the manifest
  CHECK(otaManifestDecide("2026.12.0", "2026.12.1b0", true, "", NULL) == OTA_MANIFEST_BAD_VERSION);
  CHECK(otaManifestDecide("2026.12.0", "2026.12.1b01", true, "", NULL) == OTA_MANIFEST_BAD_VERSION);
}

static void testBackoff()
{
  CHECK(otaBackoffSeconds(0) == 300);
  CHECK(otaBackoffSeconds(1) == 600);
  CHECK(otaBackoffSeconds(3) == 2400);
  CHECK(otaBackoffSeconds(8) == 256UL * 300UL); // 21.3 h
  CHECK(otaBackoffSeconds(9) == 24UL * 3600UL);
  CHECK(otaBackoffSeconds(255) == 24UL * 3600UL);
  CHECK(otaNextCheckDelaySeconds(0) == 24UL * 3600UL);
  CHECK(otaNextCheckDelaySeconds(0xFFFFFFFFUL) <= 30UL * 3600UL);
  CHECK(otaNextCheckDelaySeconds(0xFFFFFFFFUL) >= 24UL * 3600UL);
  CHECK(otaNextDelaySeconds(0, 0) == 24UL * 3600UL);
  CHECK(otaNextDelaySeconds(1, 12345) == 600); // a failure is retried after the backoff, not after 24 h
  CHECK(otaNextDelaySeconds(10, 12345) == 24UL * 3600UL);
}

static void testGate()
{
  const uint32_t now = 1800000000UL;
  CHECK(otaGate(true, false, now, 0, 0, false, 0) == OTA_GATE_OK);
  CHECK(otaGate(false, false, now, 0, 0, false, 0) == OTA_GATE_DISABLED);
  CHECK(otaGate(true, false, now, now - 299, 0, false, 0) == OTA_GATE_TOO_SOON);
  CHECK(otaGate(true, false, now, now - 300, 0, false, 0) == OTA_GATE_OK);
  CHECK(otaGate(true, false, now, now + 100, 0, false, 0) == OTA_GATE_TOO_SOON); // clock went back
  CHECK(otaGate(true, false, now, now - 599, 1, false, 0) == OTA_GATE_BACKOFF);
  CHECK(otaGate(true, false, now, now - 600, 1, false, 0) == OTA_GATE_OK);
  CHECK(otaGate(true, false, now, now - 3600, 4, false, 0) == OTA_GATE_BACKOFF);
  CHECK(otaGate(true, false, now, now - 24UL * 3600UL, 20, false, 0) == OTA_GATE_OK);
  // Brown-out flag: 24 h, unknown time (0) blocks
  CHECK(otaGate(true, false, now, 0, 0, true, now - 3600) == OTA_GATE_BROWNOUT);
  CHECK(otaGate(true, false, now, 0, 0, true, 0) == OTA_GATE_BROWNOUT);
  CHECK(otaGate(true, false, now, 0, 0, true, now - 24UL * 3600UL) == OTA_GATE_OK);
  CHECK(otaGate(true, false, now, 0, 0, false, now - 3600) == OTA_GATE_OK);
  // Pending verification blocks everything, also a manual check
  // Manual check: no minimum interval and no backoff, but verify and brown-out still block
  CHECK(otaGate(true, false, now, now - 10, 0, false, 0, true) == OTA_GATE_OK);
  CHECK(otaGate(true, false, now, now - 10, 5, false, 0, true) == OTA_GATE_OK);
  CHECK(otaGate(true, true, now, now - 10, 0, false, 0, true) == OTA_GATE_PENDING_VERIFY);
  CHECK(otaGate(true, false, now, now - 10, 0, true, now - 3600, true) == OTA_GATE_OK); // manual ignores the brown-out block
  CHECK(otaGate(true, true, now, now - 10, 0, true, now - 3600, true) == OTA_GATE_PENDING_VERIFY);
  CHECK(otaGate(true, true, now, 0, 0, false, 0) == OTA_GATE_PENDING_VERIFY);
  CHECK(otaGate(true, true, now, now - 86400, 0, false, 0) == OTA_GATE_PENDING_VERIFY);
  CHECK(otaGate(false, true, now, 0, 0, false, 0) == OTA_GATE_DISABLED);
  // Power-on reset within 10 min after a brown-out
  CHECK(otaBrownoutPowerOnRepeat(now, now - 599));
  CHECK(!otaBrownoutPowerOnRepeat(now, now - 600));
  CHECK(!otaBrownoutPowerOnRepeat(now, now - 3600));
  CHECK(otaBrownoutPowerOnRepeat(now, now + 5)); // clock went back
}

static void testManifest()
{
  const char *run = "2026.12.0";
  CHECK(otaManifestDecide(run, "2026.12.1", true, "", "") == OTA_MANIFEST_NEWER);
  CHECK(otaManifestDecide(run, "2026.12.1", true, NULL, NULL) == OTA_MANIFEST_NEWER);
  CHECK(otaManifestDecide(run, "2026.12.1", false, "", "") == OTA_MANIFEST_WRONG_HARDWARE);
  CHECK(otaManifestDecide(run, "2026.12.0", true, "", "") == OTA_MANIFEST_NOT_NEWER);
  CHECK(otaManifestDecide(run, "2026.11.9", true, "", "") == OTA_MANIFEST_NOT_NEWER);
  CHECK(otaManifestDecide(run, "2026.12.1", true, "2027.1.0", "") == OTA_MANIFEST_BELOW_MIN_UPGRADE);
  CHECK(otaManifestDecide(run, "2026.12.1", true, "2026.12.0", "") == OTA_MANIFEST_NEWER);
  CHECK(otaManifestDecide(run, "2026.12.2", true, "", "2026.12.2") == OTA_MANIFEST_ROLLED_BACK);
  CHECK(otaManifestDecide(run, "2026.12.2", true, "", "2026.12.3") == OTA_MANIFEST_ROLLED_BACK);
  CHECK(otaManifestDecide(run, "2026.12.4", true, "", "2026.12.3") == OTA_MANIFEST_NEWER);
  CHECK(otaManifestDecide(run, "garbage", true, "", "") == OTA_MANIFEST_BAD_VERSION);
  CHECK(otaManifestDecide(run, "2026.12.1", true, "garbage", "") == OTA_MANIFEST_BAD_VERSION);
  CHECK(otaManifestDecide("dev", "2026.12.1", true, "", "") == OTA_MANIFEST_BAD_RUNNING);

  const char *hw[] = { "v3.0", "v3.1" };
  CHECK(otaHardwareListed(hw, 2, "v3.1"));
  CHECK(!otaHardwareListed(hw, 2, "v3.2"));
  CHECK(!otaHardwareListed(hw, 0, "v3.0"));
}

static void testUrls()
{
  const char *host = "avanseti.github.io";
  CHECK(otaUrlAllowed("https://avanseti.github.io/p1-meter-v3/a.bin", host));
  CHECK(otaUrlAllowed("https://AvansETI.github.io/x", host));
  CHECK(!otaUrlAllowed("http://avanseti.github.io/x", host));
  CHECK(!otaUrlAllowed("https://github.com/x", host));
  CHECK(!otaUrlAllowed("https://avanseti.github.io.evil.com/x", host));
  CHECK(!otaUrlAllowed("https://avanseti.github.io@evil.com/x", host));
  CHECK(!otaUrlAllowed("https://avanseti.github.io:8443/x", host));
  CHECK(!otaUrlAllowed("https://avanseti.github.io", host));
  CHECK(!otaUrlAllowed("https://avanseti.github.io/a b", host));
  CHECK(!otaUrlAllowed("https://avanseti.github.io/a\\b", host));
  CHECK(!otaUrlAllowed("ftp://avanseti.github.io/x", host));
  CHECK(!otaUrlAllowed(NULL, host));
}

static void testHexAndGap()
{
  uint8_t out[32];
  CHECK(otaParseSha256("00ff10Ab00000000000000000000000000000000000000000000000000000001", out));
  CHECK(out[0] == 0x00 && out[1] == 0xff && out[2] == 0x10 && out[3] == 0xab && out[31] == 0x01);
  CHECK(!otaParseSha256("00ff", out));
  CHECK(!otaParseSha256("zz00000000000000000000000000000000000000000000000000000000000000", out));
  CHECK(!otaParseSha256(NULL, out));

  CHECK(!otaGapExceeded(3000, 1000));
  CHECK(otaGapExceeded(3001, 1000));
  CHECK(!otaGapExceeded(60000, 0)); // interval not known yet

  // #129: a gap of a few ms is no rhythm; it never warns and never becomes the reference
  CHECK(!otaPlausibleGap(7));
  CHECK(!otaPlausibleGap(499));
  CHECK(otaPlausibleGap(500));
  CHECK(otaPlausibleGap(60000));
  CHECK(!otaPlausibleGap(60001));
  CHECK(!otaGapExceeded(7, 1));
  CHECK(!otaGapExceeded(400, 100));
  // DSMR 4 (10 s) and DSMR 5 (1 s) meters
  CHECK(!otaGapExceeded(10000, 10000));
  {
    // A 10 s meter after an interval learned as 1 s (#144)
    OtaRhythm r;
    CHECK(!r.note(1002));
    CHECK(r.note(10000));
    CHECK(r.note(10001));
    CHECK(!r.note(9999));
    CHECK(r.interval_ms == 9999);
    CHECK(!r.note(10000));
    // A single stall on a 1 s meter is reported and changes nothing
    OtaRhythm s;
    s.note(1000);
    CHECK(s.note(20000));
    CHECK(!s.note(1000));
    CHECK(s.note(20000));
    CHECK(s.interval_ms == 1000);
  }
  CHECK(otaGapExceeded(30001, 10000));
  CHECK(!otaGapExceeded(3000, 1000));
  CHECK(otaGapExceeded(3001, 1000));
}

static void testRollbackBlock()
{
  const uint32_t t0 = 1000000;
  CHECK(!otaRollbackBlocked(false, 0, 0, t0));
  CHECK(otaRollbackBlocked(true, 1, 0, t0));                       // time not known at the rollback
  CHECK(otaRollbackBlocked(true, 1, t0, 0));                       // time not synchronised now
  CHECK(otaRollbackBlocked(true, 1, t0, t0 + 3600));               // within 24 h
  CHECK(otaRollbackBlocked(true, 1, t0, t0 + 86399));
  CHECK(!otaRollbackBlocked(true, 1, t0, t0 + 86400));             // retry after 24 h
  CHECK(!otaRollbackBlocked(true, 2, t0, t0 + 90000));
  CHECK(otaRollbackBlocked(true, 3, t0, t0 + 90000));              // three rollbacks: only the button
  CHECK(otaRollbackBlocked(true, 1, t0 + 100, t0));                // clock went backwards
  // A rolled back version stays blocked in the manifest decision only while the block is active
  CHECK(otaManifestDecide("2026.12.4", "2026.12.5", true, "", "2026.12.5") == OTA_MANIFEST_ROLLED_BACK);
  CHECK(otaManifestDecide("2026.12.4", "2026.12.5", true, "", NULL) == OTA_MANIFEST_NEWER);
}

static void testBackFromBeta()
{
  const char *b = "2026.12.10b2";
  // Manual check, stable channel, beta running: the older stable release is available (back from beta)
  CHECK(otaManifestDecide(b, "2026.12.9", true, "", NULL, false, true) == OTA_MANIFEST_BACK_FROM_BETA);
  // The automatic check never goes back
  CHECK(otaManifestDecide(b, "2026.12.9", true, "", NULL, false, false) == OTA_MANIFEST_NOT_NEWER);
  // A stable release newer than the beta is a normal update, manual or not
  CHECK(otaManifestDecide(b, "2026.12.10", true, "", NULL, false, false) == OTA_MANIFEST_NEWER);
  CHECK(otaManifestDecide(b, "2026.12.10", true, "", NULL, false, true) == OTA_MANIFEST_NEWER);
  // A stable release never goes back to an older stable release
  CHECK(otaManifestDecide("2026.12.10", "2026.12.9", true, "", NULL, false, true) == OTA_MANIFEST_NOT_NEWER);
  CHECK(otaManifestDecide("2026.12.10", "2026.12.10", true, "", NULL, false, true) == OTA_MANIFEST_NOT_NEWER);
  // Beta channel: a beta is not moved back (beta.json is newer or equal)
  CHECK(otaManifestDecide(b, "2026.12.10b2", true, "", NULL, true, true) == OTA_MANIFEST_NOT_NEWER);
  CHECK(otaManifestDecide(b, "2026.12.9", true, "", NULL, true, true) == OTA_MANIFEST_NOT_NEWER);
  // A beta is never installed on the stable channel, also not as a way back
  CHECK(otaManifestDecide("2026.12.10b2", "2026.12.10b1", true, "", NULL, false, true) == OTA_MANIFEST_BETA_ON_STABLE);
  // The other checks still apply
  CHECK(otaManifestDecide(b, "2026.12.9", false, "", NULL, false, true) == OTA_MANIFEST_WRONG_HARDWARE);
  CHECK(otaManifestDecide(b, "2026.12.9", true, "2026.12.10b3", NULL, false, true) == OTA_MANIFEST_BELOW_MIN_UPGRADE);
  CHECK(otaManifestDecide(b, "2026.12.9", true, "2026.12.5", NULL, false, true) == OTA_MANIFEST_BACK_FROM_BETA);
  // A version that was rolled back earlier does not block a manual install
  CHECK(otaManifestDecide(b, "2026.12.9", true, "", "2026.12.9", false, true) == OTA_MANIFEST_BACK_FROM_BETA);
  CHECK(strcmp(otaManifestResultName(OTA_MANIFEST_BACK_FROM_BETA), "back from beta") == 0);
}

int main()
{
  testVersions();
  testBetaVersions();
  testSoonestCheck();
  testBetaManifest();
  testBackFromBeta();
  testBackoff();
  testGate();
  testManifest();
  testUrls();
  testRollbackBlock();
  testHexAndGap();
  if( failed == 0 ) printf("all OTA host tests passed\n");
  return failed == 0 ? 0 : 1;
}
