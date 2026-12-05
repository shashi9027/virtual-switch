# SPDX-License-Identifier: GPL-2.0
# Userspace control tool

CC     ?= gcc
CFLAGS ?= -O2 -Wall -Wextra

.PHONY: all clean

all: vswitchctl

vswitchctl: vswitchctl.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f vswitchctl
