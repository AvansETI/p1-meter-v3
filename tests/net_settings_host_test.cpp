// Host test of NetSettings.h (#160).
//   g++ -std=c++17 -Wall -Wextra -Ifirmware/sm-esp32c3 tests/net_settings_host_test.cpp -o /tmp/net_settings_test && /tmp/net_settings_test
#include <stdio.h>
#include "NetSettings.h"

static int failed = 0;
#define CHECK(c) do { if( !(c) ) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while(0)

static NetConfig fixed(const char *ip, const char *mask, const char *gw, const char *dns1, const char *dns2 = "")
{
  NetConfig c;
  c.fixed = true;
  snprintf(c.ip, sizeof(c.ip), "%s", ip);
  snprintf(c.mask, sizeof(c.mask), "%s", mask);
  snprintf(c.gateway, sizeof(c.gateway), "%s", gw);
  snprintf(c.dns1, sizeof(c.dns1), "%s", dns1);
  snprintf(c.dns2, sizeof(c.dns2), "%s", dns2);
  return c;
}

#define OK_IP "192.168.1.50"
#define M24 "255.255.255.0"
#define GW "192.168.1.1"

int main()
{
  uint32_t v;
  CHECK(netParseIp("1.2.3.4", &v) && v == 0x01020304UL);
  const char *bad[] = { "", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.4 ", "a.b.c.d", "1..2.3", "0001.2.3.4" };
  for( const char *b : bad ) CHECK(!netParseIp(b, &v));

  CHECK(netCheck(NetConfig()) == NULL);
  CHECK(netCheck(fixed(OK_IP, M24, GW, GW)) == NULL);
  CHECK(netCheck(fixed("10.0.0.2", "255.0.0.0", "10.200.0.1", "8.8.8.8", "1.1.1.1")) == NULL);
  CHECK(netCheck(fixed("192.168.1.2", "255.255.255.252", "192.168.1.1", GW)) == NULL);
  CHECK(netCheck(fixed("", M24, GW, GW)) != NULL);
  CHECK(netCheck(fixed("224.0.0.1", M24, GW, GW)) != NULL);
  CHECK(netCheck(fixed("127.0.0.1", M24, "127.0.0.2", GW)) != NULL);
  CHECK(netCheck(fixed(OK_IP, "255.0.255.0", GW, GW)) != NULL);
  CHECK(netCheck(fixed(OK_IP, "0.0.0.0", GW, GW)) != NULL);
  CHECK(netCheck(fixed(OK_IP, "255.255.255.254", GW, GW)) != NULL);
  CHECK(netCheck(fixed(OK_IP, M24, "192.168.2.1", GW)) != NULL);
  CHECK(netCheck(fixed(GW, M24, GW, GW)) != NULL);
  CHECK(netCheck(fixed("192.168.1.0", M24, GW, GW)) != NULL);
  CHECK(netCheck(fixed("192.168.1.255", M24, GW, GW)) != NULL);
  CHECK(netCheck(fixed(OK_IP, M24, GW, "")) != NULL);
  CHECK(netCheck(fixed(OK_IP, M24, GW, "x")) != NULL);
  NetConfig onlySecond;
  snprintf(onlySecond.dns2, sizeof(onlySecond.dns2), "8.8.8.8");
  CHECK(netCheck(onlySecond) != NULL);

  NetConfig dhcp, a = fixed(OK_IP, M24, GW, GW);
  CHECK(netNeedsTrial(dhcp, a) && netNeedsTrial(a, dhcp));
  CHECK(!netNeedsTrial(a, fixed(OK_IP, M24, GW, "8.8.8.8")));
  CHECK(netNeedsTrial(a, fixed("192.168.1.51", M24, GW, GW)));
  CHECK(netNeedsTrial(a, fixed(OK_IP, "255.255.0.0", GW, GW)));
  CHECK(!netNeedsTrial(dhcp, onlySecond));

  CHECK(netTrialLeft(1000, 1000) == 120);
  CHECK(netTrialLeft(1000, 1000 + NET_TRIAL_MS - 1) == 1);
  CHECK(netTrialLeft(1000, 1000 + NET_TRIAL_MS) == 0);
  CHECK(netTrialLeft(0xFFFFFFFFUL - 1000, 5000) == 114); // millis() wraps

  char name[NET_NAME_SIZE] = "old";
  CHECK(netName("p1-meter", name) && strcmp(name, "p1-meter") == 0);
  CHECK(netName("Meter-2", name) && strcmp(name, "meter-2") == 0);
  CHECK(netName("abcdefghijklmnopqrstuvwxyz01234", name)); // 31
  CHECK(!netName("abcdefghijklmnopqrstuvwxyz012345", name)); // 32
  strcpy(name, "old");
  const char *badNames[] = { "", "-a", "a-", "a_b", "a.local", "a b", "\xc3\xa9" };
  for( const char *b : badNames ) CHECK(!netName(b, name));
  CHECK(strcmp(name, "old") == 0);

  if( failed ) return 1;
  printf("OK\n");
  return 0;
}
