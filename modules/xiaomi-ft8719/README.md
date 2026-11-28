# `xiaomi_ft8719` Touchscreen Driver (Optional — Replaced Screens Only)

> [!NOTE]
> **Optional module!** You do **NOT** need this if your POCO F1 has a stock Tianma or EBBG display that already works cleanly on stock Mobian 13.

## When You Need This

Some POCO F1 units with **aftermarket / replaced screens** have a hybrid hardware combination:
- Display panel uses the **Tianma NT36672A** DSI profile, while
- Touch controller on I²C `0x38` is **FocalTech FT8719**.

On such units:
- Stock Mobian `tianma` boot image → display works, touch is completely dead.
- Stock Mobian `ebbg` boot image → touch works, but triggers severe **ghost touches** (hundreds of phantom contacts per 5 minutes).

This module (`xiaomi_ft8719`, version `beryllium-2`) ports Xiaomi's `dipper-q-oss` FocalTech driver to mainline Linux `6.18-sdm845` (`mobian-platform.inc`), paired with a hybrid DTB (`panel-tianma-nt36672a` + FT8719 touch node).

See [`../../docs/touchscreen.md`](../../docs/touchscreen.md) and [`../../docs/reinstall.md`](../../docs/reinstall.md) for the full diagnostic procedure (including checking `/recovery/last_kmsg` via `debugfs` to confirm your screen revision).

## Build

```bash
sudo apt install linux-headers-$(uname -r) build-essential
make
modinfo -F version ./xiaomi_ft8719.ko
# Expected: beryllium-2
```

## License

Derived from `MiCode/Xiaomi_Kernel_OpenSource` (`dipper-q-oss`), licensed under `GPL-2.0`.
