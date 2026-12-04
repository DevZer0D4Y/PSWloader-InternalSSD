# Stage 1 read-only build: console test

Status: not run on a console. The steps below follow what the build does (`firmware/ps5-readonly-run.h`,
`firmware/ps5-readonly-diag.h`, `firmware/ps5_boot_manager.py`); the limits are listed at the end. The design and the
evidence behind it are in `docs/stage1-readonly-audit.md`; what the log decides is in
`docs/stage2-storage-feasibility-plan.md`.

## What the test does

The read-only build answers the first question of Stage 2: can the PSWloader firmware see the console's own SSD at all,
and through what? It writes one file, `PSWloader\logs\PS5RODIAG.LOG`, on the USB stick that holds
`PSW\pswloader-upl.bin`, and nowhere else. The log lists:

- every PCI function, with the UEFI driver that manages it and the protocols it offers;
- every disk the firmware sees, with its size and bus, and for disks not on USB a fingerprint of the first two sectors;
- the partitions the firmware finds on those disks, and the filesystems it can mount.

Before it reads anything, the build makes every disk refuse writes, USB disks included, and limits NVMe commands to reads.
The stick is lifted only while the log is written. Then the console switches itself off. It does not boot Windows and
does not start the release firmware.

## Before you start

- You need: a 16 GB USB stick (FAT32), a PC, the PS5 Fat on firmware 13.20 with PSWloader v1.3.1 installed (the
  `PSWloader.elf` you already use), and the file `ps5-upl.bin` sent with this step.
- Its SHA-256 is `a5664955d9b1894da6fa59d4ae2805f280535fe599640ff7066fa520bdd7cc14`.
- Use a separate stick for this test, not the Windows installer stick, and plug in no other USB drive. Remove the test
  file again before the stick is used for anything else (see step 3e).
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

c. Check the copy. The hash must be `a5664955d9b1894da6fa59d4ae2805f280535fe599640ff7066fa520bdd7cc14`. If it is not, stop and do not run the test:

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

   followed by the firmware vendor, the `rules` line and `variable guard: installed before the boot manager`.

c. If `PSWloader\logs\PS5DIAG.LOG` is on the stick and `PS5RODIAG.LOG` is not, the release firmware ran. Report that.

d. Send the whole `PS5RODIAG.LOG` file (not a screenshot), together with the console model and firmware version, the
   PSWloader version, which USB port the stick was in, and what you saw on screen.

e. Then delete `PSW\pswloader-upl.bin` from the stick. Otherwise the next start of the release `PSWloader.elf` with this
   stick plugged in would load the test firmware.

## What the log contains

- The build, the `PSWFWREV` marker, the firmware vendor and revision, the rules, the state of the variable guard.
- `write-deny: whole disk N (usb=...)`: one line per disk that now refuses writes. `nvme filter: controller N`: one line per
  NVMe controller limited to reads.
- `[PCI inventory]`: one line per PCI function, `bus:device.function vendor:device sub=... rev=... cls=class/subclass/prog-if
  driver="..."`, then a `protocols:` line with the GUIDs of the protocols on that function.
- `[Storage]`: one `disk N:` line per whole disk (`usb`, `size_mb`, `block`, `model`, `path`) and its `protocols:`. For each
  disk not on USB: `lba0` and `lba1` fingerprint lines (`nonzero`, `distinct`, `first8`) and the `m2-layout` lines. These
  check PSWloader's layout for M.2 drives and are expected to find nothing on the console's own SSD.
- `[Partitions on disks not behind USB]`: what the firmware's partition driver found (number, start, size, scheme, type,
  name).
- `[Volumes]`: the filesystems the firmware mounted (`usb`, `marker`, size and free space).
- `storage summary:` the counts of the above.
- `nvme command passed` (up to 16 lines): expected reads (opcode 02) and Identify (opcode 06). `nvme command refused`,
  `disk write refused` and `variable write refused` lines, if any: each is a write the build stopped.
- `log target:`, `state:` and `usb log: attempt N`: where the file went and the counts at that moment.

No serial number is read. The model strings are the controller's model name.

## Limits

- Nothing has been run on a PS5 yet. The build uses a reduced flag set (the list is in the audit doc). It may not reach
  the disk part of the log on the console; the log will show where it stopped.
- The variable guard covers the boot manager and everything after it. The platform's own DXE drivers run before that point
  and are not covered.
- The loader takes the stick file only if its `PSWFWREV` is not older than the one built into the console's `PSWloader.elf`
  (`r6.2.4` here). On a newer `PSWloader.elf` the stick file is ignored and the release firmware runs.
- The log is written only to a FAT volume on USB that holds `PSW\pswloader-upl.bin`. If the console does not see that stick
  within about two minutes, there is no log, nothing is written anywhere, and the console switches off.
- The build is a DEBUG build. If a boot-manager assert stops the console, there is no log; report that case as well.
