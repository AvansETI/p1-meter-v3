// Host test of P1Mask (removal of meter identifiers, CRC handling, buffer limits), issue #99.
//   g++ -std=c++17 -Wall -Wextra -Ifirmware/sm-esp32c3 tests/p1_mask_host_test.cpp -o /tmp/p1_mask_test && /tmp/p1_mask_test
#include <stdio.h>
#include <string>
#include "P1Mask.h"
#include "testdata.h"

static int failed = 0;
#define CHECK(cond) do { if( !(cond) ) { printf("FAIL line %d: %s\n", __LINE__, #cond); failed++; } } while( 0 )

// Synthetic identifiers only
#define EAN_LINE  "0-0:96.1.1(4530303030303030303030303030303030)"
#define GAS_LINE  "0-1:96.1.0(4730303030303030303030303030303030)"

static std::string withCrc(const std::string &body)
{
  char hex[8];
  snprintf(hex, sizeof(hex), "%04X", p1Crc16(body.c_str(), body.size()));
  return body + hex + (body.find("\r\n") != std::string::npos ? "\r\n" : "\n");
}

static std::string mask(const std::string &in, size_t *len = NULL)
{
  char out[4096];
  size_t n = p1MaskIds(in.c_str(), out, sizeof(out));
  if( len ) *len = n;
  return std::string(out);
}

static std::string replaceAll(std::string s, const std::string &from, const std::string &to)
{
  for( size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size()) ) {
    s.replace(p, from.size(), to);
  }
  return s;
}

static bool crcValid(const std::string &t)
{
  size_t bang = t.rfind('!');
  if( bang == std::string::npos || t.size() < bang + 5 ) return false;
  char hex[8];
  snprintf(hex, sizeof(hex), "%04X", p1Crc16(t.c_str(), bang + 1));
  return t.compare(bang + 1, 4, hex) == 0;
}

// DSMR 5.0 body from testdata.h, with CRLF endings, a gas identifier added and the CRC calculated
static std::string dsmr5Body(bool crlf)
{
  std::string s(p1_test_data_5_0);
  s = s.substr(0, s.rfind('!') + 1);
  s = replaceAll(s, "0-0:96.1.1(4530303632303030303130363330373232)", EAN_LINE);
  s = replaceAll(s, "0-0:96.14.0(0001)", "0-0:96.14.0(0001)\n0-1:24.1.0(003)\n" GAS_LINE
                 "\n0-1:24.2.1(250130211500W)(01234.567*m3)");
  return crlf ? replaceAll(s, "\n", "\r\n") : s;
}

static void testCrcRoutine()
{
  CHECK(p1Crc16("123456789", 9) == 0xBB3D);
}

static void testDsmr5()
{
  for( int crlf = 0; crlf < 2; crlf++ ) {
    std::string in = withCrc(dsmr5Body(crlf));
    CHECK(crcValid(in));
    size_t n = 0;
    std::string out = mask(in, &n);
    std::string expect = withCrc(replaceAll(replaceAll(dsmr5Body(crlf),
        std::string(EAN_LINE) + (crlf ? "\r\n" : "\n"), ""),
        std::string(GAS_LINE) + (crlf ? "\r\n" : "\n"), ""));
    CHECK(n == out.size());
    CHECK(out == expect);
    CHECK(crcValid(out));
    CHECK(out.find("96.1.1") == std::string::npos);
    CHECK(out.find("96.1.0") == std::string::npos);
    CHECK(out.find("/Ene5\\T211 ESMR 5.0") == 0);
    CHECK(out.find("1-3:0.2.8(50)") != std::string::npos);
    CHECK(out.find("0-1:24.1.0(003)") != std::string::npos);
    CHECK(out.find("1-0:1.8.1(008901.098*kWh)") != std::string::npos);
  }
}

static void testDsmr4()
{
  std::string body = "/ISk5\\2MT382-1000\r\n\r\n0-0:96.1.1(4530303030303030303030303030303031)\r\n"
                     "1-0:1.8.1(00001.001*kWh)\r\n0-1:24.1.0(003)\r\n" GAS_LINE "\r\n"
                     "0-1:24.3.0(120517020000)(08)(60)(1)(0-1:24.2.1)(m3)\r\n(00001.001)\r\n!";
  std::string in = withCrc(body);
  std::string out = mask(in);
  CHECK(out.find("96.1") == std::string::npos);
  CHECK(out.find("0-1:24.1.0(003)\r\n") != std::string::npos);
  CHECK(out.find("(00001.001)\r\n!") != std::string::npos);
  CHECK(crcValid(out));
  CHECK(out.size() == in.size() - strlen(GAS_LINE) - strlen("0-0:96.1.1(4530303030303030303030303030303031)") - 4);

  // Without gas
  in = withCrc("/ISk5\\2MT382-1000\r\n\r\n0-0:96.1.1(4530303030303030303030303030303031)\r\n1-0:1.8.1(00001.001*kWh)\r\n!");
  out = mask(in);
  CHECK(out.find("96.1.1") == std::string::npos);
  CHECK(out.find("1-0:1.8.1(00001.001*kWh)\r\n!") != std::string::npos);
  CHECK(crcValid(out));
}

static void testDsmr22()
{
  // No CRC: lines are removed, the rest is unchanged, nothing is appended
  std::string in = "/ISk5\\2ME382-1003\r\n\r\n0-0:96.1.1(4530303030303030303030303030303032)\r\n"
                   "1-0:1.8.1(00001.001*kWh)\r\n0-1:24.1.0(3)\r\n" GAS_LINE "\r\n"
                   "0-1:24.3.0(120517020000)(00)(60)(1)(0-1:24.2.1)(m3)\r\n(00001.001)\r\n!\r\n";
  std::string out = mask(in);
  CHECK(out == "/ISk5\\2ME382-1003\r\n\r\n1-0:1.8.1(00001.001*kWh)\r\n0-1:24.1.0(3)\r\n"
               "0-1:24.3.0(120517020000)(00)(60)(1)(0-1:24.2.1)(m3)\r\n(00001.001)\r\n!\r\n");

  // Without gas
  in = "/ISk5\\2ME382-1003\r\n\r\n0-0:96.1.1(4530303030303030303030303030303032)\r\n1-0:1.8.1(00001.001*kWh)\r\n!\r\n";
  CHECK(mask(in) == "/ISk5\\2ME382-1003\r\n\r\n1-0:1.8.1(00001.001*kWh)\r\n!\r\n");
}

static void testLfOnly()
{
  std::string in = "/Ene5\\T211 ESMR 5.0\n\n" EAN_LINE "\n1-0:1.8.1(1*kWh)\n" GAS_LINE "\n!\n";
  CHECK(mask(in) == "/Ene5\\T211 ESMR 5.0\n\n1-0:1.8.1(1*kWh)\n!\n");
  // Last line without line ending is dropped too
  CHECK(mask("/X\n1-0:1.8.1(1*kWh)\n" GAS_LINE) == "/X\n1-0:1.8.1(1*kWh)\n");
}

static void testWrongCrc()
{
  std::string body = dsmr5Body(true);
  std::string in = body + "D492\r\n";
  CHECK(!crcValid(in));
  std::string out = mask(in);
  CHECK(out.find("96.1.1(") == std::string::npos);
  CHECK(out.find("96.1.0(") == std::string::npos);
  CHECK(out.compare(out.size() - 7, 7, "!D492\r\n") == 0);
  CHECK(!crcValid(out));
}

static void testNoLines()
{
  std::string in = withCrc("/Ene5\\T211 ESMR 5.0\r\n\r\n1-3:0.2.8(50)\r\n0-1:24.1.0(003)\r\n1-0:1.8.1(1*kWh)\r\n!");
  CHECK(mask(in) == in);
  std::string noCrc = "/X\r\n1-0:1.8.1(1*kWh)\r\n!";
  CHECK(mask(noCrc) == noCrc);
  CHECK(mask("") == "");

  // Lines that merely resemble identifier lines are kept
  std::string other = "/X\r\n0-1:96.1.4(50)\r\n0-0:96.14.0(0001)\r\n0-12:96.1.0(1)\r\n0-0:96.13.0()\r\n";
  CHECK(mask(other) == other);
}

static void testBufferLimits()
{
  std::string in = withCrc(dsmr5Body(true));
  size_t outLen = mask(in).size();
  // Guard bytes around the buffer detect an overflow
  char buf[4096 + 8];
  size_t exact = outLen + 1; // telegram plus NUL
  memset(buf, 0x5A, sizeof(buf));
  CHECK(p1MaskIds(in.c_str(), buf + 4, exact) == outLen);
  CHECK(buf[4 + outLen] == '\0');
  CHECK((uint8_t) buf[4 + exact] == 0x5A && (uint8_t) buf[3] == 0x5A);
  size_t sizes[] = { 0, 1, 10, outLen - 1, outLen };
  for( size_t size : sizes ) {
    memset(buf, 0x5A, sizeof(buf));
    CHECK(p1MaskIds(in.c_str(), buf + 4, size) == 0);
    CHECK((uint8_t) buf[4 + size] == 0x5A && (uint8_t) buf[3] == 0x5A);
    if( size > 0 ) CHECK(buf[4] == '\0'); // nothing partial is left behind
  }
  CHECK(p1MaskIds(NULL, buf, sizeof(buf)) == 0);
}

// The firmware masks the averaged telegram in its own buffer
static void testInPlace()
{
  std::string in = withCrc("/ISK5\\2M550T-1012\r\n\r\n0-0:96.1.1(4530303)\r\n1-0:1.8.1(000123.456*kWh)\r\n"
                           "0-1:96.1.0(4730303)\r\n1-0:2.8.1(000001.000*kWh)\r\n!");
  char separate[1024], inPlace[1024];
  size_t n = p1MaskIds(in.c_str(), separate, sizeof(separate));
  snprintf(inPlace, sizeof(inPlace), "%s", in.c_str());
  CHECK(n > 0 && n < in.size());
  CHECK(p1MaskIds(inPlace, inPlace, sizeof(inPlace)) == n);
  CHECK(strcmp(separate, inPlace) == 0);
  uint16_t stored;
  long bang;
  CHECK(p1CrcValid(inPlace, n, &stored, &bang));
}

int main()
{
  testInPlace();
  testCrcRoutine();
  testDsmr5();
  testDsmr4();
  testDsmr22();
  testLfOnly();
  testWrongCrc();
  testNoLines();
  testBufferLimits();
  if( failed == 0 ) printf("p1_mask_host_test: all OK\n");
  return failed == 0 ? 0 : 1;
}
