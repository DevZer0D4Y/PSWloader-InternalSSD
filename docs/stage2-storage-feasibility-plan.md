# Stage 2: what the Stage 1 log decides about the console's own SSD

Status: not started. Stage 2 needs the log of the Stage 1 read-only build from the console
(`docs/stage1-readonly-console-test.md`). Nothing below is a result. It is the plan for reading that log, with the
conditions the project brief sets for each architecture.

## The goal and where the repository stands

The goal is Windows 11 on the console's own 825 GB SSD, soldered to the board, with no M.2 drive and no external disk,
and with GameOS, its games and its saves left intact.

Verified in this repository:

- PSWloader v1.3.1 installs Windows on a drive in the M.2 expansion slot or on a USB disk (`README.md`, Installation).
  The M.2 support is for a standard NVMe drive. On the developer's console that drive sits behind Sony's PCI proxy
  function: the comments in `firmware/ps5-nvme-msix-preinit.h` and `drivers/ps5nvmsi/ps5nvmsi.c` name a SanDisk
  `15B7:5063` at `0x40:02.5`. The Windows side is `drivers/ps5m2flt` and `drivers/ps5nvmsi`; USB disks are
  `drivers/pswdisk`.
- Nothing in the repository reads, identifies or drives the console's own SSD. No driver in `drivers/` serves it, and
  no code path in `firmware/` names it.
- The console of this project has no M.2 drive and no external disk. The supported routes therefore do not apply.

So installing Windows on a partition of the console's own SSD is not possible with this code today. Whether it can
become possible depends on facts that only the console can show.

## What the Stage 1 log answers

| Question | Where in the log |
|---|---|
| Does the SSD controller appear as a PCI function to the PSWloader firmware, and with what class? | `[PCI inventory]`: `cls=class/subclass/prog-if`. Mass storage is class `01`; NVMe is `01/08/02`. The brief says not to assume NVMe. |
| Does a UEFI driver manage it, and what does it offer? | The `driver="..."` field and the `protocols:` line under each function |
| Is there a block device of about 825 GB? | `[Storage]`: one `disk N:` line per whole disk, with `size_mb`, `block` and `path` |
| If there is one, what is on its first sectors? | The `lba0` and `lba1` fingerprint lines: random-looking (encrypted) data gives `distinct` of about 220 in a 512-byte sector and close to 256 in a 4096-byte one; a partition table or boot sector gives far fewer. `first8` shows a format signature if there is one |
| Does the firmware recognise a partition table on it? | `[Partitions on disks not behind USB]`: scheme, type, start and size of each partition |
| Can the firmware mount a filesystem on it (the first condition of architecture B)? | `[Volumes]`: lines with `usb=0` |
| Did anything try to write? | `disk write refused`, `nvme command refused`, `variable write refused` lines |

The `m2-layout` lines check PSWloader's own M.2 layout. They are expected to find nothing on the console's own SSD.

## The three architectures of the brief

**A. Dedicated partition.** Windows in a region of the SSD separate from GameOS. The brief allows this only with a
verifiable and safe method to reserve that region without harming the original filesystem. It needs all of these:
the SSD readable and writable from the firmware and from Windows (a controller interface and a Windows driver); the GameOS
partition layout known; and a region proven to be unused by GameOS, with GameOS not taking it back. None of the three is
known today.

**B. VHDX file in the PS5 user space.** Windows boots from a file kept in GameOS storage. It needs GameOS's filesystem
to be readable and writable from the firmware and from Windows after GameOS has handed over. The brief says not to assume
that GameOS still provides filesystem services then. The repository has no reader for GameOS's filesystem.

**C. Virtual storage device.** A block device that shows Windows only its own space. This is a way to present A or B,
not a way around them: it needs the same access to the SSD and the same knowledge of the free region.

## From the log to the next step

| What the log shows | What it means | Next step |
|---|---|---|
| No PCI function that can be the SSD controller, and no disk near 825 GB | The SSD cannot be reached from this firmware | Stop the write features, as the brief says for Stage 2, and document the block: no usable interface. |
| A function that can be the controller, but no UEFI driver and no disk | Reachable only through an undocumented controller | Stop: a driver would need registers and commands that are not documented, and the brief forbids inventing them. |
| A disk near 825 GB, and its first sectors look random | The firmware can read the raw device, but the data is encrypted or in an unknown format | No free region can be proven, so A and C cannot start. Continue read-only only: what the firmware can learn without writing. |
| A disk near 825 GB with a recognisable partition table | A layout to study | A read-only study of that table and of how GameOS uses it. No write until the layout is understood and you authorise it explicitly. |

## What will not be done

In line with section 7 of the brief, without verified data and without your explicit authorisation, no partition will be
created, resized or formatted on the console's own SSD, and no raw write will be sent to it. Every build of this branch
denies writes to every disk except the marked USB stick.
