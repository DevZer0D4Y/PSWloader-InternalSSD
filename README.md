<img alt="PSWloader - native Windows 11 on the PS5" src="docs/img/pswloader-banner.svg">

# PSWloader

Native Windows 11 on the PlayStation 5.

PSWloader is a payload that boots a custom UEFI firmware on the PS5. The firmware starts the normal Windows Boot
Manager, and Windows runs directly on the console's hardware, no virtual machine.
The Windows kernel is used as Microsoft ships it, PatchGuard stays on, and Windows runs with Secure Boot and TPM 2.0 on and test mode off. The PS5-specific parts are the firmware, the ACPI tables and a set of Windows drivers.

## Features

- Latest stock Windows 11 from the official Microsoft ISO
- Secure Boot and TPM 2.0 on, test mode off: the PS5 drivers are signed with PSWloader's own key (Custom Kernel Signers)
- GPU driver (*AMD Oberon*, *AMD Viola* on PS5 Pro): DirectX 11, DirectX 12, Vulkan and OpenGL 4.6
- HDMI output with HDMI audio
- All 8 CPU cores / 16 threads; Windows power plans set the CPU clock, boost up to about 3.5 GHz
- Install to an internal M.2 SSD or a USB drive
- Wired Ethernet, on-board Wi-Fi (2.4 GHz / 5 GHz), Bluetooth, USB devices
- Power button shutdown, automatic fan control, power profiles *Performance* and *Efficiency*
- Firmware setup with boot order, display and power settings and a system check
- Restart from Windows boots straight back into Windows, without GameOS
- **PSWloader Dashboard** in Windows: hardware overview, power profiles and fan curve, console light colour, health check
  with automatic repair, support zip and updates

**PS5 Pro:** supported since v1.3 on system software 11.00 to 13.60, with the full GPU (60 compute units) on 13.00, 13.20
and 13.60. It is **not yet tested on a real PS5 Pro**. If you own one, please try it and send a support zip (Dashboard → Tools) in an issue, or a DM on X/Twitter: @mrNative_

PSWloader is tested and built on a PS5 Fat with system software 13.60.

**Other system software versions:** PSWloader is built to run on the same versions as PS5 Linux (3.00 to 13.60 on
Fat and Slim): the firmware takes the PCI layout from the console instead of fixed values measured on 13.60. Only
13.60 is tested so far. If you use another version and run into problems, please report them in an issue, with the logs listed
in [Troubleshooting](docs/troubleshooting.md#reporting-a-problem).

## Requirements

- A PS5 (Fat / Slim / Pro) that can run payloads through a Payload Manager
- USB drive (16 GB or more) for the official Windows 11 ISO
- **Windows 11 Pro, Enterprise or Education.** Windows 11 Home cannot use PSWloader's own driver signature (Custom
  Kernel Signers is not available on Home).
- A **second** drive as the target: internal M.2 SSD or another USB drive.
- Windows To Go is **not** supported
- HDMI display and USB keyboard

## Installation

Download the files from the [latest release](../../releases/latest).

1. Write the Windows 11 ISO to the USB drive (using Rufus or another flashing tool). In Rufus, uncheck all options in the *Customize Windows installation?* window.
2. Extract `pswloader-v*-Install-Files.zip` to the root of the USB drive.
3. Copy `PSWloader.elf` into a folder of the Payload Manager on the console.
4. Plug in the Windows USB installer drive and your target drive, then start **PSWloader.elf**. When the orange light stays on, wake the console.
5. On the PSWloader screen press `DEL` and pick the Windows USB installer drive. On an NTFS drive the console restarts once by itself.
6. Install Windows as usual. If Setup asks about an upgrade, choose **No**. On the internal M.2 SSD, ignore the two tiny reserved partitions (~33 MB and ~17 MB) — they belong to PlayStation (GameOS) and must stay untouched; only delete any other existing partitions and install into the unallocated space.
7. Setup restarts come back through PSWloader by themselves and Setup continues automatically (you can unplug the USB installer drive after the first restart). If a restart ever ends in GameOS, start **PSWloader.elf** again.
8. Before the first sign-in Windows shows **"Just a moment..."** while all PS5 drivers and tools install automatically. This usually takes 5–15 minutes; do not switch the console off. On the first sign-in, confirm the restart prompt to activate all drivers.
9. Press `ESC` on the PSWloader screen to open the UEFI menu: under *Boot → Boot order*, move the installed Windows drive to the top if needed. Optionally turn on **Fast boot** (shorter start screen).

**Please read carefully:**
Secure Boot, TPM 2.0 (a software TPM in the firmware) and the driver signature are set up during the installation; test
mode stays off. Many anti-cheat systems in games still refuse it: they only accept drivers signed by Microsoft, and the PS5
drivers are signed with PSWloader's own key.

PSWloader does not write to the console's flash or to GameOS data. On the internal SSD Windows only sees the area
behind GameOS, and writes into the GameOS area are blocked. Back up anything important before installing anyway.

## Troubleshooting

Fixes for common problems, known issues and the logs to attach to an issue are in **[docs/troubleshooting.md](docs/troubleshooting.md)**.

## Updating an existing installation

**From v1.2 or older to v1.3: install Windows again.** v1.3 changes how Windows starts (Secure Boot, TPM 2.0, signed
drivers), so an older installation cannot be updated in place. Back up your files, then follow the installation steps
above with the new files. The v1.3 `PSWloader.elf` still starts older installations until you have reinstalled.

**From v1.3 on**, PSWloader checks for a new release when you sign in and offers to install it, and the PSWloader
Dashboard can look for updates too (see [docs/updating.md](docs/updating.md)). Later firmware updates come with the
update and need no new `PSWloader.elf`; replace the ELF only when a release says so.


## Support

If you enjoy this project and want to support my work, I'd be really happy if you bought me a coffee: https://buymeacoffee.com/mrnative

If you're a content creator showcasing PSWloader, it would be great if you could link this GitHub repository as well as my [Buy Me a Coffee](https://buymeacoffee.com/mrnative) page and give it a quick mention.

## Building from source

- **Firmware**: EDK2 at `ec82c96152507d64055a8965fe261fb9aaca3279` with `firmware/edk2/*.diff` applied, then
  `EDK2=/path/to/edk2 firmware/build-vN.sh <version>`. Stage 1: `firmware/build-bootstrap.py`.
- **Payload**: [ps5-linux-loader](https://github.com/ps5-linux/ps5-linux-loader) at `14276a7` plus
  `pswloader/pswloader-v1.3-from-upstream-14276a7.patch`, built with the ps5-payload-sdk.
- **Drivers**: `drivers/<name>/build.sh` (clang and lld-link against the WDK NuGet packages). Release builds are signed
  with PSWloader's Custom Kernel Signers key, which is not part of the repository; for your own builds use your own key
  and Secure Boot keys.
- **Installer**: `installer/launcher/build.sh` and `installer/tools/make-payload.py`.

## Credits

- [PS5 Linux](https://github.com/ps5-linux) and [ps5-linux-loader](https://github.com/ps5-linux/ps5-linux-loader)
- [amdgpu-wddm](https://github.com/D-Ogi/amdgpu-wddm) by D-Ogi, the base of the GPU driver
- [ps5-hackintosh](https://github.com/rodri0x/ps5-hackintosh)
- [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk)
- [EDK2](https://github.com/tianocore/edk2), [LVGL](https://github.com/lvgl/lvgl) and
  [LvglPkg](https://github.com/hamitcan99/LvglPkg)
- The Linux `amdgpu` driver, Mesa, DXVK and vkd3d-proton

### How it was made

This project was developed with Claude doing the heavy lifting. Claude had full control of a hardware lab around the
console: it could cut the PS5's power through a smart plug and read its power draw live, press the console's power
button with a Fingerbot, watch the HDMI output through a capture card, start payloads in GameOS remotely and log into
Windows over SSH. With no serial port on the PS5, early firmware stages reported their progress as patterns in the
power draw. Every hardware detail in this repository was measured on the console this way.

## License

PolyForm Noncommercial 1.0.0 (no commercial use), see [LICENSE](LICENSE). Exceptions are marked in the files: `drivers/ps5gbe`, `drivers/ps5pwr`, `drivers/ps5wifi`, `drivers/ps5btx`
and `firmware/atom-host/kmd-*.h` are GPL-2.0-only, `firmware/ps5-led.h` is GPL-2.0-only or PolyForm Noncommercial, the payload patch is GPL-3.0, and the GPU driver keeps the PolyForm
Noncommercial license of amdgpu-wddm. Third-party components and their licenses are listed in
[THIRD-PARTY.md](THIRD-PARTY.md).

Windows is a trademark of Microsoft. PlayStation and PS5 are trademarks of Sony Interactive Entertainment. This project
is not affiliated with either.
