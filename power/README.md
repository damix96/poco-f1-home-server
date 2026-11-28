# Power, Thermal & Idle Optimization for POCO F1 (Mobian 13)

Out of the box, Mobian 13 on POCO F1 runs hot (`50–55 °C` idle, `~1.2–1.5 W` even with screen off) because of several mainline SDM845 bugs that prevent CPU sleep states.

## Root Causes & Fixes

| # | Root Cause | Symptom | Fix |
|---|---|---|---|
| 1 | **PMI8998 `lab-over-current` IRQ storm** | When screen turns off (`bl_power=4`), `irq/125-lab-over-current` fires **11,819 IRQ/s** (`34.8% CPU` + `13,124/s IPI1`), locking `cpu0` at 0% sleep | Apply [`../kernel-dts/03-lab-ocp-irq-fix.patch`](../kernel-dts/03-lab-ocp-irq-fix.patch) (removes spurious `ocp` IRQ, keeps `sc-err` short-circuit protection) |
| 2 | **`fastrpc` kernel spam** | Repeated `-22` errors (~30/s) flooding `dmesg`/`journald` and spiking CPU | Install [`blacklist-fastrpc.conf`](blacklist-fastrpc.conf) into `/etc/modprobe.d/` |
| 3 | **`slpi` sensor DSP crash loop** | `5c00000.remoteproc` (`slpi`) hits `USER-PD DOG detects stalled initialization` every 40 s and dumps/restarts continuously | Stopped at boot by [`poco-power-tune.service`](poco-power-tune.service) (`adsp`, `mpss`, `cdsp` untouched) |
| 4 | **Unused cellular daemons** | `ModemManager` and `q6voiced` poll a missing SIM | Disable `ModemManager.service` and `q6voiced.service` (keep Bluetooth if used by Home Assistant) |
| 5 | **Audio ACL crash loop on lockscreen** | `greetd` holds `/dev/snd/*` ACLs before unlock, crashing background audio services in a 5 s restart loop | Add user to `audio` group + install [`99-poco-audio.rules`](99-poco-audio.rules) |
| 6 | **Kernel governor & UFS writeback** | Frequent UFS wakeups & Wi-Fi `power_save` stalls | [`poco-power-tune.service`](poco-power-tune.service) sets `schedutil`, `vm.dirty_writeback_centisecs=1500`, `vm.laptop_mode=5`, `wlan0 power_save off` |

## Before / After Measurements (Screen Off, All Services Running)

| Metric | Before | After |
|---|---|---|
| `lab-over-current` IRQ rate | `11,819 / s` | **`0.0 / s`** |
| Total IRQ + IPI rate | `~25,500 / s` | **`~1,100–1,500 / s`** (~20× drop) |
| `cpu0` deep sleep (`cpu-sleep`) | `0%` | **`78–86%`** |
| `cpu4` deep sleep (`cpu-sleep`) | `~95%` | **`99.0–99.3%`** |
| Idle CPU temperature | `50–55 °C` | **`39–45 °C`** |

## Install

```bash
# 1. Blacklist fastrpc
sudo install -m 644 blacklist-fastrpc.conf /etc/modprobe.d/

# 2. Power-tuning systemd service (schedutil, SLPI stop, dirty writeback, Wi-Fi power_save off)
sudo install -m 644 poco-power-tune.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now poco-power-tune.service

# 3. Audio permissions for headless background services
sudo usermod -aG audio "$USER"
sudo install -m 644 99-poco-audio.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger

# 4. Disable cellular daemons (if no SIM card is used)
sudo systemctl disable --now ModemManager.service q6voiced.service 2>/dev/null || true

# 5. Optional GUI toggle (Phosh/greetd uses only ~0.5-0.8% CPU with screen off,
#    but you can toggle headless mode anytime with `poco-gui off|on|status`)
sudo install -m 755 poco-gui /usr/local/bin/poco-gui
```

## Verify with `power-audit.py`

Run the 8-second diagnostic sampler while the screen is off:

```bash
python3 power-audit.py
```

It prints `lab-over-current` IRQ rate, top 10 IRQs, top 12 CPU processes, `cpuidle` sleep residency for `cpu0`/`cpu4`, CPU temperature, and battery current/voltage.
