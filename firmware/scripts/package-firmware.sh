#!/usr/bin/env bash
# Collects a PlatformIO build into dist/: the OTA image the phone app sends, the
# pieces a first USB flash needs, firmware.json for the app and manifest.json for
# the browser installer (ESP Web Tools). Usage: scripts/package-firmware.sh [version]
set -euo pipefail
cd "$(dirname "$0")/.."

version="${1:-$(cat version.txt)}"
build=.pio/build/esp32s3
out=dist
rm -rf "$out" && mkdir -p "$out"

cp "$build/firmware.bin" "$out/fuji-remote-ota.bin"
cp "$build/bootloader.bin" "$build/partitions.bin" "$build/ota_data_initial.bin" "$out/"

sha=$(shasum -a 256 "$out/fuji-remote-ota.bin" | cut -d' ' -f1)
size=$(wc -c < "$out/fuji-remote-ota.bin" | tr -d ' ')

# Read by the phone app before an over-the-air update.
cat > "$out/firmware.json" <<JSON
{
  "version": "$version",
  "file": "fuji-remote-ota.bin",
  "size": $size,
  "sha256": "$sha"
}
JSON

# Offsets match partitions.csv. nvs (0x9000) is not written, so the recipe library
# on the remote survives a reinstall.
cat > "$out/manifest.json" <<JSON
{
  "name": "Fuji Recipe Remote",
  "version": "$version",
  "new_install_prompt_erase": false,
  "builds": [
    {
      "chipFamily": "ESP32-S3",
      "parts": [
        { "path": "bootloader.bin", "offset": 0 },
        { "path": "partitions.bin", "offset": 32768 },
        { "path": "ota_data_initial.bin", "offset": 65536 },
        { "path": "fuji-remote-ota.bin", "offset": 131072 }
      ]
    }
  ]
}
JSON

echo "packaged $version ($size bytes, sha256 $sha) in $out/"
