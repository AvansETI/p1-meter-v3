// WiFi change with rollback (docs/design/2026-12-02-web-interface.md, issue #9). The state is kept
// in NVS namespace "web" until the change is committed or rolled back, so a reset or power loss
// in the middle still ends on a working network or in the WiFiManager portal. The decisions
// (phases) are in WebLogic.h. Passwords are never logged.
#pragma once

#include <Arduino.h>

typedef void (*WifiChangeLog)(int level, const char *message); // level as in smLog (0 debug .. 3 error)

// In setup() after WiFi.mode() and before autoConnect(): when a change was interrupted, tries the
// new network, then the old one (blocking, 20 s each). When both fail, autoConnect() opens the portal.
void wifiChangeBegin(WifiChangeLog log);

// Stores {old, new, trying} in NVS and schedules the change. False when busy or not stored.
bool wifiChangeStart(const char *ssid, const char *password);
bool wifiChangeActive();

// Implemented by the sketch (#160): the address settings while another network is tried, and afterwards
void netWifiChangeTrying(void);
void netWifiChangeDone(bool ok);

// From loop(): non-blocking, reconnects and rolls back
void wifiChangeLoop();

// Last result for /api/status: null or {"result":"ok"|"failed","reason":"..","at_s":uptime}
String wifiChangeResultJson();
