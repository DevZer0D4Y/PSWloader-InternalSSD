# UEFI simulation of the M2 overlay (firmware/tests/uefi-sim)

**Simulated.** OVMF and QEMU on synthetic disks. Not a PS5, not the PS5 firmware, and not the pinned EDK2 revision
(`ec82c96`, see `firmware/build-vN.sh`). What it tests is the header the firmware includes,
`firmware/ps5-m2-overlay.h`, through its UEFI binding (`PS5_M2_UEFI_BINDING`): the install path, the overlay hooks and
the write-deny hooks run as code, on a generic UEFI stack.

## Run

    EDK2=/path/to/edk2 firmware/tests/uefi-sim/run-m2-sim.sh [OUTDIR]

Needs an EDK2 tree with BaseTools. The result here came from EDK2 edk2-stable202402 (Ubuntu noble package `edk2`,
2024.02, source tarball sha256 `3986e42620845cf799ed2cc863fe97603a433e64842e335fe8f4746d9b3b5b21`). Also needed:
`qemu-system-x86_64`, OVMF (`/usr/share/OVMF/OVMF_CODE_4M.fd` and `OVMF_VARS_4M.fd`), mtools, dosfstools, python3, make
and gcc. The script builds the BaseTools C tools it needs. The 2024.02 tarball cannot build `BrotliCompress` (its
submodule is not in the tarball); that tool is not needed and its failure is ignored.

Output goes to `build/uefi-sim/` (git-ignored): the images, one serial log per variant, `build.log`, and the checker
result. The script exits 1 when a variant fails.

## What is probed

`PS5SimPkg/M2OverlayTest/M2OverlayTest.efi` calls `Ps5InstallM2BlockIoOverlay()` as the boot path does, then looks at the
internal disk (exact size 112049 sectors, not removable, not behind USB) through the BlockIo it has afterwards:

- reads at LBA 0 (signature), 1000 (GameOS head) and 110000 (GameOS tail);
- writes of one sector at 1000 (GameOS head), 110000 (GameOS tail) and 65600 (nested partition area);
- the head write again through BlockIo2, when the device has it.

The report (`key=value` lines) goes to `\PSWloader\logs\M2SIM.LOG` on the USB image and to the serial console.

## Variants

| Variant | Internal disk | Install result | Head/tail writes | Nested write | Sectors changed |
|---|---|---|---|---|---|
| good | valid nested GPT, 3 partitions | success (overlay) | refused | allowed | 65600 |
| corrupt | nested primary header CRC damaged | write_protected (deny) | refused | refused | none |
| junk0 | LBA 0 junk without MBR, no nested GPT | write_protected (deny) | refused | refused | none |
| blank | all zero | not_found (pass-through) | allowed | allowed | 1000, 110000, 65600 |
| mbr | ordinary MBR disk | not_found (pass-through) | allowed | allowed | 1000, 110000, 65600 |

`check-m2-sim.py` compares every key of the report with this table and the changed sectors of each disk image with the
last column. It regenerates the original images with `make_images.py`, so the comparison needs no stored copies.

## Negative checks (run once, on scratch copies)

- One byte changed at LBA 1000 on the corrupt disk: `FAIL`, `changed sectors [1000], want []`.
- Deny hook returns `EFI_SUCCESS` instead of refusing (EDK2 rebuilt from a scratch copy of the header): `FAIL` on the
  three write statuses (`write_head1000`, `write_tail110000`, `write_nested65600`).
- Classifier returns pass-through for WRITE_DENY (host test): 5 of the new checks fail.

## Limits

- QEMU's NVMe device stands in for the PS5 M.2 controller. There is no ARI proxy, no Sony hardware and no PS5 firmware
  code: `firmware/Ps5BootWindows.c` is not compiled here.
- EDK2 2024.02, not the pinned commit. A result here says nothing about the pinned build.
- Each probe is one sector. There is no reboot, no ExitBootServices, no Windows, and no NV variable check.
- The guard still lets writes reach the nested GPT area (LBA 65536 to 65599 and the backup table). This run does not
  probe those sectors; see `docs/stage1-readonly-audit.md`.
- A pass means the probes behave as expected on this stack. It does not show that the PS5 install path works.

## Read-only build (run-ro-sim.sh)

`run-ro-sim.sh` tests the Stage 1 read-only build with two apps on the same five synthetic variants. The machine adds two
USB disks: the stick that holds `\PSW\pswloader-upl.bin` (the log target) and a second USB disk without it.

- `PS5SimPkg/RoTest` probes the glue (`firmware/ps5-readonly-diag.h`): the variable guard, write-deny on every whole disk
  (the internal disk, the ESP, both USB disks), the NVMe pass-through filter, the log on the marked stick, and the stick
  refusing writes again after the log. Checked by `check-ro-sim.py --mode glue`.
- `PS5SimPkg/RoRunTest` runs the whole diagnostic, `Ps5RoRun` (`firmware/ps5-readonly-run.h`), with stand-ins only for the
  disk model lookup and the boot manager's ConnectAll. Checked by `check-ro-sim.py --mode run`: the sections of the log,
  the classification of the internal disk, and a `nomarker` variant whose stick lacks the marker: no log, nothing written.

Every boot runs on fresh copies of the images. The checker compares them with the originals (the ESP, the internal disk
and the second USB disk must not change), and requires QEMU to have powered off by itself (exit status 0, not the timeout).
Same limits as above: SIMULATED, EDK2 2024.02, QEMU NVMe for the internal disk.

    EDK2=/path/to/edk2 firmware/tests/uefi-sim/run-ro-sim.sh [OUTDIR]
