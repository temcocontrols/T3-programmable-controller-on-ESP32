# Host build of the meter Modbus handler.
# host/regfile.ld places test[300] at the end of a page. The test marks the
# following pages inaccessible, so a load or store past the register file
# raises SIGSEGV.
#
#   make -C STM32/Multimeter/test test
#
# Run from the repository root. The suite exits non-zero while the
# out-of-bounds accesses are still present.

ROOT := ../../..
MODBUS := $(ROOT)/STM32/Multimeter/MODBUS
HOST := host

CC := gcc
CFLAGS := -std=c11 -Wall -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter \
	-O1 -g -fno-omit-frame-pointer -fno-common -fdata-sections -no-pie
CPPFLAGS := -I$(HOST) -I$(MODBUS)
LDFLAGS := -no-pie -Wl,-T,$(HOST)/regfile.ld

OUT := /tmp/modbus-register-bounds-test

SRCS := modbus_register_bounds_test.c \
	$(HOST)/usart_peripheral.c \
	$(MODBUS)/modbus.c \
	$(MODBUS)/crc.c

TESTS := \
	in_range_write_and_read \
	bad_crc_does_not_write \
	wrong_id_does_not_write \
	write_address_300 \
	write_address_1000 \
	write_address_500_broadcast \
	write_address_750_id_zero \
	read_address_300 \
	read_address_1001 \
	read_span_crosses_end \
	read_address_400_broadcast \
	read_address_900_id_zero \
	multiple_write_high_address

.PHONY: test clean $(TESTS)

test: $(OUT)
	@fail=0; \
	for t in $(TESTS); do \
	  $(OUT) $$t; \
	  status=$$?; \
	  if [ $$status -ne 0 ]; then \
	    echo "FAIL $$t (exit $$status)"; \
	    fail=1; \
	  fi; \
	done; \
	exit $$fail

$(OUT): $(SRCS)
	$(CC) $(CFLAGS) $(CPPFLAGS) $(SRCS) -o $(OUT) $(LDFLAGS)

clean:
	rm -f $(OUT)
