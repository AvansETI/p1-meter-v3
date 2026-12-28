# Smaller TLS send buffer

## Goal

More free memory for TLS. The stock ESP32 core allocates a 16 KB receive and a 16 KB send buffer per TLS
connection. The kit only sends small messages, so a 4 KB send buffer is enough: about 12 KB less per connection.
This was out of scope in #154.

## Design

- `tools/small_tls_sdk.py` compiles only the TLS objects of `libmbedtls_2.a` again, with
  `CONFIG_MBEDTLS_ASYMMETRIC_CONTENT_LEN`, from the mbedTLS commit of the ESP-IDF version in the core. The result
  is a copy of the SDK made of links, plus that one library. The installed core is not changed.
- The build uses it with `--build-property compiler.sdk.path=<path>`.
- The receive buffer stays 16 KB: a server may send records of that size.
- Longer outgoing data is split over several records; the MQTT and HTTP clients already write in a loop.

## Going back

Set `SMALL_TLS` to `"false"` in `.github/workflows/ci.yml` and `release.yml` (or run
`SMALL_TLS=false ./build.sh`) and release. The build is then the stock one; kits get it as a normal update.

## Core upgrade

The script stops when the SDK has another ESP-IDF commit. Update `CORE_VERSION`, `IDF_COMMIT` and
`MBEDTLS_COMMIT` in it, or switch `SMALL_TLS` off.

## To be confirmed on a kit (beta)

- MQTT over TLS and the update download work.
- Free memory and the largest free block during an update and with TLS connected (`/api/status`), compared with
  the previous beta.
