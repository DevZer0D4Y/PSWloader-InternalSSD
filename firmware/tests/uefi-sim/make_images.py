#!/usr/bin/env python3
# SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
"""Synthetic disk images for the M2 overlay UEFI simulation (firmware/tests/uefi-sim).

These are NOT PS5 images. The nested layout follows the structures validated by firmware/ps5-m2-overlay.h and the
synthetic model in firmware/test_ps5_m2_overlay.c; the sizes match the SIM_* constants in
PS5SimPkg/M2OverlayTest/M2OverlayTest.c.

Variants of the internal disk (the disk the test probes):
  good     valid nested GPT at LBA 65536; GameOS head filled with 0x5C junk, GameOS tail with 0x3E
  corrupt  as good, but the nested primary header CRC is damaged (PMBR and "EFI PART" still present)
  junk0    no nested GPT; LBA 0 holds GameOS-looking junk without an MBR signature
  blank    all zero: no GameOS evidence at all
  mbr      ordinary MBR disk: LBA 0 holds an MBR with one partition, nothing else

Also written: esp.img (FAT16 superfloppy with \\EFI\\BOOT\\BOOTX64.EFI, the test app) and, per variant,
usb-<variant>.img (FAT16, the log target; the app creates \\PSWloader\\logs itself).

Usage: make_images.py OUTDIR --efi PATH_TO_M2OverlayTest.efi [--variants good,corrupt,...]
"""
import argparse
import struct
import subprocess
import zlib
from pathlib import Path

SECTOR = 512
N = 112049           # SIM_INTERNAL_SECTORS: 65536 head + 12289 nested + 34224 tail
HEAD = 65536         # PS5_M2_SONY_HEAD
TAIL = 34224         # PS5_M2_SONY_TAIL
LAST = N - 1 - TAIL  # 77824: nested backup header (PS5_M2 nested last LBA)
FU = 65600           # nested FirstUsableLBA
LU = LAST - 33       # 77791: nested LastUsableLBA
GUID_ESP = bytes([0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11, 0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B])
GUID_DATA = bytes([0xA2, 0xA0, 0xD0, 0xEB, 0xE5, 0xB9, 0x33, 0x44, 0x87, 0xC0, 0x68, 0xB6, 0xB7, 0x26, 0x99, 0xC7])
GUID_DISK = bytes([0x5E, 0x1A, 0x2B, 0x3C, 0x4D, 0x5E, 0x6F, 0x70, 0x81, 0x92, 0xA3, 0xB4, 0xC5, 0xD6, 0xE7, 0xF8])
PARTS = [(GUID_ESP, 0x10, 65600, 66623), (GUID_DATA, 0x11, 66624, 68671), (GUID_DATA, 0x12, 68672, 68999)]
VARIANTS = ("good", "corrupt", "junk0", "blank", "mbr")


def gpt_header(my, alt, entries_lba, entries_crc):
    h = bytearray(SECTOR)
    h[0:8] = b"EFI PART"
    struct.pack_into("<IIII", h, 8, 0x00010000, 92, 0, 0)     # revision, header size, CRC (set below), reserved
    struct.pack_into("<QQQQ", h, 24, my, alt, FU, LU)
    h[56:72] = GUID_DISK
    struct.pack_into("<QIII", h, 72, entries_lba, 128, 128, entries_crc)
    struct.pack_into("<I", h, 16, zlib.crc32(bytes(h[:92])) & 0xFFFFFFFF)
    return bytes(h)


def entries_array():
    e = bytearray(128 * 128)
    for i, (typ, uniq, first, last) in enumerate(PARTS):
        o = i * 128
        e[o:o + 16] = typ
        e[o + 16:o + 32] = bytes([uniq]) * 16
        struct.pack_into("<QQ", e, o + 32, first, last)
    return bytes(e)


def pmbr(start, size):
    s = bytearray(SECTOR)
    s[446:462] = bytes([0x00, 0x00, 0x02, 0x00, 0xEE, 0xFF, 0xFF, 0xFF]) + struct.pack("<II", start, min(size, 0xFFFFFFFF))
    s[510:512] = b"\x55\xAA"
    return bytes(s)


def internal_image(variant):
    if variant not in VARIANTS:
        raise ValueError("unknown variant: %s" % variant)
    img = bytearray(N * SECTOR)
    if variant == "blank":
        return bytes(img)
    if variant == "mbr":
        mbr = bytearray(SECTOR)
        mbr[446:462] = bytes([0x00, 0x00, 0x21, 0x00, 0x07, 0xFE, 0xFF, 0xFF]) + struct.pack("<II", 2048, 100000)
        mbr[510:512] = b"\x55\xAA"
        img[0:SECTOR] = mbr
        return bytes(img)
    img[0:HEAD * SECTOR] = b"\x5C" * (HEAD * SECTOR)                               # GameOS head
    img[HEAD * SECTOR:(LU + 1) * SECTOR] = b"\x77" * ((LU + 1 - HEAD) * SECTOR)     # nested data area
    img[(LU + 1) * SECTOR:(LAST + 1) * SECTOR] = bytes((LAST + 1 - (LU + 1)) * SECTOR)  # nested backup table area
    img[(LAST + 1) * SECTOR:N * SECTOR] = b"\x3E" * ((N - LAST - 1) * SECTOR)      # GameOS tail
    if variant == "junk0":
        img[HEAD * SECTOR:(HEAD + 34) * SECTOR] = bytes(34 * SECTOR)               # no nested table at all
    if variant in ("good", "corrupt"):
        ent = entries_array()
        ecrc = zlib.crc32(ent) & 0xFFFFFFFF
        img[HEAD * SECTOR:(HEAD + 1) * SECTOR] = pmbr(65537, LAST - HEAD)
        img[(HEAD + 1) * SECTOR:(HEAD + 2) * SECTOR] = gpt_header(65537, LAST, 65538, ecrc)
        img[(HEAD + 2) * SECTOR:(HEAD + 34) * SECTOR] = ent
        img[(LAST - 32) * SECTOR:LAST * SECTOR] = ent
        img[LAST * SECTOR:(LAST + 1) * SECTOR] = gpt_header(LAST, 65537, LAST - 32, ecrc)
        if variant == "corrupt":
            img[(HEAD + 1) * SECTOR + 16] ^= 0x01                                   # primary header CRC field
    return bytes(img)


def make_fat16(path, size_kib, label, files=()):
    path = Path(path)
    path.unlink(missing_ok=True)
    subprocess.run(["mkfs.fat", "-C", "-F", "16", "-n", label, str(path), str(size_kib)],
                   check=True, capture_output=True)
    for d in files:
        subprocess.run(["mmd", "-i", str(path), d], check=True)
    return path


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("outdir")
    ap.add_argument("--efi", required=True, help="M2OverlayTest.efi built by EDK2")
    ap.add_argument("--variants", default=",".join(VARIANTS))
    ap.add_argument("--marker", action="store_true",
                    help="put \\PSW\\pswloader-upl.bin on the USB stick (the log target of the read-only build)")
    ap.add_argument("--usb2", action="store_true",
                    help="also make usb2-<variant>.img, a second USB disk without the marker")
    args = ap.parse_args()
    out = Path(args.outdir)
    out.mkdir(parents=True, exist_ok=True)
    variants = [v for v in args.variants.split(",") if v]
    esp = make_fat16(out / "esp.img", 32768, "PSWESP", ["::/EFI", "::/EFI/BOOT"])
    subprocess.run(["mcopy", "-i", str(esp), args.efi, "::/EFI/BOOT/BOOTX64.EFI"], check=True)
    marker = out / "marker.bin"
    if args.marker:
        marker.write_bytes(b"PSW-SIM-MARKER\n" * 256)
    for v in variants:
        # "nomarker": the good internal disk with a stick that does not carry the marker, and no second USB disk
        (out / ("internal-%s.img" % v)).write_bytes(internal_image("good" if v == "nomarker" else v))
        usb = make_fat16(out / ("usb-%s.img" % v), 65536, "PSWUSB")
        if args.marker and v != "nomarker":
            subprocess.run(["mmd", "-i", str(usb), "::/PSW"], check=True)
            subprocess.run(["mcopy", "-i", str(usb), str(marker), "::/PSW/pswloader-upl.bin"], check=True)
        if args.usb2 and v != "nomarker":
            make_fat16(out / ("usb2-%s.img" % v), 49152, "PSWOTHER")
    print("images in %s: esp.img, %s" % (out, ", ".join("internal-%s.img, usb-%s.img" % (v, v) for v in variants)))


if __name__ == "__main__":
    main()
