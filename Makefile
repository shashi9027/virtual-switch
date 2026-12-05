# SPDX-License-Identifier: GPL-2.0
# Top-level makefile: builds the kernel module and the vswitchctl tool

KDIR ?= /lib/modules/$(shell uname -r)/build

.PHONY: all module tools clean install uninstall

all: module tools

module:
	$(MAKE) -C kernel KDIR=$(KDIR)

tools:
	$(MAKE) -C tools

clean:
	$(MAKE) -C kernel KDIR=$(KDIR) clean
	$(MAKE) -C tools clean

install: all
	$(MAKE) -C $(KDIR) M=$(CURDIR)/kernel modules_install
	depmod -A
	install -m 755 tools/vswitchctl /usr/local/sbin/vswitchctl
	@echo "Run:  sudo modprobe vswitch"

uninstall:
	rm -f /usr/local/sbin/vswitchctl
	rm -f /lib/modules/$(shell uname -r)/extra/vswitch.ko
	depmod -A
