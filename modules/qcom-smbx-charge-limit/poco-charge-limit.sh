#!/bin/sh
set -eu
CONF=/etc/poco-charge-limit.conf
CAP_FILE=/sys/class/power_supply/qcom-battery/capacity
CB_FILE=/sys/class/power_supply/pmi8998-charger/charge_behaviour
[ -r "$CAP_FILE" ] && [ -w "$CB_FILE" ] || exit 0

CHARGE_MIN=30
CHARGE_MAX=80
if [ -r "$CONF" ]; then
    while IFS='=' read -r k v; do
        case "$k" in
            CHARGE_MIN) CHARGE_MIN="$v" ;;
            CHARGE_MAX) CHARGE_MAX="$v" ;;
        esac
    done < "$CONF"
fi

case "$CHARGE_MIN" in ''|*[!0-9]*) CHARGE_MIN=30 ;; esac
case "$CHARGE_MAX" in ''|*[!0-9]*) CHARGE_MAX=80 ;; esac
if [ "$CHARGE_MIN" -lt 10 ] || [ "$CHARGE_MAX" -gt 95 ] || [ "$CHARGE_MIN" -ge "$CHARGE_MAX" ]; then
    CHARGE_MIN=30
    CHARGE_MAX=80
fi

CAP=$(cat "$CAP_FILE")
CUR=$(cat "$CB_FILE")
if [ "$CAP" -ge "$CHARGE_MAX" ]; then
    case "$CUR" in
        *"[inhibit-charge]"*) ;;
        *) echo inhibit-charge > "$CB_FILE" ;;
    esac
elif [ "$CAP" -le "$CHARGE_MIN" ]; then
    case "$CUR" in
        *"[auto]"*) ;;
        *) echo auto > "$CB_FILE" ;;
    esac
fi
