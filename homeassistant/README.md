# Home Assistant Container on POCO F1 (Mobian 13)

Runs Home Assistant Container (`linux/arm64`) directly on Mobian with `network_mode: host` and host D-Bus access for native Bluetooth LE (`hci0`).

## 1. Keep the Server Awake When Screen Turns Off

Run [`server-awake.sh`](server-awake.sh) as root to disable automatic GNOME/Phosh idle suspend for both `mobian` and `_greetd` while keeping screen blanking enabled:

```bash
sudo sh server-awake.sh
```

Optionally also mask systemd sleep targets:

```bash
sudo systemctl mask sleep.target suspend.target hibernate.target hybrid-sleep.target
```

## 2. Bluetooth Firmware Fix (Optional — for BLE Devices)

On Mobian `6.18-sdm845`, `hci0` may fail to initialize (`QCA TLV with error stat 0x0 rtype 0x4 (0x5)`) because the generic `/lib/firmware/qca/crnv21.bin` is loaded instead of the device-specific file. Fix it by copying the `beryllium` firmware:

```bash
sudo cp /lib/firmware/updates/qca/beryllium/crnv21.bin /lib/firmware/updates/qca/crnv21.bin
sudo modprobe -r hci_uart && sudo modprobe hci_uart
hciconfig hci0
# Expected: UP RUNNING
```

## 3. Start Home Assistant

```bash
sudo mkdir -p /srv/homeassistant/config
sudo cp compose.yaml /srv/homeassistant/compose.yaml
cd /srv/homeassistant
TZ=Europe/Berlin sudo -E docker compose up -d
```

Open `http://<phone-ip>:8123` in your browser.

## 4. Optional: `hikconnect.unlock_active` Patch (Hik-Connect Intercoms)

If you use the HACS `hikconnect` custom integration with a multi-door intercom (e.g., main entrance + courtyard gate), the upstream integration only exposes per-device unlock calls and does not automatically pick whichever door is currently ringing.

To add a `hikconnect.unlock_active` service:

1. Back up `/srv/homeassistant/config/custom_components/hikconnect/__init__.py` to `__init__.py.bak`.
2. In `async_setup_entry` (or `async_setup`), register a `hikconnect.unlock_active` service handler that iterates through configured Hik-Connect coordinators/devices, checks each device's call status (`call_status == "ringing"`), and calls `unlock()` on the ringing door (with an optional fallback device ID if none is actively ringing).
3. Restart the container (`sudo docker compose restart homeassistant`).

This lets automations or Telegram bots (such as [poco-telegram](https://github.com/damix96/poco-telegram)) expose a single **"Unlock ringing door"** button.
