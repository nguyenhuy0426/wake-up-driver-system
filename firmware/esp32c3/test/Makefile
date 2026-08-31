# Host-runnable tests for the ESP32-C3 DMS firmware logic.
# Links only the platform-independent sources (no ESP headers).
CC      ?= cc
CFLAGS  ?= -std=c11 -Wall -Wextra -Werror -O2
CPPFLAGS += -I../main -DDMS_HOST_TEST
LIB_SRCS := ../main/dms_codec.c ../main/watchdog.c ../main/alert.c
TESTS    := test_dms_codec test_watchdog test_alert

.PHONY: all build run clean
all: run
build: $(TESTS)
run: build
	@./test_dms_codec
	@./test_watchdog
	@./test_alert

$(TESTS): %: %.c $(LIB_SRCS) ../main/dms_codec.h ../main/watchdog.h ../main/alert.h
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $< $(LIB_SRCS)

clean:
	rm -f $(TESTS)
