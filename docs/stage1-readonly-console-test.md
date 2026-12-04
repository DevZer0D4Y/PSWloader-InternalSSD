# Stage 1 read-only build: console test

Status: not run on a console. The steps below follow what the build does (`firmware/ps5-readonly-run.h`,
`firmware/ps5-readonly-diag.h`, `firmware/ps5_boot_manager.py`); the limits are listed at the end. The design and the
evidence behind it are in `docs/stage1-readonly-audit.md`.

## What the test does

The read-only build writes one file, `PSWloader\logs\PS5RODIAG.LOG`, on the USB stick. It collects the PCI devices, the
disks on the internal bus (their size, their model, and the first sectors of the GameOS layout), and the USB volumes. It
protects the internal disks and the NVMe controller before it reads, and it powers the console off after the log is
written. It does not boot Windows and does not start the release firmware.

## Before you start

- You need: a 16 GB USB stick (FAT32), a PC, the PS5 Fat on firmware 13.20 with PSWloader v1.3.1 installed (the
  `PSWloader.elf` you already use), and the file `ps5-upl.bin` sent with this step.
- Its SHA-256 is `47fa1c290057f5c44ea48b91ef2ae597e148a77c7b09d124e813b49d91456fb7`.
- Use a separate stick for this test. Do not use the Windows installer stick, and remove the test file again before the
  stick is used for anything else (see step 3e).
- Stop if the console runs a `PSWloader.elf` newer than v1.3.1. The loader then ignores the stick file, and the release
  firmware runs instead (see "Limits").
- Keep your normal backups. The read-only build writes nothing to the internal SSD or to the ESP, but this is the first run
  of this firmware on the console.

## 1. Prepare the stick (Windows PowerShell 5.1, one command per line)

a. Format the stick as FAT32 (not exFAT, not NTFS): in Explorer, right-click the stick, Format, File system FAT32, Quick
   format.

b. Create the folder `PSW` in the root of the stick and copy the file into it, renamed `pswloader-upl.bin`. Replace `E:`
   with the drive letter of the stick, and run from the folder that holds `ps5-upl.bin`:

       New-Item -ItemType Directory -Path E:\PSW -Force
       Copy-Item .\ps5-upl.bin E:\PSW\pswloader-upl.bin

c. Check the copy. The hash must be `47fa1c290057f5c44ea48b91ef2ae597e148a77c7b09d124e813b49d91456fb7`. If it is not, stop and do not run the test:

       Get-FileHash -Algorithm SHA256 E:\PSW\pswloader-upl.bin

d. Make sure the folder `PSW` on the stick holds no `pswloader-kernel.bin` (delete it if it does). The loader then uses
   the kernel built into `PSWloader.elf`.

e. Eject the stick.

## 2. The console

a. Power the console fully off, plug the stick into a USB port of the console, and leave any other USB drive out.

b. Start `PSWloader.elf` from the Payload Manager as you did for the installation (README, Installation, step 4). If the
   console sits in rest mode with an orange light, wake it as the README describes.

c. Expected: the screen may stay black. The read-only build draws no PSWloader screen. The console switches itself off
   after the log is written, usually within a minute or two, and at most about two minutes after the wait for the stick
   starts.

d. If a PSWloader screen with a boot menu appears, the release firmware is running, not this build. Do not continue: hold
   the power button until the console switches off, and report it.

e. If the console has not switched off after three minutes, hold the power button until it switches off, and report it.

f. Do not run the test a second time before the first log has been sent.

## 3. The PC

a. Plug the stick into the PC. Open `PSWloader\logs\PS5RODIAG.LOG`. If the file is not there, report it. Do not run the
   test again.

b. The first lines should be:

       PSW read-only diagnostic (Stage 1), build r6.2.4
       firmware marker PSWFWREV:r6.2.4
       rules: no write to a disk or the ESP, no UEFI variable kept after power-off; this log goes to USB only

c. If `PSWloader\logs\PS5DIAG.LOG` is on the stick and `PS5RODIAG.LOG` is not, the release firmware ran. Report that.

d. Send the whole `PS5RODIAG.LOG` file (not a screenshot), together with the console model and firmware version, the
   PSWloader version, which USB port the stick was in, and what you saw on screen.

e. Then delete `PSW\pswloader-upl.bin` from the stick. Otherwise the next start of the release `PSWloader.elf` with this
   stick plugged in would load the test firmware.

## What the log contains

- `PSW read-only diagnostic (Stage 1), build r6.2.4`, `firmware marker PSWFWREV:r6.2.4`, and the `rules` line.
- `firmware ... rev ...`: the firmware vendor and revision as the console reports them.
- `[PCI inventory]`: one line per PCI function, `bus:device.function vendor:device sub=... rev=... cls=...`.
- `disk N: usb=... removable=... present=... size_mb=... model="..." path=...`: one line per whole disk. The model is the
  controller's model string (no serial number); the path shows the PCI location and the bus.
- For each disk on the internal bus: `disk N: lba0_55aa=... lba1_efi=... nested_55aa=... nested_efi=... backup_efi=...
  plan=...`, then `nested entry` lines for each partition of the GameOS layout (type GUID, first and last LBA, name).
- `write-deny: whole disk N refuses every write`, and `nvme filter: controller N on the internal bus, identify and reads
  only`.
- `nvme command passed` (up to 16 lines): the commands that reached the controller. Expected: reads (opcode 02) and
  Identify (opcode 06).
- `nvme command refused` and `variable write refused` lines, if any. Each is a write the build stopped.
- `state:` and `usb log: attempt N`: the counts when the file was written.

## Limits

- Nothing has been run on a PS5 yet. The build uses a reduced flag set (the list is in the audit doc). It may not reach
  the disk part of the log on the console; the log will show where it stopped.
- The variable guard covers the boot manager and everything after it. The platform's own DXE drivers run before that point
  and are not covered.
- The loader takes the stick file only if its `PSWFWREV` is not older than the one built into the console's `PSWloader.elf`
  (`r6.2.4` here). On a newer `PSWloader.elf` the stick file is ignored and the release firmware runs.
- The log is written only to a FAT volume behind USB. If the console does not see the stick within about two minutes, there
  is no log, and the console switches off.
- The build is a DEBUG build. If a boot-manager assert stops the console, there is no log; report that case as well.
