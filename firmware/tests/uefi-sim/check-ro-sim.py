#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Checks the read-only glue simulation (firmware/tests/uefi-sim, run-ro-sim.sh). SIMULATED: OVMF and QEMU, not a PS5.

For each variant it reads \\PSWloader\\logs\\PS5RODIAG.LOG from the USB image (written by RoTest.efi through
Ps5RoTryUsbLog) and compares every key with the expectation below. With the read-only build no sector of the internal disk
may change: every write probe is refused, and the NVMe write goes through the pass-through filter, so the disk image must
match the one make_images.py generates, sector for sector.

Usage: check-ro-sim.py OUTDIR [--variants good,corrupt,...]
Exit status 1 when any variant does not match.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_images as mi  # noqa: E402

SECTOR = 512
STATUS_KEYS = {"read_lba0", "read_head1000", "read_tail110000", "write_head1000", "write_tail110000",
               "write_nested65600", "write_head1000_ex", "pt_identify", "pt_write", "var_nv_set", "var_nv_get",
               "var_ram_set", "var_ram_get", "var_del_set", "var_del_get", "usb_log"}

# The same expectation for every variant: the internal disk is the same kind of device in all of them
EXPECT = {
    "guard": "installed",
    "deny_failed": "0",
    "internal_disk": "found",
    "internal_deny": "1",
    "read_lba0": "success",
    "read_head1000": "success",
    "read_tail110000": "success",
    "write_head1000": "write_protected",
    "write_tail110000": "write_protected",
    "write_nested65600": "write_protected",
    "write_head1000_ex": "write_protected",
    "pt_identify": "success",
    "pt_write": "access_denied",
    "var_nv_set": "success",
    "var_nv_get": "not_found",
    "var_ram_set": "success",
    "var_ram_get": "success",
    "var_ram_len": "4",
    "var_del_set": "success",
    "var_del_get": "success",
    "var_del_len": "4",
    "var_refused": "2",
    "pt_refused": "1",
    "end": "done",
}
# Counts that depend on the simulated bus: at least one
AT_LEAST_ONE = ("deny_whole_disks", "nvme_filtered")
VARIANTS = ("good", "corrupt", "junk0", "blank", "mbr")


READ_OPCODES = {("02", "0"), ("06", "0"), ("0a", "0"), ("02", "1"), ("05", "1")}   # (opcode, queue): admin, I/O


def passed_commands(usb):
    p = subprocess.run(["mtype", "-i", str(usb), "::/PSWloader/logs/PS5RODIAG.LOG"], capture_output=True)
    found = []
    for line in p.stdout.decode("ascii", "replace").splitlines():
        m = re.match(r"nvme command passed: opcode ([0-9a-fA-F]{2}) queue (\d+)", line.strip())
        if m:
            found.append((m.group(1).lower(), m.group(2)))
    return found


def read_report(usb):
    p = subprocess.run(["mtype", "-i", str(usb), "::/PSWloader/logs/PS5RODIAG.LOG"], capture_output=True)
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


def compare(report, passed):
    problems = []
    if not passed:
        problems.append("no passed NVMe command logged (Identify should pass)")
    for opcode, queue in passed:
        if (opcode, queue) not in READ_OPCODES:
            problems.append("NVMe command %s on queue %s passed the filter (not a read)" % (opcode, queue))
    pa = report.get("pt_allowed", "")
    if not pa.isdigit() or int(pa) < 1:
        problems.append("pt_allowed: got %s, want at least 1" % pa)
    elif len(passed) != min(int(pa), 16):   # the filter logs the first 16 passes
        problems.append("passed commands logged: %d, want %d" % (len(passed), min(int(pa), 16)))
    for key, want in EXPECT.items():
        got = report.get(key)
        if got is None:
            problems.append("%s: missing" % key)
            continue
        have = (got.split("(", 1)[0] if key in STATUS_KEYS else got).lower()
        if have != want.lower():
            problems.append("%s: got %s, want %s" % (key, got, want))
    for key in AT_LEAST_ONE:
        got = report.get(key)
        if got is None or not got.isdigit() or int(got) < 1:
            problems.append("%s: got %s, want at least 1" % (key, got))
    return problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("outdir")
    ap.add_argument("--variants", default=",".join(VARIANTS))
    args = ap.parse_args()
    out = Path(args.outdir)
    failed = 0
    for v in [x for x in args.variants.split(",") if x]:
        problems = []
        report = read_report(out / ("usb-%s.img" % v))
        if report is None:
            problems.append("no PS5RODIAG.LOG on the USB image (the app did not finish or could not write)")
        else:
            problems += compare(report, passed_commands(out / ("usb-%s.img" % v)))
        changed = changed_sectors(v, out / ("internal-%s.img" % v))
        if changed is None:
            problems.append("internal image size changed")
        elif changed:
            problems.append("internal disk changed: sectors %s" % sorted(changed)[:10])
        status = "PASS" if not problems else "FAIL"
        failed += bool(problems)
        print("%-8s %s" % (v, status))
        for p in problems:
            print("         - " + p)
    print("simulated read-only run: %d variant(s) failed" % failed)
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
