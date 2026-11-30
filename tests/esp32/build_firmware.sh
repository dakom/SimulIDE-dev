#!/usr/bin/env bash
# Build one ESP32-S3 test firmware:  tests/esp32/build_firmware.sh <test>   (gpio, uart, ...)
# Needs ESP-IDF (IDF_PATH, default ~/esp/esp-idf). Output: tests/esp32/firmware/build/<test>/
set -euo pipefail
test=${1:?usage: build_firmware.sh <test>}
here=$(cd "$(dirname "$0")/firmware" && pwd)
export IDF_PATH=${IDF_PATH:-$HOME/esp/esp-idf}
. "$IDF_PATH/export.sh" > /dev/null 2>&1
cd "$here"
idf.py -B "build/$test" -D TEST="$test" -D SDKCONFIG="build/$test/sdkconfig" \
       -D SDKCONFIG_DEFAULTS="$here/sdkconfig.defaults" build > "build-$test.log" 2>&1 \
  || { tail -40 "build-$test.log"; exit 1; }
rm -f "build-$test.log"
echo "built $here/build/$test"
