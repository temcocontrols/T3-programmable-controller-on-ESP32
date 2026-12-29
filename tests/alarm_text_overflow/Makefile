# Tests fail while alarm text from a control program is copied with an
# unchecked length. Build links the firmware interpreter unchanged.
override CC := gcc
ROOT := ../..
STUBS := stubs
CFLAGS := -std=gnu99 -Wall -Wno-unused -Wno-format -Wno-unused-parameter -g -O1 \
	-fsanitize=address -fno-omit-frame-pointer \
	-I$(STUBS) -I$(ROOT)/temco_bacnet/private -I$(ROOT)/temco_bacnet/include \
	-include $(STUBS)/host_prefix.h
LDFLAGS := -fsanitize=address -lm

OUT := /tmp/alarm_text_overflow_test

.PHONY: test clean

test: $(OUT)
	ASAN_OPTIONS=detect_leaks=0:halt_on_error=1:abort_on_error=1 $(OUT)

$(OUT): alarm_text_overflow_test.c $(ROOT)/temco_bacnet/private/decode.c \
		$(ROOT)/temco_bacnet/private/alarm.c
	$(CC) $(CFLAGS) -o $(OUT) alarm_text_overflow_test.c \
		$(ROOT)/temco_bacnet/private/decode.c \
		$(ROOT)/temco_bacnet/private/alarm.c $(LDFLAGS)

clean:
	rm -f $(OUT)
