# `s5k3t1` Front Camera Kernel Driver (Samsung 20 MP)

Out-of-tree V4L2 subdevice driver for the POCO F1 20 MP front camera sensor **Samsung S5K3T1** (chip ID `0x3141`, I²C address `0x2d` on `cci/i2c-bus@0`), which is missing from mainline Linux `6.18`.

Requires the companion Device Tree patch [`../../kernel-dts/02-s5k3t1-front-camera.patch`](../../kernel-dts/02-s5k3t1-front-camera.patch) (which adds `cam2_default` pinctrl, `camss port@2`, `camera@2d`, and `reg_cam2_avdd` / `reg_cam2_dvdd`).

## Build & Install

```bash
sudo apt install linux-headers-$(uname -r) build-essential
make

sudo mkdir -p /lib/modules/$(uname -r)/updates
sudo cp s5k3t1.ko /lib/modules/$(uname -r)/updates/
sudo depmod -a
```

Optionally embed `s5k3t1.ko` into `boot.img` initramfs using [`../../kernel-dts/build-boot.py`](../../kernel-dts/build-boot.py) at `usr/lib/modules/$(uname -r)/kernel/drivers/media/i2c/s5k3t1.ko.xz`.

## Verify

```bash
dmesg | grep -i s5k3t1
cam -l
# Should list /base/soc@0/cci@ac4a000/i2c-bus@0/camera@2d alongside rear camera@10
```

See [`../../camera/README.md`](../../camera/README.md) for `libcamera` / GStreamer capture setup.

## License

`s5k3t1.c` and `s5k3t1_regs.h` are licensed under `GPL-2.0`.
