# Host build of the BACnet/IP private-transfer path.
# Case aliases match the Windows tree this firmware is built on.
ROOT := ../..
HOST_INC := host_include
BUILD := build

CC := gcc
CFLAGS := -std=gnu11 -w -g -O0 -fno-strict-aliasing \
	-include $(HOST_INC)/preamble.h \
	-I$(HOST_INC) \
	-I$(ROOT)/temco_bacnet/include \
	-I$(ROOT)/temco_bacnet/private \
	-I$(ROOT)/main

SRCS := \
	$(ROOT)/temco_bacnet/private/ptransfer.c \
	$(ROOT)/temco_bacnet/private/bip.c \
	$(ROOT)/temco_bacnet/src/datalink.c \
	$(ROOT)/temco_bacnet/src/bvlc.c \
	$(ROOT)/temco_bacnet/src/h_npdu.c \
	$(ROOT)/temco_bacnet/src/npdu.c \
	$(ROOT)/temco_bacnet/src/apdu.c \
	$(ROOT)/temco_bacnet/src/bacdcode.c \
	$(ROOT)/temco_bacnet/src/bacint.c \
	$(ROOT)/temco_bacnet/src/bacstr.c \
	$(ROOT)/temco_bacnet/src/bacapp.c \
	$(ROOT)/temco_bacnet/src/bacreal.c \
	$(ROOT)/temco_bacnet/src/datetime.c \
	$(ROOT)/temco_bacnet/src/s_upt.c \
	host_identity.c \
	host_stubs.c \
	test_private_transfer_auth.c

.PHONY: test aliases clean

test: aliases $(BUILD)/private_transfer_auth_test
	$(BUILD)/private_transfer_auth_test

$(BUILD)/private_transfer_auth_test: $(SRCS) | $(BUILD)
	$(CC) $(CFLAGS) -o $@ $(SRCS)

$(BUILD):
	mkdir -p $(BUILD)

aliases:
	ln -sfn bac_point.H $(ROOT)/temco_bacnet/private/bac_point.h
	ln -sfn MONITOR.H $(ROOT)/temco_bacnet/private/monitor.h

clean:
	rm -rf $(BUILD)
	rm -f $(ROOT)/temco_bacnet/private/bac_point.h $(ROOT)/temco_bacnet/private/monitor.h
