# Device Tree (DTB) Patches & Boot Image Builder

On POCO F1 (`xiaomi,beryllium`), the `boot` partition contains `Image.gz` with an appended DTB (`sdm845-xiaomi-beryllium-*.dtb`) plus `initramfs`.

This folder lets you extract the DTB from **any** Mobian kernel `boot.img`, apply only the patches you need, compile it back with `dtc`, optionally embed out-of-tree kernel modules into `initramfs`, and flash safely.

## Available Patches

| Patch | Problem in Stock Mobian 13 | Fix |
|---|---|---|
| [`01-bu64748-af-fix.patch`](01-bu64748-af-fix.patch) | Rear camera autofocus actuator `rohm,bu64748` has wrong I²C address (`0x0c`), causing VCM probe failure | Fixes address to `0x76` (`actuator@76`) |
| [`02-s5k3t1-front-camera.patch`](02-s5k3t1-front-camera.patch) | 20 MP Samsung S5K3T1 front camera is completely absent from mainline DTB | Adds `cam2_default` pinctrl, `camss port@2`, `camera@2d` (`samsung,s5k3t1`), and `reg_cam2_avdd`/`reg_cam2_dvdd` regulators. Pair with [`../modules/s5k3t1/`](../modules/s5k3t1/) |
| [`03-lab-ocp-irq-fix.patch`](03-lab-ocp-irq-fix.patch) | **Major power/heat bug:** when the screen turns off (`bl_power=4`), the PMI8998 `lab` backlight regulator fires **11,819 IRQ/s** (`irq/125-lab-over-current`, `34.8% CPU`, `52–55 °C`) | Removes spurious `ocp` IRQ & `regulator-over-current-protection` from `lab`, **keeping `sc-err` short-circuit protection intact** |

## Step-by-Step Workflow

### 1. Back up current `boot` partition on the phone

```bash
PART=$(readlink -f /dev/disk/by-partlabel/boot)
sudo dd if="$PART" of=stock-boot.img bs=1M status=progress
```

### 2. Extract and decompile DTB

```bash
python3 build-boot.py --base-boot stock-boot.img --extract-dtb stock.dtb
dtc -I dtb -O dts -o stock.dts stock.dtb
```

### 3. Apply desired patches

Either apply unified patches directly:

```bash
patch -p1 < 01-bu64748-af-fix.patch
patch -p1 < 02-s5k3t1-front-camera.patch
patch -p1 < 03-lab-ocp-irq-fix.patch
```

Or use `patch-dtb.py` to cherry-pick cleanly:

```bash
# Example: only the LAB IRQ power fix + rear camera AF fix
python3 patch-dtb.py stock.dts patched.dts --bu64748 --labfix

# Or all three:
python3 patch-dtb.py stock.dts patched.dts --all
```

> [!NOTE]
> `02-s5k3t1-front-camera.patch` references numeric phandles from Mobian 13 (`6.18-sdm845`). On a different kernel version, verify phandle IDs for `tlmm` (`0x4e`), `camcc` (`0xd1`), `vddio` (`0xd8`), and `pmi8998_gpios` (`0xf7`) against your decompiled `camera@10` and `reg_cam0_dvdd` nodes before compiling.

### 4. Recompile DTB

```bash
dtc -I dts -O dtb -o patched.dtb patched.dts
```

### 5. Rebuild `boot.img` (optionally embedding out-of-tree `.ko` modules)

```bash
KVER=$(uname -r)   # e.g. 6.18-sdm845
python3 build-boot.py \
  --base-boot stock-boot.img \
  --dtb patched.dtb \
  --module ../modules/qcom-smbx-charge-limit/qcom_smbx.ko:usr/lib/modules/$KVER/kernel/drivers/power/supply/qcom_smbx.ko.xz \
  --module ../modules/s5k3t1/s5k3t1.ko:usr/lib/modules/$KVER/kernel/drivers/media/i2c/s5k3t1.ko.xz \
  --output poco-boot-patched.img
```

### 6. Test or flash safely

**Recommended first:** temporary boot via fastboot (reverts automatically on next reboot):

```bash
fastboot boot poco-boot-patched.img
```

**Permanent flash from Linux** (always use `flash-boot-safe.sh` — UFS drive letters swap between `/dev/sde45` and `/dev/sdf45` across reboots!):

```bash
sudo ./flash-boot-safe.sh poco-boot-patched.img
```
