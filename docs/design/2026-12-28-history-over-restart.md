# Graph history and clock over a planned restart

Status: built 2026-12-28, not yet tested on a kit.

| Topic | Decision |
|---|---|
| What | The power line chart and the hourly bars of the last 24 hours (about 1.7 KB). |
| Where | RTC memory (`RTC_NOINIT_ATTR`): kept over a software restart, lost without power. No flash writes. |
| Save | In a shutdown handler, so every `esp_restart()`: Restart button, firmware update, rollback. Not after a crash. |
| Restore | At start-up after a software restart, only when size and checksum match; a block is used once. |
| Clock | The clock itself runs on over a software restart. The age of the last sync and the measured drift are kept too, so the time counts as synchronised at once; the normal sync follows. Without an answer it becomes unsynchronised as usual. |
| Factory reset | Saves nothing. |
| Gap | The time the kit was away shows as a gap, as with missing telegrams. |

The first update to a firmware with this function still loses the history: the old firmware saves nothing.

## Tests

`tests/history_keep_host_test.cpp`. On a kit: Restart button and an update keep the graphs and the time (first telegram has a timestamp, MQTT TLS connects without waiting for NTP), power off clears them.
