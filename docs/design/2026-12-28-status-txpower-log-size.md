# Transmit power on the Status page, shorter event log (#149)

Status: approved 2026-12-28, built; not yet tested on a kit.

| Topic | Decision |
|---|---|
| Transmit power | `/api/status` already has `wifi.tx_power_dbm`. The Status page shows it below the WiFi line: "Transmit power 19.5 dBm". It is the value of that moment: during an update check or download it is lower. |
| Event log | `SM_LOG_SIZE` from 40 to 20, about 3 to 4 KB less RAM. |
| Effect | The Logging tab goes back half as far. Events that happen while MQTT is away (also during an update) are sent afterwards only if they are among the last 20. |
| Documentation | README (event log) and the remote log design mention 20. |

## Tests

`web_ui_ids` and remote log host tests, compile. On a kit: the value on the Status page matches `/api/status`.
