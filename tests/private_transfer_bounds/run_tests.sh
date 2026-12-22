#!/bin/sh
# Build and run the private-transfer bounds tests against this tree.
# The suite exits non-zero while an unchecked copy can leave its destination.
set -e
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
HERE=$(CDPATH= cd -- "$(dirname "$0")" && pwd)
BUILD="$HERE/build"
STUB="$HERE/host_stubs"
rm -rf "$BUILD"
mkdir -p "$BUILD" "$STUB"
ln -sfn "$ROOT/temco_bacnet/private/MONITOR.H" "$STUB/monitor.h"
ln -sfn "$ROOT/temco_bacnet/private/bac_point.H" "$STUB/bac_point.h"

{
  echo '#include <stdbool.h>'
  echo '#include <stdint.h>'
  echo '#include "define.h"'
  echo '#define READ_VARIABLES 3'
  echo '#define WRITE_VARIABLES 6'
  echo '#define MULTIPLE_WRITE_VARIABLES 0x10'
  echo '#define CHECKONLINE 0x19'
  echo '#define TEMCO_MODBUS 0xff'
  echo 'extern STR_MODBUS Modbus;'
  sed -n '428,465p' "$ROOT/main/modbus.c"
  sed -n '482,496p' "$ROOT/main/modbus.c"
  sed -n '649,684p' "$ROOT/main/modbus.c"
} > "$BUILD/modbus_excerpt.c"

INC="-I$STUB -I$ROOT/temco_bacnet/include -I$ROOT/temco_bacnet/private -I$ROOT/main"
CFLAGS="-std=gnu11 -fsanitize=address -fno-omit-frame-pointer -g -O1 -Dfar= -include $STUB/hide_timezone.h -Wno-unused -Wno-pointer-sign -Wno-incompatible-pointer-types -Wno-int-conversion -Wno-builtin-declaration-mismatch -Wno-overflow"

compile() {
  src=$1
  base=$(basename "$src" .c)
  gcc $CFLAGS $INC -c "$src" -o "$BUILD/$base.o"
}

compile "$ROOT/temco_bacnet/private/ptransfer.c"
compile "$ROOT/temco_bacnet/src/bacdcode.c"
compile "$ROOT/temco_bacnet/src/bacstr.c"
compile "$ROOT/temco_bacnet/src/bacint.c"
compile "$ROOT/temco_bacnet/src/bacapp.c"
compile "$ROOT/temco_bacnet/src/npdu.c"
compile "$ROOT/temco_bacnet/src/h_npdu.c"
compile "$ROOT/temco_bacnet/src/apdu.c"
compile "$ROOT/temco_bacnet/src/bvlc.c"
compile "$ROOT/temco_bacnet/private/bip.c"
compile "$HERE/host_objects.c"
compile "$HERE/host_stubs.c"
compile "$HERE/test_private_transfer_bounds.c"
compile "$HERE/driver.c"
compile "$BUILD/modbus_excerpt.c"

gcc -fsanitize=address -o "$BUILD/private_transfer_bounds" "$BUILD"/*.o
export ASAN_OPTIONS=detect_leaks=0:halt_on_error=1:abort_on_error=1
"$BUILD/private_transfer_bounds"
