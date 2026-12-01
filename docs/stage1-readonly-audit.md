# Stage 1: read-only diagnostics, write inventory and gaps

Status: analysis only. This step does not change the firmware. The firmware needs the pinned EDK2 tree to compile, and
that tree is not available here (see `docs/stage0-baseline.md`). So no diagnostic build was produced, and nothing below
has been run on a console.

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

## Gates for a read-only diagnostic build (proposal, not implemented)

A build flag `PS5_READONLY_DIAG` (name to be agreed). When it is set:

1. Logs go to a FAT32 USB stick and nowhere else. `Ps5DiagSaveLogEx` never takes the ESP fallback (W2), and the
   start-time save at `Ps5BootWindows.c:1771-1773` (W1) does not run.
2. No configuration or step writes: `Ps5PowerPresetSave` refuses (W3), `Ps5DiagMark` opens no file (W4), and
   `diag=once` does not consume its key (W5).
3. No NV variable writes: no `PlatformLang` NV (line 1119 and `Ps5InfoDxe.c:434-435`), and no `Boot####` or
   `BootNext` changes from the boot manager.
4. No Windows-side writes: W6 to W8, W10 and W11 are compiled out.
5. `LogExportDxe` (W9) writes only to USB volumes, not to any volume that has a slot file.
6. Storage inventory, read-only, reusing the existing paths: BlockIo geometry per disk; the model from the existing
   Identify; the PCI location of the controller; `Ps5M2BuildOverlay` on the internal disk, logging whether the nested
   table is valid, its partitions, and its usable range. Reads only at LBA 1, LBA 65536 to 65569 and LAST_LBA.
7. After the report the firmware stops. It does not hand over to Windows Boot Manager.

Gates 1 to 5 need the EDK2 tree to compile and to check. Gate 6 is new code and needs the same tree.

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

None yet. The v1.3.1 release can run its System check, but W1 writes to the internal ESP on every start, so it does not
meet the brief's no-write rule. The read-only build above has to exist first.

Questions that block the next step:

1. Is the internal SSD currently holding a Windows installation or an ESP? (It decides whether W1 and W3 would write to
   a real ESP.)
2. Is the UEFI variable store on this console in SPI flash? (It decides whether `PlatformLang` and the boot-manager
   writes are allowed at all.)
3. May the upstream sources (EDK2 `ec82c96`, ps5-linux-loader `14276a7`) be attached to this session, or should a source
   archive be provided?
4. May the EDID dumps in `firmware/testdata/` be committed? (They carry the monitor's serial numbers.)
