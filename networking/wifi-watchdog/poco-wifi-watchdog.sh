#!/bin/bash
# Self-healing Wi-Fi watchdog for POCO F1 (Mobian / ath10k_snoc)
# Runs every 2 minutes via poco-wifi-watchdog.timer.
# Escalates: nmcli reconnect -> restart NetworkManager -> reload ath10k_snoc -> reboot (max 1 per 30 min).

set -u

STATE_DIR="/run/poco-wifi-watchdog"
FAIL_FILE="$STATE_DIR/fails"
REBOOT_STAMP="/var/lib/poco-wifi-watchdog-last-reboot"
FALLBACK_TARGET="${POCO_WATCHDOG_TARGET:-1.1.1.1}"

mkdir -p "$STATE_DIR"

log() {
    logger -t poco-wifi-watchdog "$*"
    echo "[$(date '+%F %T')] $*"
}

detect_gateway() {
    local gw
    gw=$(ip route show default dev wlan0 2>/dev/null | awk '{print $3; exit}')
    if [ -z "$gw" ]; then
        gw=$(ip route show default 2>/dev/null | awk '{print $3; exit}')
    fi
    echo "${gw:-$FALLBACK_TARGET}"
}

# Never let ath10k_snoc power_save stall Wi-Fi
if [ -d /sys/class/net/wlan0 ]; then
    iw dev wlan0 set power_save off 2>/dev/null || true
fi

TARGET=$(detect_gateway)

# Check if wlan0 has IPv4 and can reach the gateway (or fallback target)
if ip -4 addr show dev wlan0 2>/dev/null | grep -q 'inet ' && ping -c 1 -W 3 "$TARGET" >/dev/null 2>&1; then
    if [ -f "$FAIL_FILE" ]; then
        log "Wi-Fi recovered (target $TARGET reachable)."
        rm -f "$FAIL_FILE"
    fi
    exit 0
fi

FAILS=0
[ -f "$FAIL_FILE" ] && FAILS=$(cat "$FAIL_FILE" 2>/dev/null || echo 0)
FAILS=$((FAILS + 1))
echo "$FAILS" > "$FAIL_FILE"

log "Wi-Fi offline (fail #$FAILS, target=$TARGET)."

case "$FAILS" in
    1)
        log "Step 1: nmcli radio wifi on + connect wlan0"
        nmcli radio wifi on 2>/dev/null || true
        nmcli device connect wlan0 2>/dev/null || true
        iw dev wlan0 set power_save off 2>/dev/null || true
        ;;
    2)
        log "Step 2: restart NetworkManager"
        systemctl restart NetworkManager || true
        sleep 5
        nmcli device connect wlan0 2>/dev/null || true
        iw dev wlan0 set power_save off 2>/dev/null || true
        ;;
    3)
        log "Step 3: reload ath10k_snoc driver + restart NetworkManager"
        systemctl stop NetworkManager || true
        modprobe -r ath10k_snoc 2>/dev/null || true
        sleep 2
        modprobe ath10k_snoc 2>/dev/null || true
        sleep 2
        systemctl start NetworkManager || true
        sleep 5
        nmcli device connect wlan0 2>/dev/null || true
        iw dev wlan0 set power_save off 2>/dev/null || true
        ;;
    *)
        NOW=$(date +%s)
        LAST=0
        [ -f "$REBOOT_STAMP" ] && LAST=$(cat "$REBOOT_STAMP" 2>/dev/null || echo 0)
        DIFF=$((NOW - LAST))
        if [ "$DIFF" -ge 1800 ]; then
            log "Step 4: Wi-Fi still down after $FAILS attempts (last reboot ${DIFF}s ago). Rebooting..."
            echo "$NOW" > "$REBOOT_STAMP"
            sync
            systemctl reboot
        else
            log "Step 4: Reboot rate-limited (last reboot ${DIFF}s ago < 1800s). Retrying nmcli..."
            nmcli radio wifi on 2>/dev/null || true
            nmcli device connect wlan0 2>/dev/null || true
        fi
        ;;
esac
