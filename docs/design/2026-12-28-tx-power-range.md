# TX power up to 21 dBm (#181)

Status: design, waiting for approval. Changes the 11 dBm ceiling of `2026-12-26-tx-power-rssi.md`.

| Topic | Decision |
|---|---|
| Levels | 5, 8.5, 11, 13, 15, 17, 18.5, 19.5, 21 dBm. |
| Adaptive on | New list **Maximum TX power**, default 11 dBm. The kit picks any level up to this maximum. |
| Adaptive off | The list **TX power** offers all levels, default 11 dBm as now. |
| Warning | With 17 dBm or higher in either list: "Connect an external USB power supply. The P1 port cannot reliably power the kit at this level." |
| Rule | Up to 11 dBm as now. Above it, by smoothed RSSI: below -73 dBm 13, -76 15, -79 17, -82 18.5, -84 19.5, -86 21. Up at once; down one level at a time, after 3 samples at least 3 dB above the threshold. |
| After a failed connection | 11 dBm, or one level above the one in use when that is higher, never above the maximum; for 10 minutes. |
| Update check and download | Capped at 11 dBm when the maximum (or manual choice) is 11 dBm or less; not capped when the user chose higher, otherwise a weak kit could fail to download. |
| Brown-out | After a brown-out reset the kit stays at 11 dBm or lower until the TX setting is saved again. Log warning and a line on the Status page. |
| Start-up | The stored last level, limited to the maximum. Setup portal stays at 8.5 dBm. |
| Stored settings | Existing values keep their number; new levels are added after them. An older firmware (rollback) reads an unknown value as 11 dBm; this is checked while building. |

The thresholds are a first choice, to be tuned in the field. The levels above 11 dBm are not measured on the P1
supply.

## Tests

`tests/tx_power_policy_host_test.cpp`: steps up and down, maximum, failure, brown-out limit. On a kit: each
level on USB power, the warning, a weak-signal position, an update at a high level.
