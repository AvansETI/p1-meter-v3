#!/usr/bin/env bash
# Build sm-esp32c3 and put the merged image in webflash/ for the browser flasher.
# Needs arduino-cli in PATH: https://arduino.github.io/arduino-cli/latest/installation/
set -euo pipefail
cd "$(dirname "$0")"

# USB CDC on boot is the default for this board; partitions.csv in this folder selects the
# OTA layout, upload.maximum_size matches its 1.875 MB app partition for the size check.
FQBN="esp32:esp32:lolin_c3_mini"
ESP32_INDEX="https://espressif.github.io/arduino-esp32/package_esp32_index.json"

arduino-cli core update-index --additional-urls "$ESP32_INDEX"
arduino-cli core install esp32:esp32 --additional-urls "$ESP32_INDEX"
arduino-cli lib install WiFiManager ArduinoJson PubSubClient

# One job: a parallel first build of the core was killed on a 4 GB machine
BUILD_DIR="$(mktemp -d)"
arduino-cli compile --jobs 1 --fqbn "$FQBN" --build-property upload.maximum_size=1966080 --output-dir "$BUILD_DIR" --warnings default .

cp "$BUILD_DIR/sm-esp32c3.ino.merged.bin" webflash/sm-esp32c3.merged.bin
cp "$BUILD_DIR/sm-esp32c3.ino.bin" webflash/sm-esp32c3.app.bin
rm -rf "$BUILD_DIR"

ls -l webflash/*.bin
echo "Done. Serve the flasher with:  python3 -m http.server 8000 --directory webflash"
echo "and open http://localhost:8000 in Chrome or Edge."
