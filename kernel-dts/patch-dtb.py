#!/usr/bin/env python3
"""Patch a decompiled POCO F1 (sdm845-xiaomi-beryllium) DTS file.

Supports cherry-picking individual fixes:
  --bu64748   Fix rear camera autofocus actuator I2C address (0x0c -> 0x76)
  --frontcam  Add Samsung S5K3T1 20MP front camera node, pinctrl, camss port@2, regulators
  --labfix    Remove spurious lab-over-current (ocp) IRQ that causes 11.8k IRQ/s storm when screen is off
  --all       Apply all three patches (default if no individual flag is given)
"""
from __future__ import annotations

import argparse
import re
from pathlib import Path

CAM2_PINCTRL = """
\t\t\tcam2_default {
\t\t\t\tphandle = <0x120>;

\t\t\t\trst {
\t\t\t\t\tpins = "gpio104";
\t\t\t\t\tfunction = "gpio";
\t\t\t\t\tdrive-strength = <0x02>;
\t\t\t\t\tbias-disable;
\t\t\t\t};

\t\t\t\tavdd {
\t\t\t\t\tpins = "gpio29";
\t\t\t\t\tfunction = "gpio";
\t\t\t\t\tdrive-strength = <0x02>;
\t\t\t\t\tbias-disable;
\t\t\t\t};

\t\t\t\tmclk2 {
\t\t\t\t\tpins = "gpio15";
\t\t\t\t\tfunction = "cam_mclk";
\t\t\t\t\tdrive-strength = <0x02>;
\t\t\t\t\tbias-disable;
\t\t\t\t};
\t\t\t};
"""

CAMSS_PORT2_OLD = """\t\t\t\tport@2 {
\t\t\t\t\treg = <0x02>;
\t\t\t\t};"""

CAMSS_PORT2_NEW = """\t\t\t\tport@2 {
\t\t\t\t\treg = <0x02>;

\t\t\t\t\tendpoint {
\t\t\t\t\t\tclock-lanes = <0x07>;
\t\t\t\t\t\tdata-lanes = <0x00 0x01 0x02 0x03>;
\t\t\t\t\t\tremote-endpoint = <0x123>;
\t\t\t\t\t\tphandle = <0x124>;
\t\t\t\t\t};
\t\t\t\t};"""

CAMERA_2D_NODE = """
\t\t\t\tcamera@2d {
\t\t\t\t\tcompatible = "samsung,s5k3t1";
\t\t\t\t\treg = <0x2d>;
\t\t\t\t\treset-gpios = <0x4e 0x68 0x01>;
\t\t\t\t\tpinctrl-names = "default";
\t\t\t\t\tpinctrl-0 = <0x120>;
\t\t\t\t\tclocks = <0xd1 0x46>;
\t\t\t\t\tclock-names = "xvclk";
\t\t\t\t\tclock-frequency = <0x16e3600>;
\t\t\t\t\tvddio-supply = <0xd8>;
\t\t\t\t\tvana-supply = <0x121>;
\t\t\t\t\tvdig-supply = <0x122>;
\t\t\t\t\torientation = <0x00>;
\t\t\t\t\trotation = <0x10e>;
\t\t\t\t\tstatus = "okay";

\t\t\t\t\tport {

\t\t\t\t\t\tendpoint {
\t\t\t\t\t\t\tclock-lanes = <0x01>;
\t\t\t\t\t\t\tdata-lanes = <0x01 0x02 0x03 0x04>;
\t\t\t\t\t\t\tlink-frequencies = <0x00 0x11e1a300>;
\t\t\t\t\t\t\tremote-endpoint = <0x124>;
\t\t\t\t\t\t\tphandle = <0x123>;
\t\t\t\t\t\t};
\t\t\t\t\t};
\t\t\t\t};"""

CAM2_REGULATORS = """
\treg_cam2_avdd {
\t\tcompatible = "regulator-fixed";
\t\tregulator-name = "cam2_avdd";
\t\tenable-active-high;
\t\tgpio = <0x4e 0x1d 0x00>;
\t\tphandle = <0x121>;
\t};

\treg_cam2_dvdd {
\t\tcompatible = "regulator-fixed";
\t\tregulator-name = "cam2_dvdd";
\t\tregulator-min-microvolt = <0x149970>;
\t\tregulator-max-microvolt = <0x149970>;
\t\tregulator-enable-ramp-delay = <0x87>;
\t\tenable-active-high;
\t\tgpio = <0xf7 0x09 0x00>;
\t\tphandle = <0x122>;
\t};
"""


def replace_once(text: str, old: str, new: str, label: str) -> str:
    cnt = text.count(old)
    if cnt != 1:
        raise RuntimeError(f"{label}: expected 1 match, got {cnt}")
    return text.replace(old, new, 1)


def apply_bu64748(dts: str) -> str:
    pattern = re.compile(
        r"(\t+actuator@)c(\s*\{\s*\n\t+compatible = \"rohm,bu64748\";\s*\n\t+reg = <)0x0?c(>;"
        r")",
    )
    new_dts, count = pattern.subn(r"\g<1>76\g<2>0x76\g<3>", dts)
    if count == 0:
        if 'actuator@76' in dts and 'compatible = "rohm,bu64748"' in dts:
            print("[bu64748] already patched to 0x76, skipping")
            return dts
        raise RuntimeError("bu64748: actuator@c node not found")
    print(f"[bu64748] patched actuator address 0x0c -> 0x76 ({count} match)")
    return new_dts


def apply_frontcam(dts: str) -> str:
    if 'compatible = "samsung,s5k3t1"' in dts:
        print("[frontcam] samsung,s5k3t1 already present, skipping")
        return dts

    # Note: phandles 0x4e (tlmm), 0xd1 (camcc), 0xd8 (vddio), 0xf7 (pmi8998_gpios)
    # match Mobian 13 6.18-sdm845 decompiled DTB. If your kernel uses different
    # phandles, verify them against camera@10 and reg_cam0_dvdd before compiling!
    anchor_pinctrl = (
        '\t\t\t\tmclk0 {\n'
        '\t\t\t\t\tpins = "gpio13";\n'
        '\t\t\t\t\tfunction = "cam_mclk";\n'
        '\t\t\t\t\tdrive-strength = <0x02>;\n'
        '\t\t\t\t\tbias-disable;\n'
        '\t\t\t\t};\n'
        '\t\t\t};'
    )
    dts = replace_once(dts, anchor_pinctrl, anchor_pinctrl + "\n" + CAM2_PINCTRL.lstrip("\n"), "cam2_default")
    dts = replace_once(dts, CAMSS_PORT2_OLD, CAMSS_PORT2_NEW, "camss port@2")

    anchor_cci = (
        "\t\t\t\t\t\t\tremote-endpoint = <0xdd>;\n"
        "\t\t\t\t\t\t\tphandle = <0xd2>;\n"
        "\t\t\t\t\t\t};\n"
        "\t\t\t\t\t};\n"
        "\t\t\t\t};"
    )
    dts = replace_once(dts, anchor_cci, anchor_cci + "\n" + CAMERA_2D_NODE, "camera@2d")

    anchor_reg = (
        '\treg_cam0_dvdd {\n'
        '\t\tcompatible = "regulator-fixed";\n'
        '\t\tregulator-name = "cam0_dvdd";\n'
        '\t\tregulator-min-microvolt = <0x149970>;\n'
        '\t\tregulator-max-microvolt = <0x149970>;\n'
        '\t\tregulator-enable-ramp-delay = <0x87>;\n'
        '\t\tenable-active-high;\n'
        '\t\tgpio = <0xf7 0x0b 0x00>;\n'
        '\t\tphandle = <0xdb>;\n'
        '\t};'
    )
    dts = replace_once(dts, anchor_reg, anchor_reg + "\n" + CAM2_REGULATORS.lstrip("\n"), "cam2 regulators")
    print("[frontcam] added S5K3T1 front camera nodes")
    return dts


def apply_labfix(dts: str) -> str:
    old = (
        '\t\t\t\t\tlab {\n'
        '\t\t\t\t\t\tinterrupts = <0x03 0xde 0x01 0x01 0x03 0xde 0x00 0x08>;\n'
        '\t\t\t\t\t\tinterrupt-names = "sc-err", "ocp";\n'
        '\t\t\t\t\t\tregulator-min-microvolt = <0x4630c0>;\n'
        '\t\t\t\t\t\tregulator-max-microvolt = <0x5b8d80>;\n'
        '\t\t\t\t\t\tregulator-over-current-protection;\n'
    )
    new = (
        '\t\t\t\t\tlab {\n'
        '\t\t\t\t\t\tinterrupts = <0x03 0xde 0x01 0x01>;\n'
        '\t\t\t\t\t\tinterrupt-names = "sc-err";\n'
        '\t\t\t\t\t\tregulator-min-microvolt = <0x4630c0>;\n'
        '\t\t\t\t\t\tregulator-max-microvolt = <0x5b8d80>;\n'
    )
    if old not in dts:
        if new in dts:
            print("[labfix] already applied, skipping")
            return dts
        raise RuntimeError("labfix: expected lab node with ocp interrupt not found")
    dts = replace_once(dts, old, new, "labfix")
    print("[labfix] removed spurious ocp IRQ (kept sc-err short-circuit protection)")
    return dts


def main() -> None:
    parser = argparse.ArgumentParser(description="Patch decompiled POCO F1 DTS")
    parser.add_argument("input_dts", type=Path, help="Input decompiled .dts file")
    parser.add_argument("output_dts", type=Path, help="Output patched .dts file")
    parser.add_argument("--bu64748", action="store_true", help="Fix BU64748 AF address (0x0c -> 0x76)")
    parser.add_argument("--frontcam", action="store_true", help="Add Samsung S5K3T1 front camera")
    parser.add_argument("--labfix", action="store_true", help="Remove spurious lab-over-current IRQ")
    parser.add_argument("--all", action="store_true", help="Apply all patches")
    args = parser.parse_args()

    do_all = args.all or not (args.bu64748 or args.frontcam or args.labfix)
    dts = args.input_dts.read_text(encoding="utf-8")

    if do_all or args.bu64748:
        dts = apply_bu64748(dts)
    if do_all or args.frontcam:
        dts = apply_frontcam(dts)
    if do_all or args.labfix:
        dts = apply_labfix(dts)

    args.output_dts.write_text(dts, encoding="utf-8", newline="\n")
    print(f"Wrote {args.output_dts} ({len(dts)} bytes)")


if __name__ == "__main__":
    main()
