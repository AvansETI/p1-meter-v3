#!/usr/bin/env bash
# Build sm-esp32c3 into a local directory and optionally serve a local test copy of the web flasher.
#
#   ./build.sh            build into ./out (override with OUT_DIR)
#   ./build.sh serve      build, assemble ./out/site from site/ and serve it on http://localhost:8000
#
# VERSION (default "dev") is compiled into the firmware as FW_VERSION. Releases are built by
# .github/workflows/release.yml, not by this script. Nothing is written into git-tracked paths.
# Needs arduino-cli in PATH: https://arduino.github.io/arduino-cli/latest/installation/
set -euo pipefail
cd "$(dirname "$0")"

OUT_DIR="${OUT_DIR:-./out}"
VERSION="${VERSION:-dev}"
PORT="${PORT:-8000}"
[[ "$VERSION" =~ ^[A-Za-z0-9._-]+$ ]] || { echo "Invalid VERSION '$VERSION'" >&2; exit 1; }

# USB CDC on boot is the default for this board; partitions.csv in this folder selects the
# OTA layout, upload.maximum_size matches its 1.875 MB app partition for the size check.
# The versions are the pins of the release workflow.
FQBN="esp32:esp32:lolin_c3_mini"
ESP32_INDEX="https://espressif.github.io/arduino-esp32/package_esp32_index.json"
CORE_VERSION="3.3.12"
WIFIMANAGER_VERSION="2.0.17"
ARDUINOJSON_VERSION="7.4.3"

arduino-cli core update-index --additional-urls "$ESP32_INDEX"
arduino-cli core install "esp32:esp32@$CORE_VERSION" --additional-urls "$ESP32_INDEX"
arduino-cli lib install "WiFiManager@$WIFIMANAGER_VERSION" "ArduinoJson@$ARDUINOJSON_VERSION"

mkdir -p "$OUT_DIR"
BUILD_DIR="$OUT_DIR/build"

# TLS send buffer of 4 KB, as in the releases; SMALL_TLS=false builds with the stock ESP32 core
SDK=()
if [ "${SMALL_TLS:-true}" = "true" ]; then
  SDK_PATH=$(python3 ../../tools/small_tls_sdk.py "$OUT_DIR/sdk")
  SDK=(--build-property "compiler.sdk.path=$SDK_PATH")
fi

# One job: a parallel first build of the core was killed on a 4 GB machine
arduino-cli compile --jobs 1 --fqbn "$FQBN" ${SDK[@]+"${SDK[@]}"} \
  --build-property upload.maximum_size=1966080 \
  --build-property "compiler.cpp.extra_flags=-DFW_VERSION=\"$VERSION\"" \
  --output-dir "$BUILD_DIR" --warnings default .

cp "$BUILD_DIR/sm-esp32c3.ino.merged.bin" "$OUT_DIR/sm-esp32c3.merged.bin"
cp "$BUILD_DIR/sm-esp32c3.ino.bin" "$OUT_DIR/sm-esp32c3.app.bin"
ls -l "$OUT_DIR"/*.bin

if [ "${1:-}" != "serve" ]; then
  echo "Done. Run './build.sh serve' to try the web flasher locally."
  exit 0
fi

# Local test copy of the site, same layout as the one deployed by the release workflow
SITE_DIR="$OUT_DIR/site"
rm -rf "$SITE_DIR"
mkdir -p "$SITE_DIR/firmware/$VERSION" "$SITE_DIR/licenses"
cp "$OUT_DIR/sm-esp32c3.merged.bin" "$OUT_DIR/sm-esp32c3.app.bin" "$SITE_DIR/firmware/$VERSION/"
cp ../../LICENSE "$SITE_DIR/licenses/LICENSE.txt"
cp ../../NOTICE "$SITE_DIR/licenses/NOTICE.txt"
cp ../../THIRD-PARTY-LICENSES.md "$SITE_DIR/licenses/"
cat > "$SITE_DIR/manifest.json" <<EOF
{
  "name": "MNEXT P1 Smart Meter (local test build)",
  "version": "$VERSION",
  "new_install_prompt_erase": true,
  "builds": [
    { "chipFamily": "ESP32-C3", "parts": [{ "path": "firmware/$VERSION/sm-esp32c3.merged.bin", "offset": 0 }] }
  ]
}
EOF
sed -e "s|@VERSION@|$VERSION|g" \
    -e "s|@RELEASE_URL@|#|g" \
    -e "s|@SOURCE_URL@|#|g" \
    -e "s|@CORE_VERSION@|$CORE_VERSION|g" \
    -e "s|@WIFIMANAGER_VERSION@|$WIFIMANAGER_VERSION|g" \
    -e "s|@ARDUINOJSON_VERSION@|$ARDUINOJSON_VERSION|g" \
    ../../site/index.html > "$SITE_DIR/index.html"
cp ../../site/style.css "$SITE_DIR/style.css"

echo "Serving the local test site on http://localhost:$PORT (Chrome or Edge; Ctrl+C to stop)."
python3 -m http.server "$PORT" --directory "$SITE_DIR"
