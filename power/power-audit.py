#!/usr/bin/env python3
import glob, os, subprocess, time

def read_irqs():
    out = {}
    for line in open("/proc/interrupts"):
        parts = line.split()
        if not parts or not parts[0].endswith(":"):
            continue
        irq = parts[0][:-1]
        # sum 8 CPUs
        try:
            cnt = sum(int(x) for x in parts[1:9])
        except ValueError:
            continue
        desc = " ".join(parts[9:])
        out[irq] = (cnt, desc)
    return out

def read_proc_cpu():
    res = {}
    for pid in os.listdir("/proc"):
        if not pid.isdigit():
            continue
        try:
            st = open(f"/proc/{pid}/stat").read()
            rp = st.rfind(")")
            comm = st[st.find("(")+1:rp]
            fields = st[rp+2:].split()
            utime, stime = int(fields[11]), int(fields[12])
            res[int(pid)] = (utime + stime, comm)
        except Exception:
            pass
    return res

def read_idle():
    out = {}
    for c in (0, 4):
        d = {}
        for st in sorted(glob.glob(f"/sys/devices/system/cpu/cpu{c}/cpuidle/state*")):
            name = open(f"{st}/name").read().strip()
            t = int(open(f"{st}/time").read().strip())
            u = int(open(f"{st}/usage").read().strip())
            d[name] = (t, u)
        out[c] = d
    return out

irqs1 = read_irqs()
p1 = read_proc_cpu()
id1 = read_idle()
time.sleep(8)
irqs2 = read_irqs()
p2 = read_proc_cpu()
id2 = read_idle()

print("=== LAB-OVER-CURRENT IRQ ===")
for k, (v2, desc) in irqs2.items():
    if "lab" in desc.lower() or "ibb" in desc.lower():
        v1 = irqs1.get(k, (0, ""))[0]
        print(f"  IRQ {k}: total={v2}, delta_8s={v2-v1} ({(v2-v1)/8:.1f}/s) | {desc}")

print("\n=== TOP 10 IRQs (8s delta) ===")
deltas = []
for k, (v2, desc) in irqs2.items():
    v1 = irqs1.get(k, (0, ""))[0]
    if v2 - v1 > 0:
        deltas.append((v2 - v1, k, desc))
for d, k, desc in sorted(deltas, reverse=True)[:10]:
    print(f"  IRQ {k:>4s}: {d/8:7.1f}/s | {desc}")

print("\n=== TOP 12 PROCESSES (8s real CPU%) ===")
clk = os.sysconf(os.sysconf_names["SC_CLK_TCK"])
pdeltas = []
for pid, (t2, comm) in p2.items():
    if pid in p1:
        dt = t2 - p1[pid][0]
        if dt > 0:
            pct = (dt / clk) / 8.0 * 100.0
            pdeltas.append((pct, pid, comm))
for pct, pid, comm in sorted(pdeltas, reverse=True)[:12]:
    print(f"  {pct:5.1f}%  PID {pid:>6d}  {comm}")

print("\n=== CPU FREQS & IDLE (8s) ===")
for c in (0, 4):
    gov = open(f"/sys/devices/system/cpu/cpu{c}/cpufreq/scaling_governor").read().strip()
    freq = int(open(f"/sys/devices/system/cpu/cpu{c}/cpufreq/scaling_cur_freq").read().strip()) // 1000
    parts = []
    for name, (t2, u2) in id2[c].items():
        t1, u1 = id1[c].get(name, (0, 0))
        pct = (t2 - t1) / 8_000_000.0 * 100.0
        parts.append(f"{name}={pct:.1f}% ({(u2-u1)/8:.0f}/s)")
    print(f"  cpu{c}: {gov} @ {freq} MHz | " + ", ".join(parts))

print("\n=== THERMALS & BATTERY ===")
cpu_temps = []
for z in glob.glob("/sys/class/thermal/thermal_zone*"):
    try:
        tp = open(f"{z}/type").read().strip()
        if tp.startswith("cpu"):
            cpu_temps.append(int(open(f"{z}/temp").read().strip()) / 1000.0)
    except Exception:
        pass
cap = open("/sys/class/power_supply/qcom-battery/capacity").read().strip()
btemp = int(open("/sys/class/power_supply/qcom-battery/temp").read().strip()) / 10.0
bcur = int(open("/sys/class/power_supply/qcom-battery/current_now").read().strip()) / 1000.0
bvol = int(open("/sys/class/power_supply/qcom-battery/voltage_now").read().strip()) / 1000.0
cb = open("/sys/class/power_supply/pmi8998-charger/charge_behaviour").read().strip()
online = open("/sys/class/power_supply/pmi8998-charger/online").read().strip()
print(f"  CPU max: {max(cpu_temps) if cpu_temps else '?'}C | Battery: {cap}%, {btemp}C, {bcur:+.1f} mA, {bvol:.0f} mV | USB online={online}, cb={cb}")
print("  uptime:", open("/proc/loadavg").read().strip())
