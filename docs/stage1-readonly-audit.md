# Stage 1: read-only diagnostics, write inventory and gaps

Status: the read-only build exists (`firmware/build-vN.sh <VERSION> --readonly-diag`). It was compiled with the pinned
EDK2 revision, covered by host tests and run under OVMF in a simulation (`docs/stage0-baseline.md`). It has NOT been run
on a console. The console steps are in `docs/stage1-readonly-console-test.md`; the next phase waits for their log.

Rules from the project brief for this stage: read only; collect non-sensitive information about storage, firmware,
interfaces and hardware resources; write the logs to the 16 GB USB stick; write nothing to the original SSD; write
nothing to the console flash.

## What the v1.3.1 firmware already reads

| Information | Where | Notes |
|---|---|---|
| Number and size of internal disks | `firmware/ps5-diag-uefi.h:158-171` (`Ps5DiagStorage`) | Only the count and the size of the first disk. No model, no GPT content. |
| PCI inventory: IDs, subsystem, revision, class | `firmware/ps5-diag-uefi.h`, `Ps5DiagAppendPciInventory` | Read through `EFI_PCI_IO` config space. |
| NVMe model string | `firmware/Ps5BootWindows.c:1996` | Identify Controller (opcode `0x06`, CNS=1) through NVM Express pass-through. The model is bytes 24..63. This is the only NVMe command in `firmware/` and `drivers/` (grep for `Opcode`). |
| GameOS layout (nested GPT at LBA 65536, GameOS head and tail) | `firmware/ps5-m2-overlay.h` | Validated on synthetic disks by `firmware/test_ps5_m2_overlay.c`. Not yet logged by the diagnostic. |
| System check verdict and log | `firmware/ps5-diag.h`, `firmware/ps5-diag-uefi.h`, `PS5DIAG.LOG` | Verdict GREEN, ORANGE or RED. |

Serial numbers are not read today. If a serial is added for Stage 1, it must be masked before it is written, as the
support zip already does for Windows.

## Writes on the boot path

Every write below is in the v1.3.1 code. The table gives the condition under which it happens, as far as the code
shows. "Selected" is the boot volume chosen by the boot code; "config ESP" is `mPs5ConfigEsp`, which is the internal
ESP when there is one.

| # | Write | Condition | Where |
|---|---|---|---|
| W1 | `\PS5DIAG.LOG` on the config ESP (or the boot ESP) | Every start, unless diag is `once` or `full`. The code comment says the log "is written at every start". | `Ps5BootWindows.c:1771-1773`; USB is skipped there by `ps5-diag-uefi.h:289` |
| W2 | `\PS5DIAG.LOG` fallback to the ESP | Diag check with no FAT32 USB drive | `ps5-diag-uefi.h:306-312` |
| W3 | `\PS5UEFI.CFG` (with `.NEW` and `.BAK`) on the config ESP | Settings changed. Also one write when the file is invalid. | `Ps5PowerPresetSave`, `Ps5BootWindows.c:1140-1182`; callers at lines 1343, 1549, 1650, 1785 |
| W4 | `\PS5DSTEP.TXT` on the config ESP, one line per step | `diag=once` or `diag=full` | `Ps5DiagMark`, `Ps5BootWindows.c:1730-1744` |
| W5 | `diag=off` written to `\PS5UEFI.CFG` (consumes the one-time key) | `diag=once` | `Ps5BootWindows.c:1783-1785` |
| W6 | `\PSWloader\fan-gameos.bin` on the ESP | The stored GameOS fan table differs from the one read | `Ps5ApplyFanTarget`, `Ps5BootWindows.c:1402-1405` |
| W7 | `\EFI\Microsoft\Boot\BCD` and `BCD.PSWNEW` on the selected ESP | Testsigning not yet enabled (the code checks first, so it is idempotent) | `Ps5BcdTestsign`, `Ps5BootWindows.c:1251-1280`; callers at 1351 and 1555 |
| W8 | `\PS5VBIOS.BIN` and `\PS5WIFIFW.BIN` on the selected volume (ESP or USB) | Builds with `PS5_NATIVE_SETUP`, before bootmgr | `Ps5BootWindows.c:2511-2512`; `ps5-vbios-export.h:30-36`; `ps5-wifi-fw-export.h:101-106` |
| W9 | `\PS5UEFI.LOG`, `\PS5WARM.LOG`, `\PS5RESCU.LOG` | Any volume that already has a slot file of the exact size | `LogExportDxe.c:43-72` (write), `84-125` (loop over all volumes) |
| W10 | `\PSWloader\firmware\update.txt` on the ESP root | Firmware self-update state | `Ps5UpdState`, `Ps5BootWindows.c:1014-1018`; `Ps5FirmwareSelfUpdate` at 1021 |
| W11 | `BCD.PSWLAB` and a BCD edit | Only with `PS5_LAB_SANDISK`. That flag is not in the pinned `build-vN.sh` flags. | `Ps5BootWindows.c:1224-1226`, `1552-1553` |

W1 and W2 are the ones that matter most for Stage 1. A plain start writes `PS5DIAG.LOG` to the internal ESP whenever
one exists, so the v1.3.1 release cannot be used for a no-write diagnostic.

## UEFI variables

Two places set `PlatformLang` with `EFI_VARIABLE_NON_VOLATILE`:

- `firmware/Ps5BootWindows.c:1119`, in `Ps5PowerPresetLoad` (defined at line 1088). It runs on the start path (calls at
  lines 2544 and 2636), so it runs on every start that gets there.
- `firmware/Ps5PlatformPkg/Ps5InfoDxe/Ps5InfoDxe.c:434-435`, when the language is changed in the setup menu.

Every other variable the firmware sets is `BOOTSERVICE_ACCESS | RUNTIME_ACCESS` without NV, so it is volatile.

The boot manager writes non-volatile variables too. `EfiBootManagerAddLoadOptionVariable` (line 1910) and
`EfiBootManagerRefreshAllBootOption` (lines 1953, 2539, 2634) create and delete `Boot####` options on the start path,
and `BootNext` is cleared at line 943. That code comes from the EDK2 BDS library, which is not in this repository.

`README.md:65` says: "PSWloader does not write to the console's flash". The repository does not say where the UEFI
variable store is on this console. If that store is the SPI flash, the README is wrong for `PlatformLang` and for
the boot options. This needs an answer before any build is called read-only.

## M.2 overlay: fail-open in the UEFI layer (fixed on this branch)

- Before the fix (v1.3.1, `firmware/ps5-m2-overlay.h:367`), `Ps5InstallM2BlockIoOverlay` returned `EFI_NOT_FOUND` when no disk had a valid nested
  GPT (`FoundStatus`, line 373). The caller (`Ps5BootWindows.c:2185-2189`) logs the status and continues with no write
  guard. The `--m2-overlay` help text in `firmware/build-uefi.py` says the same: "no-op without nested GPT".
- `Ps5M2ShouldFailSafeProtect` (`ps5-m2-overlay.h:267`) is written for this case: a disk that looks like GameOS with no
  usable nested table. Nothing called it before the fix; the classifier calls it now.
- The Windows filter `drivers/ps5m2flt/ps5m2flt.c` documents a fail-safe write protection for the same case (header
  comment, lines 12-13 and 21). Not verified here. It only runs once Windows is loaded.

The brief says: in case of an error or an unknown configuration, stop without writing to the original storage. This is
now implemented on this branch. `Ps5M2PlanDisk` classifies every internal disk once, and `Ps5InstallM2BlockIoOverlay`
installs write-deny hooks on a disk that shows GameOS evidence but has no valid overlay, and on a disk it cannot read.
Reads stay open; every write returns `EFI_WRITE_PROTECTED` on BlockIo and BlockIo2. USB and removable disks are never
denied. Blank and Windows-formatted disks keep the old pass-through, and whether a blank internal disk should be denied
is an open decision.

Evidence: 10 new host checks in `firmware/test_ps5_m2_overlay.c` (section 12); a classifier mutant fails 5 of them; and
the simulated UEFI run in `firmware/tests/uefi-sim/` (5 variants, all as expected). The classifier uses the Case 1 and
Case 2 rules already in the header. Nothing in the repository is a console dump that confirms them, so the read-only
diagnostic (gate 6 below) has to log LBA 0 and the nested sectors of the PS5 before the rules are trusted.

## Write guard gaps (test-confirmed behaviour)

- The guard allows writes to the nested GPT itself: LBA 65536 to 65599 and LAST_LBA-32 to LAST_LBA. The synthetic view
  hides those sectors from Windows, but a raw writer can still reach them, and a raw write there changes the table the
  firmware trusts. `firmware/test_ps5_m2_overlay.c` (section 7) documents the current behaviour. Decide whether the
  nested table is protected after installation.
- The only NVMe command in the firmware is Identify. Windows drivers were not checked for NVMe commands in this step.

## Gates for the read-only build (implemented on this branch)

Build: `firmware/build-vN.sh <VERSION> --readonly-diag`. It replaces the pinned release flags with its own set
(`--readonly-diag --lab-rev r6.2.4`). Code: `firmware/ps5-readonly-policy.h` (the decisions, host-tested by
`firmware/test_ps5_readonly_policy.c`), `firmware/ps5-readonly-diag.h` (UEFI glue: variable guard, write-deny, NVMe filter,
USB log) and `firmware/ps5-readonly-run.h` (the run). Source wiring: `firmware/test_readonly_diag.py`.

| Gate | Status | What the code does |
|---|---|---|
| 1. Logs to USB only | Implemented | The run never calls the release logging (`Ps5DiagSaveLog*`, the ESP fallback). The only file write is `\PSWloader\logs\PS5RODIAG.LOG`, on a volume behind USB that holds `\PSW\pswloader-upl.bin` (the test stick). |
| 2. No configuration or step writes | Unreachable | The run powers the console off before the release path (`Ps5PowerPresetSave`, `Ps5DiagMark`, `diag=once`) is entered. Checked in the source. |
| 3. No NV variable writes | Implemented, with one limit | `gRT->SetVariable` is replaced at the start of `PlatformBootManagerBeforeConsole`. Non-volatile, append, hardware-error and authenticated writes, and all deletes, return EFI_SUCCESS and store nothing; refused names are logged. Volatile writes pass. Limit: writes before that point (the platform's own DXE drivers) are not covered. |
| 4. No Windows-side writes (W6 to W8, W10, W11) | Unreachable | Their release functions are not called in this build. They are not removed from the binary. |
| 5. `LogExportDxe` writes only to USB | Not in the build | `--log-export` is not in the flag set, and `--readonly-diag` refuses it. |
| 6. Storage inventory, read-only | Implemented | PCI: every function with the managing UEFI driver (ComponentName2) and the protocols on its handle. Disks: bus, flags, geometry, model (controller Identify bytes 24 to 63 for NVMe, Inquiry for USB; no serial number), path kinds, protocols. Disks not behind USB: a fingerprint of LBA 0 and 1 (non-zero bytes, distinct byte values, first 8 bytes), and on 512-byte disks PSWloader's M.2 layout check (`m2-layout`: LBA 0, 1, 65536 to 65569 and the backup header). Partitions the firmware found on disks not behind USB (type, position, name; no unique signatures). Volumes the firmware mounted (size, free space, marker). |
| 7. Stop after the report | Implemented | `ResetSystem(EfiResetShutdown)`; if it returned, the loop halts. The release boot path is not entered. |

Beyond the gates:
- Write-deny (`EFI_WRITE_PROTECTED` on BlockIo and BlockIo2) on every whole disk, USB disks included. The first version of
  this step denied only disks not behind USB. That is not safe for this project: the interface of the console's own SSD
  is not known, and a storage device that appears behind USB would have stayed writable and could have received the log.
  Now the only exception is the disk of the marked stick, lifted for the log write and denied again right after it.
  Blank disks are denied as well; this decides the open question of the earlier step.
- NVMe pass-through on every controller: admin Get Log Page, Identify and Get Features; I/O Read and Compare. Every other
  command returns EFI_ACCESS_DENIED. The first 16 passed commands are logged.

Flags of `build-vN.sh --readonly-diag`. Left out on purpose: `--native-setup`, `--lvgl-ui` (setup UI, NV writes),
`--log-export`, `--usb-mass-quiet` (it stops USB mass storage from binding, which the log needs), `--m2-overlay` (the overlay
install is not run), `--hdmi-probe`, `--hdmi-prepare`, `--hdmi-edid-request` (ICC and converter commands; "preparation writes"
in the flag's help), `--native-dp-*`, `--native-atom-library`, `--nvme-preinit`, `--warm-reentry`, `--warm-hw-timer`,
`--exception-power-telemetry`, `--entry-power-telemetry`, `--display-*`, `--menu-idle-seconds`, `--setup-seconds`.
`build-uefi.py` refuses these together with `--readonly-diag`. Still applied, as in the release base: the unconditional
platform patches of the pinned build (forced fixed media for USB mass storage, NVMe pass-through timeout, boot reads, boot
snapshots, timers). They were not analysed for writes in this step; the console log is the check.

The console route is a stick, not a new `PSWloader.elf`. The loader (`pswloader/pswloader-v1.3-from-upstream-14276a7.patch`,
`fetch_linux`) takes `PSW/pswloader-upl.bin` from a USB stick instead of the built-in UPL, unless its `PSWFWREV:rA.B.C` marker
is older than the built-in one (`psw_fw_rev`). A missing marker counts as older, so the stick file would be ignored and the
release firmware would run, which writes to the ESP. The first build of this step had no marker: the release marker
(`mPs5FwRevMarker`) is compiled only with native setup. The read-only run now defines its own `PSWFWREV:` marker. Check every
build: `PSWFWREV:r6.2.4` must be found in `ps5-upl.bin` (`grep -a -o PSWFWREV:r[0-9.]* ps5-upl.bin`).

Verification in this step:
- Host: `test_ps5_readonly_policy.c`, 53 checks (a mutant that ignores the marker fails them); `test_readonly_diag.py`,
  15 checks; the whole host suite 97 PASS, 0 FAIL.
- Build: pinned EDK2 `ec82c96152507d64055a8965fe261fb9aaca3279`, `build-vN.sh ro-stage1 --readonly-diag`: BUILD_EXIT=0;
  `ps5-upl.bin` is PS5UPL01, 4,423,680 bytes, sha256 `a5664955d9b1894da6fa59d4ae2805f280535fe599640ff7066fa520bdd7cc14`,
  marker `PSWFWREV:r6.2.4` in the clear, manifest `readonly_diag: true`, no warning from the new files; the variable guard
  is the first statement of `PlatformBootManagerBeforeConsole` in the generated source.
- Simulation (EDK2 2024.02, OVMF, QEMU NVMe as the internal disk, a marked stick and a second USB disk): the glue probes
  pass on 5 of 5 variants and the whole run (`Ps5RoRun`) on 6 of 6, including a stick without the marker (no log, nothing
  written, power-off). Results in `docs/stage0-baseline.md`.

Not verified: anything on a PS5. Whether this flag set reaches the disk probes on the console, whether the stick is found
within the 120 s retry window, and whether the platform's DXE drivers write anything before the boot path: only the console
run answers these.

Open points:
- The variable guard returns success for a refused write. That keeps the boot manager's DEBUG ASSERTs (after a failed
  SetVariable, `BmBoot.c`) from stopping the console. The boot manager then believes the write happened; nothing in this run
  depends on it. If the console run still stops in the boot manager, the log will show the last line written.
- Writes made by platform DXE drivers before `PlatformBootManagerBeforeConsole` are not covered (gate 3). Commands sent
  through other pass-through protocols (SCSI, ATA, USB) are not filtered; this build sends none.

## Hardware-independent checks already done

- `firmware/test_ps5_m2_overlay.c`: the overlay logic, the write guard and the fail-safe classifier on synthetic disks
  (see `docs/stage0-baseline.md`).
- `firmware/tests/uefi-sim/`: the overlay and the write-deny hooks run as UEFI code under OVMF/QEMU on five synthetic
  disks. SIMULATED, EDK2 2024.02, not the pinned revision; all five variants as expected (see `docs/stage0-baseline.md`
  and the README in that folder).
- `firmware/acpi/ps5-dsdt.asl`: compiles with iasl, 0 errors and 0 warnings.

## What is not analysed yet

The brief asks for a full analysis. This step covers the storage path, the diagnostics and the write paths only. Still
open:

- How the payload initialises the hardware (`pswloader/`, the hypervisor steps by firmware version, and the PCI
  handoff in `firmware/pci-handoff.c`). Only the PCI window logic was read.
- ACPI generation (`firmware/acpi-handoff.c`, `firmware/acpi/ps5-dsdt.asl`).
- Which drivers Windows Setup loads for the internal disk, and how the boot manager gets the devices.
- Differences between 13.20 and 13.60. The repository has no 13.20-specific code (grep for `13.20`, `0x1320` and `13.2`
  in `firmware/`, `drivers/`, `installer/`, `pswloader/` and `docs/`). `README.md:26` names 13.20 only for the PS5 Pro
  GPU. `README.md:29` says PSWloader is tested and built on a Fat with 13.60. The PCI windows are read from the console at
  run time (`firmware/pci-handoff.c`, comment for r5.26.7), not fixed constants. So 13.20 behaviour is unverified.

## Console test

Steps, expected log and limits: `docs/stage1-readonly-console-test.md`. The read-only UPL (`ps5-upl.bin`, sha256
a5664955d9b1894da6fa59d4ae2805f280535fe599640ff7066fa520bdd7cc14) is produced by `firmware/build-vN.sh ro-stage1 --readonly-diag` on the pinned EDK2 revision. The upstream EDK2
tree the build needs was available in the scratch area; `ps5-linux-loader` is not needed for the stick route.

Questions still open. None of them blocks the console run:
1. Is the internal SSD holding a Windows installation or an ESP? (This build writes no sector of it, but the answer matters
   for reading the console log.)
2. Is the UEFI variable store in SPI flash? (The guard refuses the writes either way; the answer matters for what the flash
   holds.)
3. May the EDID dumps in `firmware/testdata/` be committed? (They carry monitor serial numbers.)
