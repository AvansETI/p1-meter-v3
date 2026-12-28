// The networks of a WiFi scan as the Settings page lists them (docs/design/2026-12-28-wifi-scan.md):
// strongest first, each name once, hidden names left out. Pure logic, no Arduino dependency.
#pragma once

#include <stdint.h>
#include <string.h>

#define WIFI_SCAN_MAX 20

struct WifiScanEntry {
  char ssid[33];
  int16_t rssi;
  bool secure;
};

struct WifiScanList {
  WifiScanEntry net[WIFI_SCAN_MAX];
  uint8_t count;
};

static inline void wifiScanAdd(WifiScanList &list, const char *ssid, int rssi, bool secure)
{
  size_t len = strlen(ssid);
  if( len == 0 || len > 32 ) return;
  uint8_t n = list.count;
  for( uint8_t i = 0; i < n; i++ ) {
    if( strcmp(list.net[i].ssid, ssid) != 0 ) continue;
    if( rssi <= list.net[i].rssi ) return;
    memmove(&list.net[i], &list.net[i + 1], ( n - i - 1 ) * sizeof(list.net[0])); // Insert again below
    n--;
    break;
  }
  uint8_t pos = 0;
  while( pos < n && list.net[pos].rssi >= rssi ) pos++;
  if( pos == WIFI_SCAN_MAX ) return; // Weaker than all of a full list
  if( n == WIFI_SCAN_MAX ) n--;      // The weakest falls off
  memmove(&list.net[pos + 1], &list.net[pos], ( n - pos ) * sizeof(list.net[0]));
  memcpy(list.net[pos].ssid, ssid, len + 1);
  list.net[pos].rssi = (int16_t) rssi;
  list.net[pos].secure = secure;
  list.count = n + 1;
}
