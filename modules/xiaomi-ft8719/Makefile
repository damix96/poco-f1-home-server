obj-m := xiaomi_ft8719.o
xiaomi_ft8719-y := focaltech_core.o focaltech_i2c.o focaltech_ex_mode.o

KDIR ?= /lib/modules/$(shell uname -r)/build

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) clean
