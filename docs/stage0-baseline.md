# Stage 0: host build and test baseline

This page records what was reproduced on a plain Linux host, what cannot be reproduced without inputs that are
not in this repository, and how to repeat it. No console and no hardware were used.

## Environment

Ubuntu 24.04.5 LTS, x86-64. Repository at `c0b2e49` (PSWloader v1.3.1), branch
`claude/pswloader-windows-native-ssd-o8punx`.

| Tool | Version |
|---|---|
| gcc | 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04.1) |
| clang, ld.lld, lld-link | 18.1.3 |
| NASM | 2.16.01 |
| ACPICA iasl | 20230628 (`apt-get install acpica-tools`) |
| Python | 3.13.18 |
| GNU make | 4.3 |
| cmake | 3.28.3 |
| git | 2.43.0 |

## Reproduce

    tools/stage0/run-host-tests.sh

It writes `build/stage0-tests/summary.tsv` (one line per test), `logs/` (one log per test) and `pins.txt` (the
pinned inputs and whether they are present). It exits with status 1 when a test fails. It writes nothing outside
`build/` and does not use the network.

One test on its own, for example the M.2 overlay:

    T=$(mktemp -d) && clang -std=c99 -Wall -Wextra -pedantic -I firmware -o "$T/t" firmware/test_ps5_m2_overlay.c && "$T/t"

## Result of this run

| Status | Count | Meaning |
|---|---|---|
| PASS | 97 | exit code 0 |
| FAIL | 0 | the test ran and reported a failure |
| COVERED | 4 | built and run by a `run-*.sh` wrapper in the same folder |
| EDK2-DEP | 1 | needs EDK2 headers that are not here |
| FIXTURE-MISSING | 6 | needs a file that is not in git (see below) |

Total 108 entries. The 97 passes include the DSDT compile with iasl (0 errors, 0 warnings), the new
`firmware/test_ps5_m2_overlay.c`, and the two read-only build tests: `firmware/test_ps5_readonly_policy.c` (51 checks)
and `firmware/test_readonly_diag.py` (12 checks).

The six fixture tests are `firmware/test_edid_info.py`, `firmware/test_720p144.c`,
`firmware/test_display_choice.c`, `firmware/test_display_mode_ugreen.c`, `firmware/test_icc_linux_notify.c` and
`drivers/ps5pwr/run-hotplug-tests.sh`. Four of the C tests are compiled here but not run, because they assert that an EDID or
mode file is given as an argument. The hotplug wrapper runs, and its two FAIL lines come from the missing EDID
files, not from the code.

## Changes in this stage

- `firmware/test_ps5_m2_overlay.c` (new). Host test of the real `firmware/ps5-m2-overlay.h` on synthetic disk images:
  a nested GPT at LBA 65536, the GameOS head and tail, and the synthetic GPT that Windows sees. It checks the write
  guard for every single LBA, the read masking, the refusal of corrupted nested tables, and the fail-safe classifier.
  112,251 checks pass (112,241 before the classifier checks were added). To check that the test can fail, two mutants of a scratch copy of the header were run: one lets
  LBA 0 be written (65,537 failures) and one stops masking the GameOS head on read (46 failures). The BlockIo hooks
  are not covered; they need EDK2.
- `firmware/test_edid_info.py`. A missing fixture now raises `FIXTURE MISSING: ...`. Before, the helper was called
  with a NULL file pointer and crashed with SIGSEGV.
- `tools/stage0/run-host-tests.sh` and `tools/stage0/c-tests.tsv`. The runner and the companion sources for the C tests
  that cannot be built one file at a time. Each companion set was resolved from the undefined symbols of the link and
  links cleanly.

## Simulated UEFI run (EDK2 2024.02, not the pinned revision)

`firmware/tests/uefi-sim/run-m2-sim.sh` builds `M2OverlayTest.efi` from `PS5SimPkg` with EDK2 edk2-stable202402,
boots five synthetic variants under OVMF in QEMU 8.2.2, and checks the report on the USB image and the disk images.
It is SIMULATED (see the README in that folder). The app includes the same `firmware/ps5-m2-overlay.h` the firmware
includes, with `PS5_M2_UEFI_BINDING`; the build produced no warnings from it, and the only warnings were EDK2's own.

| Variant | Result | Install result | What the probes saw |
|---|---|---|---|
| good | PASS | success: overlay, 3 partitions visible | LBA 0 read as the synthetic `55AA`; GameOS head and tail read as zero; head and tail writes refused on BlockIo and BlockIo2; nested write allowed |
| corrupt | PASS | write_protected: deny hooks | raw junk read back; all four writes refused (4 deny refusals, first at LBA 1000); no sector changed |
| junk0 | PASS | write_protected: deny hooks | as corrupt: LBA 0 junk, no nested table |
| blank | PASS | not_found: pass-through | writes succeed (old behaviour, a decision still open) |
| mbr | PASS | not_found: pass-through | MBR read back; writes succeed; one partition visible |

Negative checks, on scratch copies: a changed byte at LBA 1000 on the corrupt disk fails the checker on the changed
sector; a deny hook that returns success fails it on the three write statuses; a classifier that passes WRITE_DENY
through fails 5 host checks.

A checker mismatch was caught while reading the first serial log, before the checker ran in that run: EDK2 prints hex
in upper case (`55AA`), and the checker expected lower case. The checker now compares values case-insensitively. The
firmware code did not change for it.

## Pinned inputs

| Input | Pinned by | Status here |
|---|---|---|
| EDK2 `ec82c96152507d64055a8965fe261fb9aaca3279` | `firmware/build-vN.sh` (`PINNED_EDK2_REV`) | Not present. `firmware/build-vN.sh <version> --dry-run` stops with `EDK2 checkout not found`. |
| ps5-linux-loader `14276a7` | `pswloader/pswloader-v1.3-from-upstream-14276a7.patch` | Not present, so the patch cannot be applied and the payload cannot be built. |
| WDK and EDK2 headers | `drivers/*/build.sh`, `firmware/test_native_setup.py` | Not present. The drivers were not built. |
| `firmware/testdata/*.bin` (EDID dumps) | six tests | Not in git. `.gitignore` excludes `*.bin`. |

This session can reach GitHub only for `DevZer0D4Y/PSWloader-InternalSSD`. The upstream repositories named in the
project brief were not cloned or read. To build the firmware and the payload, either attach those repositories at the
pinned revisions or provide a source archive of each.

## Findings

1. **Fixtures are not in git.** `.gitignore` has `*.bin`, so `firmware/testdata/` is absent from every clone and six
   tests cannot run from one. An EDID contains the monitor's manufacturer, product and serial numbers. Decide whether
   the dumps may be committed before changing `.gitignore`.
2. **C tests depend on undocumented companion sources.** Each file was compiled alone. The companion sets are now in
   `tools/stage0/c-tests.tsv`. A new C test with no mapping and no wrapper is reported as `LINK-DEP`, not as a failure.
3. **Firmware and drivers are not compiled here.** Only host-side logic was tested. Stage 0 is not complete until
   `firmware/build-vN.sh` runs against the pinned EDK2 and the payload builds against the pinned ps5-linux-loader.

The findings about the firmware's write paths and the M.2 layer are in `docs/stage1-readonly-audit.md`.

## Read-only build under OVMF (Stage 1, simulated)

`firmware/tests/uefi-sim/run-ro-sim.sh` builds two apps from `PS5SimPkg` with EDK2 edk2-stable202402 and boots them under
OVMF in QEMU 8.2.2 on the five synthetic variants. The machine has an ESP on virtio-blk, the internal disk on QEMU NVMe, the
USB stick that holds `\PSW\pswloader-upl.bin`, and a second USB disk without it. Every boot uses fresh copies of the images,
and `check-ro-sim.py` compares them with the originals. SIMULATED, like the M2 run above; not the pinned build, not a PS5.

`RoTest` probes the glue (`firmware/ps5-readonly-diag.h`). All five variants pass (`check-ro-sim.py --mode glue`), and QEMU powered off by itself in each.

| Probe | Result, all five variants |
|---|---|
| variable guard installed | yes |
| write-deny | every whole disk: the ESP, the internal NVMe, the marked stick, the second USB disk |
| BlockIo writes at LBA 1000, 110000, 65600 of the internal disk, and the BlockIo2 write at 1000 | write_protected |
| writes to the marked stick and to the second USB disk | write_protected, before and after the log write |
| BlockIo reads at LBA 0, 1000, 110000 | success |
| NVMe Identify (admin queue) / NVMe write at LBA 1000 (I/O queue) through the pass-through | success / access_denied |
| non-volatile SetVariable; volatile SetVariable; delete | success but nothing stored; stored; refused, not deleted |
| passed NVMe commands | reads (opcode 02, I/O queue) and Identify only |
| ESP, internal disk, second USB disk | no sector changed |

`RoRunTest` runs the whole diagnostic, `Ps5RoRun` (`firmware/ps5-readonly-run.h`), with stand-ins only for the disk model
lookup and the boot manager's ConnectAll. All six runs pass (`check-ro-sim.py --mode run`): the five variants and `nomarker`. In every variant with the marked stick, the log holds the PCI
inventory with driver names and protocols, the disks with fingerprints, the partitions and volumes, the M.2 layout
classification of the internal disk (overlay with 3 partitions for good, write-deny for corrupt and junk0, passthrough for
blank and mbr), and the USB log line; the ESP, the internal disk and the second USB disk are unchanged, and QEMU powered off
by itself. In the `nomarker` variant no log was written anywhere, no image changed, and QEMU powered off after the
two-minute wait.

EDK2's NVMe driver issues BlockIo reads through the same pass-through protocol, so the filter's read list is exercised by
every read. Writes through BlockIo are refused by the write-deny hooks before the driver; the pass-through filter is the
second layer, shown by the refused I/O write.

Not shown here: anything on a PS5. The simulation has no Sony hardware, no ICC, no PS5 firmware and no payload loader.
