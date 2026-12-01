# Troubleshooting & Logs

## Reporting a problem

Please open an issue and attach the logs that fit your case:

- **Windows reaches the desktop:** open the **PSWloader Dashboard**. *Health* shows what is wrong and *Troubleshoot* can
  fix common problems. For an issue, create a support zip under *Tools* and attach it. See [selfcheck.md](selfcheck.md).
- **Windows does not start:** run the firmware's system check. Press `ESC` on the PSWloader Boot Manager screen, open
  *Diagnostics → Run system check*, and attach the file it writes, `\PSWloader\logs\PS5DIAG.LOG`. It goes to a FAT32 USB
  drive if one is plugged in, otherwise to the EFI partition of the Windows drive.
- **No picture after waking the console, the light stays on or pulses, or the console goes back to GameOS:** prepare a
  debug drive (below) and attach its logs.
- **Windows Setup shows no disks:** attach the folder `PSW\logs` from the USB installer drive (one log per Setup start).

Please also write your console model (for example CFI-2016), the system software version and your TV or monitor model.

### Debug drive

The firmware cannot write to NTFS or exFAT, and it only writes into log files that are already there. For a debug run
use a USB drive formatted as **FAT32** (any size, it can be your installer drive if that one is FAT32):

1. In the root of the drive create an empty folder `PSW`.
2. Copy `PS5UEFI.LOG`, `PS5WARM.LOG` and `PS5RESCU.LOG` from the root of `pswloader-v*-Install-Files.zip` into the root
   of the drive. Copy them as they are; do not create or edit them yourself.
3. Plug the drive into the console (a rear USB port, no hub), start `PSWloader.elf` and wake the console as usual.
4. If nothing shows up, wait 2 minutes, then switch the console off by holding the power button.
5. Back in GameOS, start `PSWloader.elf` once more. This adds to the log how far the last start got. You do not need
   to wake the console again.
6. Attach these files from the drive, also when they look empty:
   - `PSW\pswloader-elf.log`
   - `PS5UEFI.LOG`, `PS5WARM.LOG`, `PS5RESCU.LOG`

`pswloader-elf.log` is also kept on the console in `/data/pswloader/` (FTP).

**System software other than 13.60:** PSWloader is built to run on the same versions as PS5 Linux (3.00 to 13.60,
Fat and Slim), but only 13.60 is tested. If you use another version, please report in an issue whether it works, with
the logs above, even when everything works.

## Known issues

### Windows Setup shows "Install driver to show hardware" (no keyboard and mouse)
Fixed in v1.2. With v1.1: if Windows Setup asks for a driver and keyboard and mouse do not work, do one **cold restart**:
switch the console off, start `PSWloader.elf` again from GameOS and pick the USB installer drive with `DEL` on the
PSWloader screen.

This only happens when a Windows installation already existed (the firmware found it) and Windows Setup was started
through *Boot once from ...* in the Boot Manager, usually after the restart an NTFS USB installer drive asks for.

## Common issues

### No disks listed in Windows Setup
The PS5 storage drivers in Windows Setup need test signing in the boot entry of the USB installer drive. On a FAT32
drive PSWloader sets it by itself. On an NTFS drive (Rufus) PSWloader sets it in the first start and restarts the console once
by itself; after that the disks are listed. A drive written as a read-only image (for example Etcher with the
ISO as is) cannot be changed: write it again with Rufus (FAT32 or NTFS) and extract `pswloader-v*-Install-Files.zip`
onto it. Windows cannot be installed onto the drive that holds the installer. You need a second, empty drive
(Windows To Go is not supported). Connect it before you start PSWloader; a drive added while Setup runs needs a cold start through
GameOS. If the disks are still missing, see *Reporting a problem* above.

### Windows stays on "Just a moment..." for a long time
Before the first sign-in PSWloader installs the PS5 drivers. This usually takes 5–10 minutes. After 20 minutes it is
stopped, and Windows continues to the sign-in. If the installation fails or is stopped, a support zip is written to
`C:\PSWloader\selfcheck\results` and a notice at the first sign-in shows where it is. Attach that zip to an issue.
Logs: `C:\PSWSetup\logs` and `C:\Windows\Setup\Scripts\psw-setupcomplete.log`.

### Windows Update broke a driver
PSWloader keeps Windows Update from replacing PS5 drivers. If a big Windows update resets something, open the PSWloader Dashboard, run a health check and use *Troubleshoot*, or run the updater again.
