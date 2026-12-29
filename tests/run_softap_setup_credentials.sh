#!/bin/bash
# Host build of the setup-AP credential tests. Links the firmware sources
# with stand-ins for ESP-IDF 5.5.3 platform calls.
set -eu
cd "$(dirname "$0")/.."
ROOT="$(pwd)"
OUT="${TMPDIR:-/tmp}/softap_setup_credentials_test"
gcc -std=c11 -D_GNU_SOURCE -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-but-set-variable \
  -Wno-pointer-sign -Wno-format \
  -I "$ROOT/tests/host/include" \
  -I "$ROOT/main" \
  -I "$ROOT/temco_bacnet/include" \
  -o "$OUT" \
  "$ROOT/tests/softap_setup_credentials_test.c" \
  "$ROOT/tests/host/idf_stubs.c" \
  "$ROOT/tests/host/firmware_glue.c" \
  "$ROOT/main/wifi_web_server.c" \
  "$ROOT/main/wifi.c"
"$OUT"
