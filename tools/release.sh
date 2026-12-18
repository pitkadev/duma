#!/usr/bin/env bash
# Builds the files of a release into dist/:
#   Duma-<version>.bin        the app alone, for launchers (Pusk, M5Launcher...) and OTA
#   Duma-<version>-full.bin   the whole flash from 0x0, for M5Burner / esptool / web flashers
#   SHA256SUMS.txt
#
#   tools/release.sh
#
# Needs PlatformIO (pio).
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD
PIO=${PIO:-pio}
command -v "$PIO" >/dev/null || PIO=$HOME/.platformio/penv/bin/pio

VERSION=$(sed -n 's/.*-DDUMA_VERSION=\\"\(.*\)\\".*/\1/p' platformio.ini)
[ -n "$VERSION" ] || { echo "no DUMA_VERSION in platformio.ini" >&2; exit 1; }

"$PIO" run
B=.pio/build/duma
BOOT_APP0=$(ls "$HOME"/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin)
mkdir -p dist
rm -f dist/Duma-*.bin dist/SHA256SUMS.txt
cp "$B/firmware.bin" "dist/Duma-$VERSION.bin"
"$PIO" pkg exec --package platformio/tool-esptoolpy -- esptool.py --chip esp32s3 merge_bin \
  -o "$ROOT/dist/Duma-$VERSION-full.bin" --flash_mode keep --flash_freq keep --flash_size 8MB \
  0x0 "$ROOT/$B/bootloader.bin" 0x8000 "$ROOT/$B/partitions.bin" 0xe000 "$BOOT_APP0" 0x10000 "$ROOT/$B/firmware.bin"
(cd dist && sha256sum "Duma-$VERSION.bin" "Duma-$VERSION-full.bin" > SHA256SUMS.txt)
ls -la dist
