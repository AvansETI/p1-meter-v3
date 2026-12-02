# Automatic over-the-air firmware updates (#7)

Status: proposed. Depends on #6 (release pipeline, manifest, Ed25519 signature) and #5 (hardware revision).

## Decisions

| Topic | Decision |
|---|---|
| Update source | GitHub Pages, one manifest per channel: `https://avanseti.github.io/p1-meter-v3/stable.json` and `prerelease.json` (small change in the #6 pages job). Binary and signature URLs come from the manifest. |
| TLS | Pinned root CA bundle (ISRG Root X1, GTS Root R1) compiled into the firmware, via `esp_crt_bundle`-style custom bundle (~3 KB). No unverified HTTPS, no `setInsecure()`. |
| Signature | Ed25519 over `sm-esp32c3.app.bin`; public key `release-signing.pub` compiled in. SHA-256 from the manifest is checked as well. |
| Power | No update after a brown-out or power-on reset within the last 24 h; throttled download (below). |
| Persistence | NVS namespace `ota` (the OTA slots themselves use `otadata`). |

## Flow

1. **Boot**: after WiFi is up and before MQTT starts, `otaBootCheck()` runs with a hard 5 s budget (connect + manifest GET). Timeout or error: log, set backoff, continue normal start-up.
2. **Gate** (any failure skips the check, with a log line): auto-update enabled; `now - last_check >= 5 min` (NVS `last_check`, survives resets; clock = NTP when synced, otherwise a persisted boot counter fallback); backoff not active; reset reason not brown-out/power-on-after-brownout (see Power).
3. **Manifest**: parse `version`, `hardware_revisions`, `min_upgrade_from`, `files`, `signature`. Reject when: hardware revision of the running board is not listed; version is not strictly newer (`YEAR.MONTH.N` compared as integers); running version is older than `min_upgrade_from` (log a "reflash over USB" hint); version equals `rolled_back_version` or is older than/equal to it (NVS).
4. **Download** to the inactive slot with `esp_https_ota` in chunks, hashing SHA-256 while writing. Aborting at any point (WiFi loss, power loss, hash mismatch) leaves the running slot untouched; `otadata` is only switched after verification.
5. **Verify**: SHA-256 equals manifest value; Ed25519 signature (downloaded `.sig`, 64 bytes) verifies over the slot contents (mbedTLS/`libsodium`-free: use the Ed25519 implementation of the core, or Monocypher, MIT, vendored; license check in `THIRD-PARTY-LICENSES.md`). Only then `esp_ota_set_boot_partition()` and reboot.
6. **Pending verify**: the new image boots with `ESP_OTA_IMG_PENDING_VERIFY` (bootloader rollback enabled in the build). It calls `esp_ota_mark_app_valid_cancel_rollback()` only when it has WiFi **and** (a P1 telegram was read **or** MQTT connected), within 5 min. Otherwise it calls `esp_ota_mark_app_invalid_rollback_and_reboot()`; the old image stores `rolled_back_version` in NVS at next boot (detected through `esp_ota_get_state_partition()` == `ABORTED`/`INVALID`). A crash or watchdog reset during the pending state also rolls back (bootloader behaviour).
7. **Periodic**: next check after `24 h + random(0..6 h)`, measured in uptime so it is independent of NTP.

## Reboot-loop protection

- `last_check` in NVS (written before the HTTP request): no check within 5 min, regardless of reset cause.
- Failed check or download: `backoff = min(2^n * 5 min, 24 h)`, `n` in NVS, reset on success.
- `rolled_back_version` blocks that version and older until a newer manifest version exists.

## Power (P1 port: max. 250 mA)

- Skipped when the reset reason is `ESP_RST_BROWNOUT`, or `ESP_RST_POWERON` less than 10 min after a brown-out (NVS flag `brownout_ts`), for 24 h. Brown-out reasons are logged.
- Download: WiFi TX power capped (`WiFi.setTxPower(WIFI_POWER_11dBm)`) and modem power-save kept on, 4 KB reads with a short `delay()` between chunks, target rate about 30-50 KB/s (1.8 MB in about one minute). Rate and cap are constants, to be tuned on the v3.1 prototype under meter power (acceptance criterion).
- The update is also skipped while the LED/other loads are at full duty (status LED stays at its low brightness).

## Data continuity

- Download runs inside the main loop in small steps (`otaStep()`), so the P1 reader keeps draining the UART and MQTT keeps publishing. An update is only started when no publish is in flight (`mqttBusy == false`) and the P1 buffer holds no partial telegram; otherwise it is postponed by 30 s.
- The reboot waits for the same idle condition. Gaps longer than 3 telegram intervals are logged (`OTA gap`).
- The boot check happens before MQTT, so its 5 s timeout is the only start-up delay.

## Settings and control

- WiFiManager portal: checkbox "Automatic updates" (default on) and channel select `stable` / `prerelease`; stored in NVS `ota` (`enabled`, `channel`), separate from the WiFi/MQTT keys so OTA never touches them.
- Auto-update disabled: no check at all, including at boot. The manual trigger still works.
- Local web interface: "Check for update now" button (`POST /update/check`) that bypasses the 24 h interval but not the signature, hardware, version or 5 min minimum rules; "Install" confirms when a newer version is found.

## Observability

- Event log (`GET /logging`) entries: `OTA check start/skip(reason)`, `manifest <version>`, `download start/progress 25%`, `sha256 ok`, `signature ok/FAILED`, `reboot`, `valid`, `rollback(reason)`, `failure(reason)`.
- `GET /data` gets `firmware_version` (already in the MQTT JSON) plus `ota`: `{enabled, channel, last_check, state}`. Dashboard footer shows the version. MQTT payload and signature stay unchanged.

## Build and release changes

- Arduino core: bootloader rollback needs `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`. The prebuilt Arduino bootloader may have it off; if so, implement the pending-verify state ourselves with an NVS `boot_pending` counter and a custom `otadata` flip, or build with a custom bootloader (the bootloader is out of scope to update on fielded kits, so the fallback must work without it). **Spike first** (see steps).
- #6 pages job: publish `stable.json` (latest non-prerelease) and `prerelease.json` (latest of all).
- Hardware revision constant `HW_REVISION` (`v3.0`, `v3.1`), from #5, compared with `hardware_revisions`.
- README: kits flashed with V2.0 have no OTA client and must be reflashed once over USB or the web flasher; the first OTA-capable release is the baseline.

## Spike results (2026-12-02, core 3.3.12, checked in the prebuilt libs, not yet on a board)

- Bootloader rollback is enabled in the prebuilt libs (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`, `CONFIG_APP_ROLLBACK_ENABLE=y`), so the fallback described above is not needed. The Arduino core marks the image valid at start unless the sketch defines `bool verifyRollbackLater() { return true; }`; the firmware must define it and cancel rollback itself. Still to confirm on a board: that a pending image really rolls back after a crash and after `mark_app_invalid`.
- Ed25519: `libespressif__libsodium` ships with the core (`crypto_sign_verify_detached`), so nothing needs vendoring. Check that it links without growing the image much.
- Size: the current app is 1.36 MB of the 1.97 MB slot (69%), leaving about 600 KB for the OTA client and libsodium.

## Implementation steps

1. Spike: confirm rollback support in the bootloader of the pinned core on a real board (decides the verify mechanism). Confirm Ed25519 library and flash/RAM budget in a 1.875 MB slot.
2. NVS state, gate logic, version compare, manifest parser (unit-testable on the host).
3. Download + SHA-256 + signature + slot switch; failure injection tests (cut WiFi, tamper image, unsigned image, wrong hardware, older version).
4. Pending-verify and rollback; `rolled_back_version`.
5. Settings in portal, web button, `/data`, logging.
6. Pages job: channel manifests. Release a test pre-release and update a prototype A -> B on meter power; measure the supply.
7. Docs and CHANGELOG.

## Test plan (maps to the acceptance criteria)

A -> B within interval; check after power cycle / reset / crash; unreachable server (publishing starts within the 5 s budget); reboot loop (server contacted at most every 5 min); broken image rolls back and is not retried; tampered/unsigned image rejected; power or WiFi loss during download; no brown-out on meter power; signature, MQTT payload and stored settings unchanged.

## Open risks

- Bootloader rollback support in the Arduino core (spike).
- Real current draw of a throttled download on the v3.1 prototype; constants are tunable.
- NTP is not available at the very first boot check; the check does not need it (uptime-based timers, persisted counters).
