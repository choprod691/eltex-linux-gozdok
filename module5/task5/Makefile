obj-m := netlink_kernel.o

KDIR := /lib/modules/$(shell uname -r)/build

CC := gcc
CFLAGS := -Wall -Wextra -Wpedantic -std=c11

.PHONY: all module clean

all: module netlink_user

module:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

netlink_user: netlink_user.c
	$(CC) $(CFLAGS) -o $@ $<

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
	$(RM) netlink_user
