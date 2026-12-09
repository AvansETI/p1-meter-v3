// Host test of P1Average (20 s means of instantaneous values, CRC handling), issue #100.
//   g++ -std=c++17 -Wall -Wextra -Ifirmware/sm-esp32c3 tests/p1_average_host_test.cpp -o /tmp/p1_average_test && /tmp/p1_average_test
#include <stdio.h>
#include <string>
#include <vector>
#include "P1Average.h"
#include "P1Mask.h"
#include "testdata.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

static std::string withCrc(const std::string &body, const char *eol = "\r\n")
{
  char hex[8];
  snprintf(hex, sizeof(hex), "%04X", p1Crc16(body.c_str(), body.size()));
  return body + hex + eol;
}

// DSMR 5 style telegram with synthetic values; kw is the "1-0:1.7.0" text, gasCounter the gas reading.
static std::string telegram(const std::string &kw, const std::string &l1, const std::string &counter,
                            const std::string &gas, const char *eol = "\r\n", bool phase2 = true)
{
  std::string e = eol;
  std::string b = "/Ene5\\T211 ESMR 5.0" + e + e +
    "1-3:0.2.8(50)" + e +
    "0-0:1.0.0(261209120000W)" + e +
    "1-0:1.8.1(" + counter + "*kWh)" + e +
    "1-0:1.7.0(" + kw + "*kW)" + e +
    "1-0:21.7.0(" + l1 + "*kW)" + e;
  if( phase2 ) b += "1-0:22.7.0(00.000*kW)" + e;
  b += "1-0:32.7.0(230.1*V)" + e + "0-1:24.2.1(261209120000W)(" + gas + "*m3)" + e + "!";
  return withCrc(b, eol);
}

static std::string build(P1Average &a, size_t *len = NULL)
{
  char out[4096];
  size_t n = a.build(out, sizeof(out));
  if( len ) *len = n;
  return std::string(out);
}

static bool crcOk(const std::string &t)
{
  uint16_t s;
  long b;
  return p1CrcValid(t.c_str(), t.size(), &s, &b);
}

static bool has(const std::string &t, const char *s) { return t.find(s) != std::string::npos; }

static std::vector<std::string> lines(const std::string &t)
{
  std::vector<std::string> v;
  size_t p = 0;
  while( p < t.size() ) {
    size_t e = t.find('\n', p);
    if( e == std::string::npos ) e = t.size() - 1;
    v.push_back(t.substr(p, e - p + 1));
    p = e + 1;
  }
  return v;
}

static void testMeansAndFormatting()
{
  P1Average a;
  a.push(telegram("01.000", "00.500", "000100.000", "00010.000").c_str());
  a.push(telegram("02.000", "00.501", "000100.001", "00010.001").c_str());
  a.push(telegram("00.001", "00.500", "000100.002", "00010.002").c_str());
  std::string out = build(a);
  // (1000 + 2000 + 1)/3 = 1000.33 -> 1.000 ; (500+501+500)/3 = 500.33 -> 0.500
  CHECK(has(out, "1-0:1.7.0(01.000*kW)\r\n"));
  CHECK(has(out, "1-0:21.7.0(00.500*kW)\r\n"));
  // counters and gas from the last sample, in place
  CHECK(has(out, "1-0:1.8.1(000100.002*kWh)\r\n"));
  CHECK(has(out, "0-1:24.2.1(261209120000W)(00010.002*m3)\r\n"));
  CHECK(has(out, "1-0:32.7.0(230.1*V)\r\n"));
  CHECK(crcOk(out));
  CHECK(a.samples() == 3);
}

static void testRoundingHalfUp()
{
  P1Average a;
  a.push(telegram("00.001", "00.000", "000000.000", "00000.000").c_str());
  a.push(telegram("00.002", "00.000", "000000.000", "00000.000").c_str());
  CHECK(has(build(a), "1-0:1.7.0(00.002*kW)")); // 1.5 -> 2
  P1Average b;
  b.push(telegram("00.001", "00.000", "000000.000", "00000.000").c_str());
  b.push(telegram("00.001", "00.000", "000000.000", "00000.000").c_str());
  b.push(telegram("00.002", "00.000", "000000.000", "00000.000").c_str());
  CHECK(has(build(b), "1-0:1.7.0(00.001*kW)")); // 1.33 -> 1
  P1Average c; // reference computation for a series
  long total = 0;
  for( int i = 0; i < 20; i++ ) {
    int v = 137 * i + 11;
    total += v;
    char kw[16];
    snprintf(kw, sizeof(kw), "%02d.%03d", v / 1000, v % 1000);
    c.push(telegram(kw, "00.000", "000000.000", "00000.000").c_str());
  }
  long mean = (2 * total + 20) / 40;
  char want[48];
  snprintf(want, sizeof(want), "1-0:1.7.0(%02ld.%03ld*kW)", mean / 1000, mean % 1000);
  CHECK(has(build(c), want));
}

static void testWrongCrcCountedAndUsed()
{
  P1Average a;
  std::string bad = telegram("09.000", "09.000", "999999.999", "99999.999");
  bad[bad.size() - 4] = ( bad[bad.size() - 4] == '0' ) ? '1' : '0'; // break the CRC
  a.push(telegram("01.000", "00.100", "000100.000", "00010.000").c_str());
  a.push(bad.c_str());
  a.push(telegram("03.000", "00.300", "000100.001", "00010.001").c_str());
  CHECK(a.wrongCrcCount() == 1);
  CHECK(a.crcSeen());
  CHECK(a.samples() == 3);
  std::string out = build(a);
  CHECK(has(out, "1-0:1.7.0(04.333*kW)")); // (1000 + 9000 + 3000) / 3, the wrong-CRC sample counts
  CHECK(crcOk(out));
  a.reset();
  CHECK(a.wrongCrcCount() == 1); // diagnostics survive the window
}

static void testEmptyWindow()
{
  P1Average a;
  size_t n = 7;
  build(a, &n);
  CHECK(n == 0 && !a.hasWindow()); // the caller then publishes the last telegram unchanged
  std::string bad = telegram("01.000", "00.000", "000000.000", "00000.000");
  bad[bad.size() - 4] = ( bad[bad.size() - 4] == '0' ) ? '1' : '0';
  a.push(bad.c_str());
  CHECK(a.hasWindow() && a.wrongCrcCount() == 1);
  a.reset();
  CHECK(!a.hasWindow());
}

static void testWindowOfOne()
{
  P1Average a;
  std::string t = telegram("01.234", "00.321", "000100.000", "00010.000");
  a.push(t.c_str());
  CHECK(build(a) == t);
}

static void testPhaseMissingInSomeSamples()
{
  P1Average a;
  // 1-0:22.7.0 only in the first and last sample; position from the last telegram
  a.push(telegram("01.000", "00.100", "000100.000", "00010.000", "\r\n", true).c_str());
  a.push(telegram("01.000", "00.100", "000100.000", "00010.000", "\r\n", false).c_str());
  a.push(telegram("01.000", "00.100", "000100.000", "00010.000", "\r\n", true).c_str());
  std::string out = build(a);
  CHECK(has(out, "1-0:22.7.0(00.000*kW)"));
  CHECK(crcOk(out));
  P1Average b; // missing in the last telegram: line is not in the output
  b.push(telegram("01.000", "00.100", "000100.000", "00010.000", "\r\n", true).c_str());
  b.push(telegram("01.000", "00.100", "000100.000", "00010.000", "\r\n", false).c_str());
  CHECK(!has(build(b), "22.7.0"));
}

static void testUnknownCodeAndNonWhitelistUnchanged()
{
  P1Average a;
  std::string e = "\r\n";
  auto mk = [&](const char *x, const char *volt) {
    return withCrc(std::string("/Ene5\\T211 ESMR 5.0") + e + e + "1-0:1.7.0(01.000*kW)" + e +
                   "1-0:99.9.9(" + x + "*kW)" + e + "1-0:32.7.0(" + volt + "*V)" + e +
                   "0-0:96.14.0(0001)" + e + "1-0:1.8.2(000100.000*kWh)" + e + "!");
  };
  a.push(mk("00.100", "230.0").c_str());
  a.push(mk("00.900", "232.0").c_str());
  std::string out = build(a);
  CHECK(has(out, "1-0:99.9.9(00.900*kW)")); // unknown: copied from the last telegram
  CHECK(has(out, "1-0:32.7.0(231.0*V)"));   // whitelisted: mean
  CHECK(has(out, "0-0:96.14.0(0001)"));
  CHECK(crcOk(out));
}

static void testDsmr22NoCrcAndGas()
{
  std::string e = "\r\n";
  auto mk = [&](const char *kw, const char *gas) {
    return std::string("/ISk5\\2MT382-1000") + e + e + "1-0:1.8.1(00100.000*kWh)" + e + "1-0:1.7.0(" + kw + "*kW)" + e +
           "0-1:24.3.0(261209120000)(00)(60)(1)(0-1:24.2.1)(m3)" + e + "(" + gas + ")" + e + "!" + e;
  };
  P1Average a;
  a.push(mk("0001.00", "00010.000").c_str());
  a.push(mk("0003.00", "00010.500").c_str());
  std::string out = build(a);
  CHECK(has(out, "1-0:1.7.0(0002.00*kW)"));
  CHECK(has(out, "(00010.500)\r\n"));
  CHECK(out.size() >= 3 && out.substr(out.size() - 3) == "!\r\n"); // stays without CRC
  CHECK(!a.crcSeen() && a.wrongCrcCount() == 0);
}

static void testLfOnly()
{
  P1Average a;
  a.push(telegram("01.000", "00.100", "000100.000", "00010.000", "\n").c_str());
  a.push(telegram("03.000", "00.100", "000100.000", "00010.000", "\n").c_str());
  std::string out = build(a);
  CHECK(has(out, "1-0:1.7.0(02.000*kW)\n"));
  CHECK(out.find('\r') == std::string::npos);
  CHECK(crcOk(out));
}

static void testBufferTooSmall()
{
  P1Average a;
  a.push(telegram("01.000", "00.100", "000100.000", "00010.000").c_str());
  a.push(telegram("03.000", "00.100", "000100.000", "00010.000").c_str());
  char out[64];
  CHECK(a.build(out, sizeof(out)) == 0);
}

// All telegrams of testdata.h: every line that is not whitelisted is byte-identical to the last sample
static void testRealTelegram()
{
  P1Average a;
  std::string t = p1_test_data_5_0;
  // testdata.h has no valid CRC; give it one so that the sample counts
  size_t bang = t.rfind('!');
  std::string fixed = withCrc(t.substr(0, bang) + "!", "\r\n");
  a.push(fixed.c_str());
  a.push(fixed.c_str());
  std::string out = build(a);
  CHECK(crcOk(out));
  std::vector<std::string> in = lines(fixed), o = lines(out);
  CHECK(in.size() == o.size());
  for( size_t i = 0; i < in.size() && i < o.size(); i++ ) {
    if( P1Average::codeIndex(in[i].c_str(), in[i].size()) < 0 && in[i][0] != '!' ) CHECK(in[i] == o[i]);
  }
  // identical samples average to themselves (value text unchanged except for formatting identical to the source)
  CHECK(out == fixed);
}

// The pipeline of mqtt_heartbeat(): average, then remove IDs, CRC valid at the end
static void testPipelineWithMask()
{
  P1Average a;
  std::string e = "\r\n";
  auto mk = [&](const char *kw) {
    return withCrc(std::string("/Ene5\\T211 ESMR 5.0") + e + e + "1-3:0.2.8(50)" + e +
                   "0-0:96.1.1(4530303030303030303030303030303030)" + e + "1-0:1.7.0(" + kw + "*kW)" + e + "!");
  };
  a.push(mk("01.000").c_str());
  a.push(mk("03.000").c_str());
  char avg[4096], masked[4096];
  size_t n = a.build(avg, sizeof(avg));
  CHECK(n > 0);
  CHECK(p1MaskIds(avg, masked, sizeof(masked)) > 0);
  std::string m = masked;
  CHECK(!has(m, "96.1.1"));
  CHECK(has(m, "1-0:1.7.0(02.000*kW)"));
  CHECK(crcOk(m));
}

int main()
{
  testMeansAndFormatting();
  testRoundingHalfUp();
  testWrongCrcCountedAndUsed();
  testEmptyWindow();
  testWindowOfOne();
  testPhaseMissingInSomeSamples();
  testUnknownCodeAndNonWhitelistUnchanged();
  testDsmr22NoCrcAndGas();
  testLfOnly();
  testBufferTooSmall();
  testRealTelegram();
  testPipelineWithMask();
  if( failed ) { printf("p1_average_host_test: %d FAILED\n", failed); return 1; }
  printf("p1_average_host_test: all OK\n");
  return 0;
}
