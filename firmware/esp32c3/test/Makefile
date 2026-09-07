# Host-runnable tests for the ESP32-C3 DMS firmware logic.
# Links only the platform-independent sources (no ESP headers).
CC      ?= cc
CFLAGS  ?= -std=c11 -Wall -Wextra -Werror -O2
CPPFLAGS += -I../main -DDMS_HOST_TEST
LIB_SRCS := ../main/dms_codec.c ../main/watchdog.c ../main/alert.c \
            ../main/rx_gate.c ../main/boot.c
TESTS    := test_dms_codec test_watchdog test_alert test_rx_gate test_boot

.PHONY: all build run clean
all: run
build: $(TESTS)
run: build
	@./test_dms_codec
	@./test_watchdog
	@./test_alert
	@./test_rx_gate
	@./test_boot

HEADERS  := ../main/dms_codec.h ../main/watchdog.h ../main/alert.h \
            ../main/rx_gate.h ../main/boot.h

$(TESTS): %: %.c $(LIB_SRCS) $(HEADERS)
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $< $(LIB_SRCS)

clean:
	rm -f $(TESTS)
