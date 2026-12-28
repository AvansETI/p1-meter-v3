# Configurable device name (#173)

Status: approved 2026-12-28, built; not yet tested on a kit. Builds on the default name `p1-meter` (#172).

| Topic | Decision |
|---|---|
| Web interface | Field "Device name" at the top of the Network form on Settings, with the resulting address `<name>.local` under it. |
| Checks | `a-z`, `0-9`, `-`; 1 to 31 characters (the limit of the ESP32 core); no `-` at the start or end; upper case is converted. Pure function with a host test, also checked by the API. |
| API | `name` in `POST /api/settings/network`; `/api/status` returns it. A change of the name alone needs no confirmation step. |
| Apply | mDNS: `mdns_hostname_set()`, no restart. Router: `WiFi.setHostname()` before every connection; the router sees it at the next connection. With a fixed address there is no DHCP, so the router usually does not learn the name. |
| Storage | NVS, next to the other network settings; absent means `p1-meter`. A factory reset removes it. |
| Duplicate names | The mDNS library adds a number (`p1-meter-2`). The page shows the configured name. To be confirmed on a kit with two devices. |
| Logging | "Device name changed", without the name in the remote log. |

## Tests

Host test of the name check. On a kit: rename and open both addresses, fixed address, restart, factory reset, two kits with the same name.
