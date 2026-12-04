# DNS servers empty by default (#66)

Status: proposed.

## Problem

The kit uses 8.8.8.8 and 1.1.1.1 by default instead of the DNS servers from DHCP. That was a workaround for DNS/NTP
answers arriving late after start-up. The cause was WiFi power save (modem sleep), which is now off, so the
workaround only forces public DNS on every network (local names do not resolve, a network may block port 53 to
public servers).

## Decisions

| Topic | Decision |
|---|---|
| Default | `DNS_DEFAULT_PRIMARY` and `DNS_DEFAULT_SECONDARY` become `""`. Empty means: do not override, the DHCP servers stay (`applyFixedDns()` already returns early on an empty primary). |
| Stored values | A key in NVS (`net`: `dns1`, `dns2`) always wins, also for a kit that saved 8.8.8.8 through the settings page. Nothing is reset on update. Only a kit that never saved DNS settings changes behaviour. |
| Invalid stored primary | Falls back to the default, now empty (DHCP), instead of 8.8.8.8. An invalid secondary is cleared, as now. |
| Secondary without primary | Still rejected by the settings endpoint ("fill in the primary server first"). |
| Settings page | Labels "Primary" / "Secondary" without a default; placeholders say `from DHCP` (empty field = DHCP); the hint says that empty uses the DHCP servers and that public servers do not know local names. |
| Fallback | None (out of scope): a kit with a broken router DNS can fill in public servers. |
| API | `GET /api/status` keeps `dns.primary` / `dns.secondary`; both are `""` when DHCP is used. The status page already shows the active servers (`w.dns`). |

## Changes

- `sm-esp32c3.ino`: the two `#define`s, the comment above them, the `loadDnsSettings()` fallback.
- `WebUi.h`: labels, placeholders and hint of the DNS form (lines around 206-210).
- Tests: `webValidDnsAddress("")` stays false (an empty value is handled by the caller); add host tests only for logic
  that lives in `WebLogic`. The default itself is checked on a device (kit without stored settings shows the router's DNS
  on the status page).
- CHANGELOG entry under the beta.

## Budget

Negligible (a few bytes less in PROGMEM); no RAM change.
