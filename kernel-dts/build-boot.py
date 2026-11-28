#!/usr/bin/env python3
"""Rebuild a POCO F1 (beryllium) Android boot.img with a new DTB and/or initramfs kernel modules.

Works for any Mobian kernel version. Does NOT flash or touch the phone.

Examples:
  # Extract appended DTB from an existing boot.img:
  python3 build-boot.py --base-boot stock-boot.img --extract-dtb stock.dtb

  # Replace DTB only:
  python3 build-boot.py --base-boot stock-boot.img --dtb patched.dtb --output new-boot.img

  # Replace DTB and embed out-of-tree kernel modules into initramfs:
  python3 build-boot.py --base-boot stock-boot.img --dtb patched.dtb \
      --module qcom_smbx.ko:usr/lib/modules/6.18-sdm845/kernel/drivers/power/supply/qcom_smbx.ko.xz \
      --module s5k3t1.ko:usr/lib/modules/6.18-sdm845/kernel/drivers/media/i2c/s5k3t1.ko.xz \
      --output new-boot.img
"""
from __future__ import annotations

import argparse
import gzip
import hashlib
import lzma
import struct
from pathlib import Path

FDT_MAGIC = b"\xd0\x0d\xfe\xed"
MAX_BOOT_SIZE = 64 * 1024 * 1024  # POCO F1 boot partition is 64 MiB


def padded(data: bytes, align: int) -> bytes:
    return data + bytes(-len(data) % align)


def build_cpio_overlay(modules: list[tuple[Path, str]]) -> bytes:
    entries: list[tuple[str, int, bytes]] = []
    for src_ko, dest_path in modules:
        raw = src_ko.read_bytes()
        if dest_path.endswith(".xz") and not src_ko.name.endswith(".xz"):
            payload = lzma.compress(raw, format=lzma.FORMAT_XZ, check=lzma.CHECK_CRC32)
        else:
            payload = raw
        entries.append((dest_path.lstrip("/"), 0o100644, payload))
        print(f"EMBED:  {src_ko.name} -> {dest_path} ({len(payload)} bytes)")

    entries.append(("TRAILER!!!", 0, b""))

    archive = b""
    for ino, (name, mode, data) in enumerate(entries, 200):
        path_b = name.encode("ascii") + b"\0"
        hdr = b"070701" + b"".join(
            f"{v:08x}".encode("ascii")
            for v in (ino, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(path_b), 0)
        )
        archive += padded(hdr + path_b, 4) + padded(data, 4)
    return gzip.compress(padded(archive, 512), mtime=0)


def main() -> None:
    parser = argparse.ArgumentParser(description="Extract DTB or rebuild POCO F1 Android boot.img")
    parser.add_argument("--base-boot", type=Path, required=True, help="Source boot.img")
    parser.add_argument("--extract-dtb", type=Path, help="Extract appended DTB to this path and exit")
    parser.add_argument("--dtb", type=Path, help="Replacement compiled .dtb file")
    parser.add_argument(
        "--module",
        action="append",
        default=[],
        metavar="LOCAL_KO:INITRAMFS_PATH",
        help="Embed .ko into initramfs (auto-XZ compressed if INITRAMFS_PATH ends with .xz)",
    )
    parser.add_argument("--output", type=Path, help="Output boot.img path")
    args = parser.parse_args()

    image = args.base_boot.read_bytes()
    if image[:8] != b"ANDROID!":
        raise SystemExit("ERROR: base-boot is not a valid Android boot image (missing ANDROID! magic)")

    ks, _, rs = struct.unpack_from("<3I", image, 8)
    page = struct.unpack_from("<I", image, 36)[0]

    old_kernel = image[page : page + ks]
    ram_off = page + len(padded(old_kernel, page))
    base_ram = image[ram_off : ram_off + rs]

    fdt_idx = old_kernel.find(FDT_MAGIC)
    if fdt_idx <= 0:
        raise SystemExit("ERROR: appended FDT magic (0xd00dfeed) not found in kernel")

    if args.extract_dtb:
        dtb_bytes = old_kernel[fdt_idx:]
        args.extract_dtb.write_bytes(dtb_bytes)
        print(f"Extracted DTB ({len(dtb_bytes)} bytes) -> {args.extract_dtb}")
        return

    if not args.output:
        raise SystemExit("ERROR: --output is required when building a boot image")

    if args.dtb:
        new_dtb = args.dtb.read_bytes()
        if new_dtb[:4] != FDT_MAGIC:
            raise SystemExit(f"ERROR: {args.dtb} is not a valid DTB file")
        new_kernel = old_kernel[:fdt_idx] + new_dtb
        print(f"DTB:    {len(old_kernel) - fdt_idx} bytes -> {len(new_dtb)} bytes")
    else:
        new_kernel = old_kernel

    if args.module:
        parsed_mods: list[tuple[Path, str]] = []
        for spec in args.module:
            if ":" not in spec:
                raise SystemExit(f"ERROR: invalid --module spec '{spec}', expected LOCAL_KO:INITRAMFS_PATH")
            local_s, dest_s = spec.split(":", 1)
            parsed_mods.append((Path(local_s), dest_s))
        overlay = build_cpio_overlay(parsed_mods)
        ram = padded(base_ram, 4) + overlay
    else:
        ram = base_ram

    hdr = bytearray(image[:page])
    struct.pack_into("<I", hdr, 8, len(new_kernel))
    struct.pack_into("<I", hdr, 16, len(ram))
    digest = hashlib.sha1()
    for block in (new_kernel, ram, b""):
        digest.update(block + struct.pack("<I", len(block)))
    hdr[576:608] = digest.digest() + bytes(12)

    out_bytes = bytes(hdr) + padded(new_kernel, page) + padded(ram, page)
    if len(out_bytes) > MAX_BOOT_SIZE:
        raise SystemExit(f"ERROR: output image ({len(out_bytes)} bytes) exceeds 64 MiB boot partition")

    args.output.write_bytes(out_bytes)
    print(f"OUTPUT: {args.output} ({len(out_bytes)} bytes)")
    print(f"SHA256: {hashlib.sha256(out_bytes).hexdigest()}")


if __name__ == "__main__":
    main()
