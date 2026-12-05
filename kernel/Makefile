# SPDX-License-Identifier: GPL-2.0
# Kbuild makefile for the vswitch kernel module

obj-m        += vswitch.o
vswitch-objs := vswitch_core.o  \
                vswitch_fdb.o   \
                vswitch_rx.o    \
                vswitch_vlan.o  \
                vswitch_ioctl.o

KDIR ?= /lib/modules/$(shell uname -r)/build

.PHONY: all clean

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
