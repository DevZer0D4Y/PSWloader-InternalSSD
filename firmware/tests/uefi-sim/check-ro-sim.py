#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Checks the read-only simulation (run-ro-sim.sh). SIMULATED: OVMF and QEMU, not a PS5.

--mode glue: RoTest.efi probed the glue (firmware/ps5-readonly-diag.h). Every key of its report must match, every NVMe
             command that passed the filter must be a read, and only the marked stick may have changed.
--mode run:  RoRunTest.efi ran the whole diagnostic (Ps5RoRun). The log must hold the expected sections and the
             classification of the internal disk; the "nomarker" variant must write nothing anywhere and still power off.
In both modes QEMU must have exited by itself (the power-off at the end), and the ESP, the internal disk and the second USB
disk must be byte-for-byte the images make_images.py wrote.

Usage: check-ro-sim.py DIR --mode glue|run [--variants good,corrupt,...]
Exit status 1 when any variant does not match.
"""
import argparse
import re
import subprocess
import sys
from pathlib import Path

SECTOR = 512
READ_OPCODES = {("02", "0"), ("06", "0"), ("0a", "0"), ("02", "1"), ("05", "1")}   # (opcode, queue): admin, I/O
PLANS = {"good": "overlay", "corrupt": "write-deny", "junk0": "write-deny", "blank": "passthrough", "mbr": "passthrough"}

GLUE_EXPECT = {
    "guard": "installed", "deny_no_slot": "0",
    "internal_disk": "found", "internal_deny": "1",
    "read_lba0": "success", "read_head1000": "success", "read_tail110000": "success",
    "write_head1000": "write_protected", "write_tail110000": "write_protected",
    "write_nested65600": "write_protected", "write_head1000_ex": "write_protected",
    "stick_found": "found", "stick_deny": "1", "stick_write": "write_protected",
    "usb2_found": "found", "usb2_write": "write_protected",
    "pt_identify": "success", "pt_write": "access_denied",
    "var_nv_set": "success", "var_nv_get": "not_found", "var_ram_set": "success", "var_ram_get": "success",
    "var_ram_len": "4", "var_del_set": "success", "var_del_get": "success", "var_del_len": "4",
    "var_refused": "2", "pt_refused": "1", "end": "done", "stick_write_after": "write_protected", "end2": "done",
}
# Counts that depend on the simulated machine: the minimum
GLUE_AT_LEAST = {"deny_whole_disks": 4, "nvme_filtered": 1, "pt_allowed": 1, "writes_refused": 6}


def log_text(usb):
    p = subprocess.run(["mtype", "-i", str(usb), "::/PSWloader/logs/PS5RODIAG.LOG"], capture_output=True)
    return p.stdout.decode("ascii", "replace").replace("\r", "") if p.returncode == 0 else None


def key_values(text):
    kv = {}
    for line in text.splitlines():
        if "=" in line and ":" not in line.split("=", 1)[0]:
            k, v = line.split("=", 1)
            kv[k.strip()] = v.strip()
    return kv


def passed_commands(text):
    return [(m.group(1).lower(), m.group(2)) for m in
            re.finditer(r"nvme command passed: opcode ([0-9a-fA-F]{2}) queue (\d+)", text)]


def changed(original, copy):
    a, b = Path(original).read_bytes(), Path(copy).read_bytes()
    if len(a) != len(b):
        return None
    return [i for i in range(len(a) // SECTOR) if a[i * SECTOR:(i + 1) * SECTOR] != b[i * SECTOR:(i + 1) * SECTOR]]


def common(d, v, keep_stick):
    """QEMU powered off by itself; the ESP, the internal disk and the second USB disk are unchanged (and the stick, too,
    when nothing may be written to it)."""
    problems = []
    status = (d / ("qemu-exit-%s.txt" % v)).read_text().strip() if (d / ("qemu-exit-%s.txt" % v)).exists() else "?"
    if status != "0":
        problems.append("QEMU exit status %s (0 = powered off by the app, 124 = killed by the timeout)" % status)
    pairs = [("esp.img", "run-esp-%s.img" % v), ("internal-%s.img" % v, "run-internal-%s.img" % v),
             ("usb2-%s.img" % v, "run-usb2-%s.img" % v)]
    if keep_stick:
        pairs.append(("usb-%s.img" % v, "run-usb-%s.img" % v))
    for orig, copy in pairs:
        if not (d / orig).exists():
            continue
        c = changed(d / orig, d / copy)
        if c is None:
            problems.append("%s: size changed" % copy)
        elif c:
            problems.append("%s: %d sector(s) changed, first %s" % (copy, len(c), c[:8]))
    return problems


def check_passed(text):
    problems = []
    passed = passed_commands(text)
    if not passed:
        problems.append("no passed NVMe command logged (Identify and the reads should pass)")
    for opcode, queue in passed:
        if (opcode, queue) not in READ_OPCODES:
            problems.append("NVMe command %s on queue %s passed the filter (not a read)" % (opcode, queue))
    return problems


def check_glue(d, v):
    problems = common(d, v, keep_stick=False)
    text = log_text(d / ("run-usb-%s.img" % v))
    if text is None:
        return problems + ["no PS5RODIAG.LOG on the marked stick"]
    kv = key_values(text)
    for key, want in GLUE_EXPECT.items():
        got = kv.get(key)
        if got is None:
            problems.append("%s: missing" % key)
        elif got.split("(", 1)[0].lower() != want:
            problems.append("%s: got %s, want %s" % (key, got, want))
    for key, least in GLUE_AT_LEAST.items():
        got = kv.get(key, "")
        if not got.isdigit() or int(got) < least:
            problems.append("%s: got %s, want at least %d" % (key, got or "nothing", least))
    return problems + check_passed(text)


def check_run(d, v):
    if v == "nomarker":
        problems = common(d, v, keep_stick=True)
        if log_text(d / ("run-usb-%s.img" % v)) is not None:
            problems.append("a log was written to a stick without the marker")
        return problems
    problems = common(d, v, keep_stick=False)
    text = log_text(d / ("run-usb-%s.img" % v))
    if text is None:
        return problems + ["no PS5RODIAG.LOG on the marked stick"]
    for line in ("PSW read-only diagnostic (Stage 1), build r6.2.4-sim", "firmware marker PSWFWREV:r6.2.4-sim",
                 "variable guard: installed before the boot manager", "[PCI inventory]", "[Storage]",
                 "storage summary: pci mass-storage functions=", "log target: volume", "usb log: attempt 1,",
                 "[Partitions on disks not behind USB]", "[Volumes]"):
        if line not in text:
            problems.append("missing line: %s" % line)
    if not re.search(r'cls=01/08/02 driver="[^"]+"', text):
        problems.append("no NVMe controller (class 01/08/02) with a driver name in the PCI inventory")
    if text.count("write-deny: whole disk") < 4:
        problems.append("fewer than 4 write-deny lines (ESP, internal disk, stick, second USB disk)")
    if "nvme filter: controller" not in text:
        problems.append("no nvme filter line")
    # Volumes: the marked stick once, the second USB disk without the marker, the ESP not on USB
    if len(re.findall(r"^volume \d+: usb=1 marker=1 ", text, re.M)) != 1:
        problems.append("want exactly one volume line 'usb=1 marker=1' (the marked stick)")
    if not re.search(r"^volume \d+: usb=1 marker=0 ", text, re.M):
        problems.append("no volume line for the second USB disk (usb=1 marker=0)")
    if not re.search(r"^volume \d+: usb=0 marker=0 ", text, re.M):
        problems.append("no volume line for the ESP (usb=0 marker=0)")
    # Partitions on disks not behind USB: the MBR disk has one; the raw GameOS-style disks have none
    mbr_parts = re.findall(r"^partition \d+: .* scheme=mbr type=", text, re.M)
    if v == "mbr" and not mbr_parts:
        problems.append("mbr: no partition line with scheme=mbr")
    m = re.search(r"^disk (\d+): usb=0 .*blocks=112049 ", text, re.M)
    if not m:
        return problems + ["no line for the internal disk (usb=0, 112049 blocks)"] + check_passed(text)
    n = m.group(1)
    if not re.search(r"^disk %s: lba0 nonzero=\d+ distinct=\d+ first8=" % n, text, re.M):
        problems.append("no fingerprint line for the internal disk")
    plan = re.search(r"^disk %s: m2-layout .* plan=(\S+)" % n, text, re.M)
    if not plan or plan.group(1) != PLANS[v]:
        problems.append("m2-layout plan %s, want %s" % (plan.group(1) if plan else "missing", PLANS[v]))
    if v == "good":
        if "disk %s: m2-layout valid, 3 partition(s)" % n not in text:
            problems.append("good: no 'm2-layout valid, 3 partition(s)' line")
        if text.count("disk %s: m2-layout entry" % n) != 3:
            problems.append("good: %d m2-layout entries, want 3" % text.count("disk %s: m2-layout entry" % n))
    return problems + check_passed(text)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dir")
    ap.add_argument("--mode", choices=("glue", "run"), required=True)
    ap.add_argument("--variants", default=",".join(PLANS))
    args = ap.parse_args()
    d = Path(args.dir)
    failed = 0
    for v in [x for x in args.variants.split(",") if x]:
        problems = (check_glue if args.mode == "glue" else check_run)(d, v)
        failed += bool(problems)
        print("%-5s %-9s %s" % (args.mode, v, "PASS" if not problems else "FAIL"))
        for p in problems:
            print("          - " + p)
    print("simulated read-only %s: %d variant(s) failed" % (args.mode, failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
