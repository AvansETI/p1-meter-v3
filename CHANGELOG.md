# Changelog

All notable changes to the firmware are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/).
Versions are `YEAR.MONTH.N` (calendar month of the release, `N` counts up within a month);
the git tag has the same name without a `v`.

## [Unreleased]

## [2026.12.0] - 2026-12-02

Firmware V2.1 (`firmware/sm-esp32c3`, hardware v3.0 and v3.1).

### Added

- New attribute `timestamp` in the MQTT payload: the Unix time (UTC, whole seconds) at which the
  P1 telegram was received, taken from NTP (`pool.ntp.org`, `time.google.com`). The attribute is
  omitted while the time is not synchronised yet.
- The firmware reports its release version in the start-up log entry and as `firmware_version` in `GET /data`.

### Changed

- Messages with a `timestamp` are published with QoS 1, messages without with QoS 0.
- The MQTT client switched from PubSubClient to the ESP-IDF MQTT client (part of the esp32
  core; no extra library). It runs in its own task and reconnects every 60 s by itself.
  The unused subscription to the own topic is dropped.
