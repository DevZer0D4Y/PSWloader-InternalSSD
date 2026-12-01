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
| PASS | 95 | exit code 0 |
| FAIL | 0 | the test ran and reported a failure |
| COVERED | 4 | built and run by a `run-*.sh` wrapper in the same folder |
| EDK2-DEP | 1 | needs EDK2 headers that are not here |
| FIXTURE-MISSING | 6 | needs a file that is not in git (see below) |

Total 106 entries. The 95 passes include the DSDT compile with iasl (0 errors, 0 warnings) and the new
`firmware/test_ps5_m2_overlay.c`.

The six fixture tests are `firmware/test_edid_info.py`, `firmware/test_720p144.c`,
`firmware/test_display_choice.c`, `firmware/test_display_mode_ugreen.c`, `firmware/test_icc_linux_notify.c` and
`drivers/ps5pwr/run-hotplug-tests.sh`. Four of the C tests are compiled here but not run, because they assert that an EDID or
mode file is given as an argument. The hotplug wrapper runs, and its two FAIL lines come from the missing EDID
files, not from the code.

## Changes in this stage

- `firmware/test_ps5_m2_overlay.c` (new). Host test of the real `firmware/ps5-m2-overlay.h` on synthetic disk images:
  a nested GPT at LBA 65536, the GameOS head and tail, and the synthetic GPT that Windows sees. It checks the write
  guard for every single LBA, the read masking, the refusal of corrupted nested tables, and the fail-safe classifier.
  112,241 checks pass. To check that the test can fail, two mutants of a scratch copy of the header were run: one lets
  LBA 0 be written (65,537 failures) and one stops masking the GameOS head on read (46 failures). The BlockIo hooks
  are not covered; they need EDK2.
- `firmware/test_edid_info.py`. A missing fixture now raises `FIXTURE MISSING: ...`. Before, the helper was called
  with a NULL file pointer and crashed with SIGSEGV.
- `tools/stage0/run-host-tests.sh` and `tools/stage0/c-tests.tsv`. The runner and the companion sources for the C tests
  that cannot be built one file at a time. Each companion set was resolved from the undefined symbols of the link and
  links cleanly.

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
