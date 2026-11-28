# Native Windows USB Ethernet (RNDIS + MS OS Descriptors)

## Problem in Stock Mobian

Stock `/usr/sbin/mobile-usb-gadget` configures `ecm.usb0` (`CDC ECM`, PID `0x0104`). Windows 10/11 does **not** ship a built-in CDC ECM driver, so plugging the phone into a Windows PC leaves an unknown device in Device Manager — cutting off your fallback USB SSH channel if Wi-Fi ever goes down. Switching to `ncm.usb0` without Microsoft OS descriptors also fails to bind automatically on Windows.

## Fix

This drop-in replacement switches `mobile-usb-gadget` to **`rndis.usb0`** (`usb_f_rndis`, PID `0x0106`, `bDeviceClass=0xEF/0x02/0x01`, `MaxPower=500mA`) with **Microsoft OS Descriptors** (`MSFT100`, `compatible_id=RNDIS`, `sub_compatible_id=5162001`).

Windows 10/11 automatically binds `Remote NDIS Compatible Device` with **zero manual driver installation and no admin rights**, giving you reliable fallback SSH over USB at **`10.66.0.1`** (Mobian's default `usb0` address).

## Install

```bash
# Back up stock script
sudo cp /usr/sbin/mobile-usb-gadget /usr/sbin/mobile-usb-gadget.bak

# Install RNDIS script
sudo install -m 755 mobile-usb-gadget /usr/sbin/mobile-usb-gadget

# Re-initialize gadget (or reboot)
sudo /usr/sbin/mobile-usb-gadget reset
sudo /usr/sbin/mobile-usb-gadget setup
```

Then from Windows:

```powershell
ssh mobian@10.66.0.1
```
