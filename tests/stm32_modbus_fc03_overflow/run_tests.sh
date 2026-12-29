#!/bin/sh
# Compile the sensor-board Modbus slave and run the function 3 overflow tests.
# These tests fail while an unchecked read quantity writes past uart_send.
set -eu
cd "$(dirname "$0")/../.."

OUT_DIR="${TMPDIR:-/tmp}/stm32_modbus_fc03_overflow"
mkdir -p "$OUT_DIR"

# -fno-toplevel-reorder keeps the firmware's declaration order. GCC's default
# reordering would move the globals that this slave places after uart_send.
CFLAGS="-std=c11 -Wall -Wextra -O1 -g -fno-common -fno-toplevel-reorder -pthread -I tests/stm32_modbus_fc03_overflow/stubs -I STM32/Multimeter/MODBUS"

gcc $CFLAGS -fsanitize=address,undefined \
	-o "$OUT_DIR/fc03_asan" \
	tests/stm32_modbus_fc03_overflow/test_fc03_overflow.c \
	STM32/Multimeter/MODBUS/modbus.c \
	STM32/Multimeter/MODBUS/crc.c

gcc $CFLAGS \
	-o "$OUT_DIR/fc03_plain" \
	tests/stm32_modbus_fc03_overflow/test_fc03_overflow.c \
	STM32/Multimeter/MODBUS/modbus.c \
	STM32/Multimeter/MODBUS/crc.c

export ASAN_OPTIONS=halt_on_error=1:abort_on_error=1:detect_leaks=0

run() {
	bin=$1
	mode=$2
	echo "== $bin $mode =="
	"$OUT_DIR/$bin" "$mode"
}

run fc03_plain layout
run fc03_plain in-range
run fc03_asan in-range
run fc03_plain max-fit
run fc03_asan max-fit
run fc03_plain bad-crc
run fc03_asan bad-crc
run fc03_plain overflow-254
run fc03_asan overflow-254
run fc03_plain overflow-255
run fc03_asan overflow-255
run fc03_plain overflow-high
run fc03_asan overflow-high
run fc03_plain overflow-id0
run fc03_asan overflow-id0
run fc03_plain overflow-id255
run fc03_asan overflow-id255

echo "all function 3 overflow tests passed"
