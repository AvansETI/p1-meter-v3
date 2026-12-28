# Manual WiFi transmit power (#156)

Status: approved 2026-12-28, built; not yet tested on a kit. Extends docs/design/2026-12-26-tx-power-rssi.md (#130).

| Topic | Decision |
|---|---|
| Levels | 5, 8.5 and 11 dBm, the steps the kit already uses. Default 11 dBm (today's behaviour with adapting off). |
| Web interface | A list "TX power" below "Adapt TX power to signal", enabled only when the box is off. Saved with the same "Save TX power" button. |
| API | `POST /api/settings/txpower`: `{"adapt": false, "level_dbm": 8.5}`. `level_dbm` is optional; other values give 400. `GET` of the settings returns it. |
| Storage | NVS `net`, key `tx_manual` (level index), next to `tx_adapt`. |
| Policy | `TxPowerPolicy` gets a `manual` level. With adapting off: 11 dBm while `holding` or `wifiLost`, otherwise `manual`. So the existing failure handling is the safety net. |
| Start-up | The first connection attempt uses the chosen level; after a failed attempt 11 dBm. |
| Unchanged | Portal (8.5 dBm), update download, adaptive mode. |
| Risk | A level that is too low for the signal can still connect but drop now and then; the kit then alternates between 11 dBm and the chosen level. The log shows each change. |

## Tests

Host test of the policy: manual level, fallback to 11 dBm and return after 10 minutes, adaptive mode unchanged. On a kit: each level shows on the Status page and survives a restart.
