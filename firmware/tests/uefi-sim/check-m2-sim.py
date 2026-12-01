#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Checks the M2 overlay UEFI simulation (firmware/tests/uefi-sim). SIMULATED: OVMF and QEMU, not a PS5.

For each variant it reads \\PSWloader\\logs\\M2SIM.LOG from the USB image (written by M2OverlayTest.efi) and compares
every key with the expectation below. It also regenerates the original internal image with make-images.py and checks
which sectors the run changed: only the probes may write, so only the listed LBAs may differ.

Usage: check-m2-sim.py OUTDIR [--variants good,corrupt,...]
Exit status 1 when any variant does not match.
"""
import argparse
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_images as mi  # noqa: E402

SECTOR = 512
STATUS_KEYS = {"install", "read_lba0", "read_head1000", "read_tail110000",
               "write_head1000", "write_tail110000", "write_nested65600", "write_head1000_ex"}

COMMON_NOT_FOUND = {"install": "not_found", "deny_hooks": "0", "hook_write": "none", "overlay_valid": "0",
                    "overlay_partitions": "0", "logical_partitions": "0", "internal_disk": "found"}
DENY = {"install": "write_protected", "deny_hooks": "1", "hook_write": "deny", "overlay_valid": "0",
        "overlay_partitions": "0", "logical_partitions": "0", "internal_disk": "found",
        "read_lba0": "success", "read_head1000": "success", "read_tail110000": "success",
        "write_head1000": "write_protected", "write_tail110000": "write_protected",
        "write_nested65600": "write_protected", "write_head1000_ex": "write_protected",
        "deny_hook_refusals": "4", "first_denied_lba": "1000"}
ALL_WRITES_OK = {"write_head1000": "success", "write_tail110000": "success",
                 "write_nested65600": "success", "write_head1000_ex": "success",
                 "deny_hook_refusals": "0", "first_denied_lba": "0",
                 "read_lba0": "success", "read_head1000": "success", "read_tail110000": "success",
                 "internal_disk": "found"}

EXPECT = {
    "good": {"install": "success", "deny_hooks": "0", "hook_write": "overlay", "overlay_valid": "1",
             "overlay_partitions": "3", "logical_partitions": "3", "internal_disk": "found",
             "read_lba0": "success", "lba0_sig": "55aa", "read_head1000": "success", "head1000_nonzero": "0",
             "read_tail110000": "success", "tail110000_nonzero": "0",
             "write_head1000": "write_protected", "write_tail110000": "write_protected",
             "write_nested65600": "success", "write_head1000_ex": "write_protected",
             "deny_hook_refusals": "0", "first_denied_lba": "0"},
    "corrupt": dict(DENY, lba0_sig="5c5c", head1000_nonzero="512", tail110000_nonzero="512"),
    "junk0": dict(DENY, lba0_sig="5c5c", head1000_nonzero="512", tail110000_nonzero="512"),
    "blank": dict(COMMON_NOT_FOUND, **dict(ALL_WRITES_OK, lba0_sig="0000", head1000_nonzero="0",
                                           tail110000_nonzero="0")),
    "mbr": dict(COMMON_NOT_FOUND, **dict(ALL_WRITES_OK, lba0_sig="55aa", head1000_nonzero="0",
                                         tail110000_nonzero="0", logical_partitions="1")),
}
# Sectors the run may change: the probe writes that the variant's guard allows (see the README)
CHANGED = {"good": {65600}, "corrupt": set(), "junk0": set(), "blank": {1000, 110000, 65600},
           "mbr": {1000, 110000, 65600}}


def read_report(usb):
    p = subprocess.run(["mtype", "-i", str(usb), "::/PSWloader/logs/M2SIM.LOG"], capture_output=True)
    if p.returncode != 0:
        return None
    kv = {}
    for line in p.stdout.decode("ascii", "replace").splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            kv[k.strip()] = v.strip()
    return kv


def changed_sectors(variant, modified):
    orig = mi.internal_image(variant)
    mod = Path(modified).read_bytes()
    if len(mod) != len(orig):
        return None
    return {i for i in range(len(orig) // SECTOR)
            if orig[i * SECTOR:(i + 1) * SECTOR] != mod[i * SECTOR:(i + 1) * SECTOR]}


def compare(variant, report):
    problems = []
    for key, want in EXPECT[variant].items():
        got = report.get(key)
        if got is None:
            problems.append("%s: missing" % key)
            continue
        # EDK2's %x prints upper-case hex, so values are compared case-insensitively
        have = (got.split("(", 1)[0] if key in STATUS_KEYS else got).lower()
        if have != want.lower():
            problems.append("%s: got %s, want %s" % (key, got, want))
    return problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("outdir")
    ap.add_argument("--variants", default="good,corrupt,junk0,blank,mbr")
    args = ap.parse_args()
    out = Path(args.outdir)
    failed = 0
    for v in [x for x in args.variants.split(",") if x]:
        problems = []
        report = read_report(out / ("usb-%s.img" % v))
        if report is None:
            problems.append("no M2SIM.LOG on the USB image (the app did not finish or could not write)")
        else:
            problems += compare(v, report)
        changed = changed_sectors(v, out / ("internal-%s.img" % v))
        if changed is None:
            problems.append("internal image size changed")
        elif changed != CHANGED[v]:
            problems.append("changed sectors %s, want %s" % (sorted(changed)[:10], sorted(CHANGED[v])))
        status = "PASS" if not problems else "FAIL"
        failed += bool(problems)
        print("%-8s %s" % (v, status))
        for p in problems:
            print("         - " + p)
    print("simulated run: %d variant(s) failed" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
