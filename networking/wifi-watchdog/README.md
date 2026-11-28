# Self-Healing Wi-Fi Watchdog (`ath10k_snoc`)

## Why This Is Needed

On mainline SDM845 (`xiaomi,beryllium`), the `ath10k_snoc` Wi-Fi driver has two known quirks:
1. **Occasional boot firmware probe timeout** (`ath10k_snoc: Service connect timeout` / `failed to connect htt (-110)`), leaving the phone with no `wlan0` interface after a reboot.
2. **Wi-Fi power-save stalls:** enabling `iw dev wlan0 set power_save on` causes intermittent link drops and high SSH latency.

This watchdog runs every 2 minutes, enforces `iw dev wlan0 set power_save off`, automatically detects your default gateway (`ip route show default`, falling back to `1.1.1.1` if no route exists), and escalates recovery:

1. **Fail #1 (2 min):** `nmcli radio wifi on` + `nmcli device connect wlan0`
2. **Fail #2 (4 min):** `systemctl restart NetworkManager`
3. **Fail #3 (6 min):** reload `ath10k_snoc` kernel module + restart `NetworkManager`
4. **Fail #4 (8 min):** controlled `systemctl reboot` (rate-limited to max once per 30 minutes via `/var/lib/poco-wifi-watchdog-last-reboot` to prevent boot loops)

## Install

```bash
sudo install -m 755 poco-wifi-watchdog.sh /usr/local/bin/poco-wifi-watchdog
sudo install -m 644 poco-wifi-watchdog.service /etc/systemd/system/
sudo install -m 644 poco-wifi-watchdog.timer /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now poco-wifi-watchdog.timer
```

Check logs:

```bash
journalctl -t poco-wifi-watchdog -n 50
```
