# `qcom_smbx` Hardware Charge Limit (PMI8998)

Stock Mobian 13 (`6.18-sdm845`) ships `qcom_smbx` without `POWER_SUPPLY_PROP_CHARGE_BEHAVIOUR`, and writing `0` to `current_max` does not stop battery charging. Leaving a phone plugged in 24/7 at 100% degrades and swells the battery.

This patched `qcom_smbx.c` exposes `/sys/class/power_supply/pmi8998-charger/charge_behaviour` (`auto` / `inhibit-charge`) via PMI8998 register `CHARGING_ENABLE_CMD` (`0x42`, bit `0`), paired with a lightweight systemd timer that keeps the battery between `CHARGE_MIN` (30%) and `CHARGE_MAX` (80%).

> [!CAUTION]
> **NEVER run `rmmod qcom_smbx` on a live system!**
> In Linux 6.18 `qcom_smbx.c`, `status_change_work` is not cancelled on module unload. Unloading `qcom_smbx` triggers a kernel Oops (`execute from non-executable memory` / `NULL pointer dereference`) and a 30-second reboot loop.
> Always install the compiled module into both rootfs (`/lib/modules/$(uname -r)/updates/`) **and** `initramfs` (via [`../../kernel-dts/build-boot.py`](../../kernel-dts/build-boot.py)), then reboot cleanly.

## Build & Install

```bash
# 1. Install kernel headers on the phone
sudo apt install linux-headers-$(uname -r) build-essential

# 2. Build module
make

# 3. Install into rootfs updates/
sudo mkdir -p /lib/modules/$(uname -r)/updates
sudo cp qcom_smbx.ko /lib/modules/$(uname -r)/updates/
sudo depmod -a

# 4. Embed into boot.img initramfs so it loads at early boot (see kernel-dts/README.md)
#    Target path in initramfs:
#    usr/lib/modules/$(uname -r)/kernel/drivers/power/supply/qcom_smbx.ko.xz
```

## Install Automatic Charge Limit Timer

```bash
sudo install -m 755 poco-charge-limit.sh /usr/local/bin/poco-charge-limit.sh
sudo install -m 664 -o root -g mobian poco-charge-limit.conf.example /etc/poco-charge-limit.conf
sudo install -m 644 poco-charge-limit.service /etc/systemd/system/
sudo install -m 644 poco-charge-limit.timer /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now poco-charge-limit.timer
```

## Verify After Reboot

```bash
cat /sys/class/power_supply/pmi8998-charger/charge_behaviour
# Expected: [auto] inhibit-charge

# Manual test:
echo inhibit-charge | sudo tee /sys/class/power_supply/pmi8998-charger/charge_behaviour
cat /sys/class/power_supply/qcom-battery/status
# Expected: Not charging (current drops to ~0 mA)
```

## License

`qcom_smbx.c` is derived from the Linux kernel (`GPL-2.0-only`).
