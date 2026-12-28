// Host test of WifiScanList.h.
//   g++ -std=c++17 -Ifirmware/sm-esp32c3 tests/wifi_scan_host_test.cpp -o /tmp/wifi_scan_test && /tmp/wifi_scan_test
#include <cstdio>

#include "WifiScanList.h"

static int failed = 0;
#define CHECK(c) do { if( !(c) ) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while( 0 )

int main()
{
  static WifiScanList l;
  wifiScanAdd(l, "", -40, true); // Hidden
  CHECK(l.count == 0);
  wifiScanAdd(l, "b", -70, true);
  wifiScanAdd(l, "a", -50, false);
  wifiScanAdd(l, "c", -80, true);
  CHECK(l.count == 3 && !strcmp(l.net[0].ssid, "a") && !strcmp(l.net[2].ssid, "c") && !l.net[0].secure);
  wifiScanAdd(l, "c", -40, true); // Stronger access point of the same network
  wifiScanAdd(l, "a", -90, false);
  CHECK(l.count == 3 && !strcmp(l.net[0].ssid, "c") && l.net[0].rssi == -40 && l.net[1].rssi == -50);

  l.count = 0;
  char name[8];
  for( int i = 0; i < 30; i++ ) {
    snprintf(name, sizeof(name), "n%d", i);
    wifiScanAdd(l, name, -90 + i, true);
  }
  CHECK(l.count == WIFI_SCAN_MAX && !strcmp(l.net[0].ssid, "n29") && !strcmp(l.net[WIFI_SCAN_MAX - 1].ssid, "n10"));
  wifiScanAdd(l, "weak", -99, true);
  CHECK(l.count == WIFI_SCAN_MAX && !strcmp(l.net[WIFI_SCAN_MAX - 1].ssid, "n10"));
  wifiScanAdd(l, "n10", -20, true); // Already in a full list: moves up
  CHECK(l.count == WIFI_SCAN_MAX && !strcmp(l.net[0].ssid, "n10") && !strcmp(l.net[WIFI_SCAN_MAX - 1].ssid, "n11"));

  wifiScanAdd(l, "0123456789012345678901234567890123", -10, true); // Too long
  CHECK(!strcmp(l.net[0].ssid, "n10"));

  if( failed ) return 1;
  printf("OK\n");
  return 0;
}
