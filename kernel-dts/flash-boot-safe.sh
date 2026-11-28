#!/bin/bash
# Safely flash a boot.img to the POCO F1 (beryllium) boot partition from Linux.
#
# CRITICAL: UFS drive letters swap across reboots (/dev/sde45 <-> /dev/sdf45).
# Never hardcode /dev/sde45! Always resolve /dev/disk/by-partlabel/boot and verify SHA-256 readback.
#
# Usage: sudo ./flash-boot-safe.sh /path/to/new-boot.img

set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
    echo "ERROR: run as root (sudo $0 <boot.img>)" >&2
    exit 1
fi

IMG="${1:-}"
if [ -z "$IMG" ] || [ ! -f "$IMG" ]; then
    echo "Usage: sudo $0 <path/to/boot.img>" >&2
    exit 2
fi

# Verify Android boot magic
MAGIC="$(head -c 8 "$IMG" | tr -d '\0')"
if [ "$MAGIC" != "ANDROID!" ]; then
    echo "ERROR: $IMG does not start with ANDROID! magic" >&2
    exit 1
fi

SIZE="$(stat -c %s "$IMG")"
if [ "$SIZE" -gt 67108864 ]; then
    echo "ERROR: $IMG ($SIZE bytes) exceeds 64 MiB boot partition" >&2
    exit 1
fi

PART="$(readlink -f /dev/disk/by-partlabel/boot)"
case "$PART" in
    /dev/sd?45)
        ;;
    *)
        echo "ERROR: unexpected boot partition path '$PART' (expected /dev/sd?45)" >&2
        exit 1
        ;;
esac

BACKUP="/var/backups/poco-boot-backup-$(date +%Y%m%d-%H%M%S).img"
mkdir -p /var/backups
echo "Backing up current $PART -> $BACKUP ..."
dd if="$PART" of="$BACKUP" bs=1M status=progress conv=fsync
echo "Backup SHA-256: $(sha256sum "$BACKUP" | awk '{print $1}')"

EXPECTED_SHA="$(sha256sum "$IMG" | awk '{print $1}')"
echo "Flashing $IMG ($SIZE bytes, SHA-256: $EXPECTED_SHA) -> $PART ..."
dd if="$IMG" of="$PART" bs=1M conv=fsync status=progress
sync

echo "Verifying SHA-256 readback ($SIZE bytes) ..."
ACTUAL_SHA="$(head -c "$SIZE" "$PART" | sha256sum | awk '{print $1}')"
if [ "$ACTUAL_SHA" != "$EXPECTED_SHA" ]; then
    echo "CRITICAL ERROR: SHA-256 mismatch after flashing!" >&2
    echo "  expected: $EXPECTED_SHA" >&2
    echo "  actual:   $ACTUAL_SHA" >&2
    echo "DO NOT REBOOT! Restore from $BACKUP immediately." >&2
    exit 1
fi

echo "SUCCESS: boot partition verified ($PART, SHA-256: $ACTUAL_SHA)."
echo "You can now safely reboot."
