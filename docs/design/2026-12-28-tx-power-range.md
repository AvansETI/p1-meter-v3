# TX power up to 20 dBm (#181)

Status: built 2026-12-28, not yet tested on a kit. Changes the 11 dBm ceiling of `2026-12-26-tx-power-rssi.md`.

| Topic | Decision |
|---|---|
| Levels | 2, 5, 8.5, 11, 13, 15, 16.5, 18, 20 dBm: the steps the chip really has (17 is 16.5, 18.5 and 19.5 are 18, 21 is 20). |
| Adaptive on (default) | Any level. |
| Adaptive off | The list **TX power** offers all levels, default 11 dBm. |
| Warning | From 16.5 dBm: connect an external USB power supply. Shown for a chosen level and, with adaptive on, as a standing note. |
| Rule | Up to 11 dBm as before, plus 2 dBm above -45 (back to 5 below -52). Above 11: below -73 dBm 13, -76 15, -79 16.5, -82 18, -85 20. Up at once; down one level at a time, after 3 samples at least 3 dB above the threshold. |
| After a failed connection | At least 11 dBm; a higher level in use stays. Only the RSSI raises the power above 11, so an unreachable broker or router does not. |
| Update check and download | The power no longer changes for it. |
| Brown-out | Each brown-out reset lowers the maximum by one step, starting from the level in use then, not below 8.5 dBm. The same after a power loss within 5 minutes after going above 11 dBm (unplugging then counts too). Until the TX settings are saved. Shown on the Settings page and in `/api/status` (`tx_max_dbm`). |
| Start-up | The stored last level, within the limit. Setup portal stays at 8.5 dBm. |
| Stored settings | 0, 1 and 2 keep their meaning; other levels are 3 to 8. An older firmware reads those as unknown (11 or 8.5 dBm). |

The thresholds are a first choice, to be tuned in the field. The levels above 11 dBm are not measured on the P1
supply.

## Tests

`tests/tx_power_policy_host_test.cpp`. On a kit: each level on USB power, the warning, a weak-signal position,
an update at a high level, the step down after a brown-out.
