/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * ps5-readonly-run.h - Stage 1 read-only diagnostic, the run. It uses Ps5DiskModel from Ps5BootWindows.c, which comes
 * before this header in that file (the simulation in firmware/tests/uefi-sim supplies a stand-in).
 *
 * Order: the write-deny hooks and the NVMe filter (before any read), the PCI inventory with the UEFI driver and the
 * protocols of every function, the storage inventory (reads only), the USB log, power off. Ps5BootPinnedWindows calls
 * Ps5RoRun first; it does not return.
 * Reads per whole disk not behind USB: LBA 0 and LBA 1 for a fingerprint (block sizes up to 4096 bytes); on 512-byte
 * disks also the nested table at LBA 65536 (34 sectors) and the backup header at LAST_LBA. That nested table is
 * PSWloader's layout for drives in the M.2 slot ("m2-layout" lines); it says nothing about the format of the console's
 * own SSD. Nothing else is read from a disk.
 */
#include <Protocol/PciIo.h>
#include <Protocol/ComponentName2.h>
#include <Protocol/PartitionInfo.h>
#include <Guid/FileSystemInfo.h>

/* The loader reads the revision from this marker, in the clear (pswloader patch, psw_fw_rev). The release marker
 * mPs5FwRevMarker in Ps5BootWindows.c is compiled only with the native-setup build, so this build defines its own. */
__attribute__((used)) STATIC CONST CHAR8 mPs5RoFwRevMarker[] = "PSWFWREV:" PS5_FW_RELEASE;

STATIC CHAR8 mPs5RoLangEn[] = "en";
STATIC CHAR8 mPs5RoLangEnUs[] = "en-US";
STATIC UINTN mPs5RoPciStorage = 0;          /* PCI functions of class 01 (mass storage) */
STATIC UINTN mPs5RoPciStorageDriven = 0;    /* ... of them with a UEFI driver bound */
STATIC UINTN mPs5RoWholeDisks = 0;
STATIC UINTN mPs5RoWholeDisksUsb = 0;
STATIC UINTN mPs5RoPartitions = 0;            /* partitions found on disks not behind USB */
STATIC UINTN mPs5RoVolumeCount = 0;           /* filesystems the firmware mounted, USB or not */

/* Every protocol installed on a handle, as GUIDs (the names are looked up offline in the EDK2 tree). */
STATIC VOID Ps5RoProtocols(EFI_HANDLE Handle)
{
  EFI_GUID **Guids = NULL;
  UINTN N = 0;
  UINTN I;
  UINTN At;
  CHAR8 Line[640];
  if (EFI_ERROR(gBS->ProtocolsPerHandle(Handle, &Guids, &N)) || Guids == NULL) {
    return;
  }
  At = AsciiSPrint(Line, sizeof(Line), "    protocols:");
  for (I = 0; I < N && At + 40U < sizeof(Line); I++) {
    At += AsciiSPrint(Line + At, sizeof(Line) - At, " %g", Guids[I]);
  }
  Ps5RoLine("%a", Line);
  FreePool(Guids);
}

/* The name of the UEFI driver that manages a PCI function ("none" when no driver has it open BY_DRIVER). */
STATIC VOID Ps5RoDriverName(EFI_HANDLE Controller, CHAR8 *Out, UINTN Cap)
{
  EFI_OPEN_PROTOCOL_INFORMATION_ENTRY *Info = NULL;
  UINTN N = 0;
  UINTN I;
  AsciiSPrint(Out, Cap, "none");
  if (EFI_ERROR(gBS->OpenProtocolInformation(Controller, &gEfiPciIoProtocolGuid, &Info, &N)) || Info == NULL) {
    return;
  }
  for (I = 0; I < N; I++) {
    EFI_COMPONENT_NAME2_PROTOCOL *Cn = NULL;
    CHAR16 *Name = NULL;
    if ((Info[I].Attributes & EFI_OPEN_PROTOCOL_BY_DRIVER) == 0) {
      continue;
    }
    AsciiSPrint(Out, Cap, "unnamed");
    if (EFI_ERROR(gBS->HandleProtocol(Info[I].AgentHandle, &gEfiComponentName2ProtocolGuid, (VOID **)&Cn)) || Cn == NULL) {
      break;
    }
    if (EFI_ERROR(Cn->GetDriverName(Cn, mPs5RoLangEn, &Name)) && EFI_ERROR(Cn->GetDriverName(Cn, mPs5RoLangEnUs, &Name))) {
      break;
    }
    if (Name != NULL) {
      Ps5RoAsciiName(Name, Out, Cap);
    }
    break;
  }
  FreePool(Info);
}

/* PCI functions: location, vendor and device, subsystem, revision, class/subclass/prog-if, the UEFI driver that manages
 * it, and the protocols on its handle. Configuration reads only. */
STATIC VOID Ps5RoPciInventory(VOID)
{
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN I;
  Ps5RoLine("[PCI inventory]");
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiPciIoProtocolGuid, NULL, &Count, &Handles))) {
    return;
  }
  for (I = 0; I < Count && mPs5RoLogLen + 900U < sizeof(mPs5RoLog); I++) {
    EFI_PCI_IO_PROTOCOL *Io = NULL;
    UINTN Seg = 0;
    UINTN Bus = 0;
    UINTN Dev = 0;
    UINTN Func = 0;
    UINT32 Id = 0;
    UINT32 RevCls = 0;
    UINT32 Sub = 0;
    CHAR8 Driver[48];
    if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiPciIoProtocolGuid, (VOID **)&Io)) || Io == NULL) {
      continue;
    }
    if (EFI_ERROR(Io->GetLocation(Io, &Seg, &Bus, &Dev, &Func))) {
      continue;
    }
    if (EFI_ERROR(Io->Pci.Read(Io, EfiPciIoWidthUint32, 0x00, 1, &Id))) {
      continue;
    }
    (VOID)Io->Pci.Read(Io, EfiPciIoWidthUint32, 0x08, 1, &RevCls);
    (VOID)Io->Pci.Read(Io, EfiPciIoWidthUint32, 0x2C, 1, &Sub);
    Ps5RoDriverName(Handles[I], Driver, sizeof(Driver));
    if (((RevCls >> 24) & 0xFFU) == 0x01U) {
      mPs5RoPciStorage++;
      if (AsciiStrCmp(Driver, "none") != 0) {
        mPs5RoPciStorageDriven++;
      }
    }
    Ps5RoLine("  %02x:%02x.%x %04x:%04x sub=%04x:%04x rev=%02x cls=%02x/%02x/%02x driver=\"%a\"", (UINT32)Bus,
              (UINT32)Dev, (UINT32)Func, Id & 0xFFFFU, Id >> 16, Sub & 0xFFFFU, Sub >> 16, RevCls & 0xFFU,
              (RevCls >> 24) & 0xFFU, (RevCls >> 16) & 0xFFU, (RevCls >> 8) & 0xFFU, Driver);
    Ps5RoProtocols(Handles[I]);
  }
  FreePool(Handles);
}

STATIC CONST CHAR8 *Ps5RoPlanName(enum ps5_m2_plan Plan)
{
  if (Plan == PS5_M2_PLAN_OVERLAY) {
    return "overlay";
  }
  if (Plan == PS5_M2_PLAN_WRITE_DENY) {
    return "write-deny";
  }
  return "passthrough";
}

STATIC BOOLEAN Ps5RoIsZero(CONST UINT8 *P, UINTN N)
{
  UINTN I;
  for (I = 0; I < N; I++) {
    if (P[I] != 0) {
      return FALSE;
    }
  }
  return TRUE;
}

/* Kinds of the nodes on the way to a handle (PCI location, bus type). Serial numbers and namespace IDs are not written. */
STATIC VOID Ps5RoPathKinds(EFI_HANDLE Handle, CHAR8 *Out, UINTN Cap)
{
  EFI_DEVICE_PATH_PROTOCOL *Dp = NULL;
  UINTN At = 0;
  UINTN Nodes = 0;
  Out[0] = 0;
  if (EFI_ERROR(gBS->HandleProtocol(Handle, &gEfiDevicePathProtocolGuid, (VOID **)&Dp)) || Dp == NULL) {
    return;
  }
  while (!IsDevicePathEnd(Dp) && Nodes < 32U && At + 32U < Cap) {
    CONST CHAR8 *Tag = NULL;
    Nodes++;
    if (DevicePathType(Dp) == HARDWARE_DEVICE_PATH && DevicePathSubType(Dp) == HW_PCI_DP) {
      PCI_DEVICE_PATH *P = (PCI_DEVICE_PATH *)Dp;
      At += AsciiSPrint(Out + At, Cap - At, "/PCI(%02x.%x)", (UINT32)P->Device, (UINT32)P->Function);
    } else if (DevicePathType(Dp) == MESSAGING_DEVICE_PATH) {
      switch (DevicePathSubType(Dp)) {
        case MSG_NVME_NAMESPACE_DP: Tag = "/NVMe-namespace"; break;
        case MSG_USB_DP:            Tag = "/USB"; break;
        case MSG_USB_CLASS_DP:      Tag = "/USB-class"; break;
        case MSG_USB_WWID_DP:       Tag = "/USB-wwid"; break;
        case MSG_SATA_DP:           Tag = "/SATA"; break;
        case MSG_SCSI_DP:           Tag = "/SCSI"; break;
        default:                    Tag = "/messaging"; break;
      }
    } else if (DevicePathType(Dp) == MEDIA_DEVICE_PATH) {
      Tag = (DevicePathSubType(Dp) == MEDIA_HARDDRIVE_DP) ? "/partition" : "/media";
    } else if (DevicePathType(Dp) == ACPI_DEVICE_PATH) {
      Tag = "/acpi";
    } else {
      Tag = "/other";
    }
    if (Tag != NULL) {
      At += AsciiSPrint(Out + At, Cap - At, "%a", Tag);
    }
    Dp = NextDevicePathNode(Dp);
  }
}

/* One line per whole disk: bus, flags, geometry, model (Identify or Inquiry, no serial number), path kinds; then the
 * protocols on its handle. */
STATIC VOID Ps5RoDiskLine(UINTN Index, EFI_HANDLE Handle, EFI_BLOCK_IO_PROTOCOL *Bio)
{
  EFI_BLOCK_IO_MEDIA *M = Bio->Media;
  CHAR8 Model[48];
  CHAR8 Path[160];
  BOOLEAN Usb = Ps5M2BehindUsb(Handle);
  UINT64 Blocks = (UINT64)M->LastBlock + 1ULL;
  Model[0] = 0;
  if (M->MediaPresent) {
    Ps5DiskModel(Handle, Model, sizeof(Model));
  }
  Ps5RoPathKinds(Handle, Path, sizeof(Path));
  Ps5RoLine("disk %u: usb=%u removable=%u present=%u readonly=%u block=%u blocks=%Lu size_mb=%Lu model=\"%a\" path=%a",
            (UINT32)Index, (UINT32)Usb, (UINT32)M->RemovableMedia, (UINT32)M->MediaPresent, (UINT32)M->ReadOnly,
            (UINT32)M->BlockSize, Blocks, (Blocks * (UINT64)M->BlockSize) >> 20, Model, Path);
  Ps5RoProtocols(Handle);
}

/* LBA 0 and LBA 1 of a disk on the internal bus: how many bytes are not zero, how many different byte values there are
 * (random-looking data: about 220 in a 512-byte sector, close to 256 in a 4096-byte one), and the first 8 bytes (a
 * format signature, if there is one). */
STATIC VOID Ps5RoFingerprint(UINTN Index, EFI_BLOCK_IO_PROTOCOL *Bio)
{
  STATIC UINT8 Sec[4096];
  STATIC BOOLEAN Seen[256];
  EFI_BLOCK_IO_MEDIA *M = Bio->Media;
  UINT64 Lba;
  if (M->BlockSize == 0 || M->BlockSize > sizeof(Sec)) {
    Ps5RoLine("disk %u: block size %u, no fingerprint", (UINT32)Index, (UINT32)M->BlockSize);
    return;
  }
  for (Lba = 0; Lba < 2ULL && Lba <= (UINT64)M->LastBlock; Lba++) {
    UINTN I;
    UINTN NonZero = 0;
    UINTN Distinct = 0;
    if (EFI_ERROR(Bio->ReadBlocks(Bio, M->MediaId, Lba, M->BlockSize, Sec))) {
      Ps5RoLine("disk %u: lba%Lu read failed", (UINT32)Index, Lba);
      continue;
    }
    ZeroMem(Seen, sizeof(Seen));
    for (I = 0; I < M->BlockSize; I++) {
      if (Sec[I] != 0) {
        NonZero++;
      }
      if (!Seen[Sec[I]]) {
        Seen[Sec[I]] = TRUE;
        Distinct++;
      }
    }
    Ps5RoLine("disk %u: lba%Lu nonzero=%u distinct=%u first8=%02x%02x%02x%02x%02x%02x%02x%02x", (UINT32)Index, Lba,
              (UINT32)NonZero, (UINT32)Distinct, (UINT32)Sec[0], (UINT32)Sec[1], (UINT32)Sec[2], (UINT32)Sec[3],
              (UINT32)Sec[4], (UINT32)Sec[5], (UINT32)Sec[6], (UINT32)Sec[7]);
  }
}

/* PSWloader's M.2 layout check on a 512-byte disk on the internal bus (ps5-m2-overlay.h). */
STATIC VOID Ps5RoNestedDisk(UINTN Index, EFI_BLOCK_IO_PROTOCOL *Bio)
{
  STATIC UINT8 Lba0[PS5_M2_SECTOR_SIZE];
  STATIC UINT8 Lba1[PS5_M2_SECTOR_SIZE];
  STATIC UINT8 Head[PS5_M2_HEAD_SECTORS * PS5_M2_SECTOR_SIZE];
  STATIC UINT8 Back[PS5_M2_SECTOR_SIZE];
  STATIC PS5_M2_OVERLAY Ov;
  EFI_BLOCK_IO_MEDIA *M = Bio->Media;
  UINT64 Total = (UINT64)M->LastBlock + 1ULL;
  UINT32 Id = M->MediaId;
  BOOLEAN R0;
  BOOLEAN R1;
  BOOLEAN RH;
  BOOLEAN RB;
  enum ps5_m2_plan Plan;
  UINTN E;
  UINTN Shown = 0;

  if (M->BlockSize != PS5_M2_SECTOR_SIZE) {
    Ps5RoLine("disk %u: m2-layout not checked (block size %u)", (UINT32)Index, (UINT32)M->BlockSize);
    return;
  }
  if (Total <= PS5_M2_SONY_HEAD + PS5_M2_SONY_TAIL + PS5_M2_MIN_ALIGN_SECS) {
    Ps5RoLine("disk %u: m2-layout not checked (%Lu sectors, too small)", (UINT32)Index, Total);
    return;
  }
  R0 = !EFI_ERROR(Bio->ReadBlocks(Bio, Id, 0, sizeof(Lba0), Lba0));
  R1 = !EFI_ERROR(Bio->ReadBlocks(Bio, Id, 1, sizeof(Lba1), Lba1));
  RH = !EFI_ERROR(Bio->ReadBlocks(Bio, Id, PS5_M2_SONY_HEAD, sizeof(Head), Head));
  RB = !EFI_ERROR(Bio->ReadBlocks(Bio, Id, Total - 1ULL - PS5_M2_SONY_TAIL, sizeof(Back), Back));
  if (!R0 || !R1 || !RH || !RB) {
    Ps5RoLine("disk %u: m2-layout read failed (lba0=%u lba1=%u nested=%u backup=%u)", (UINT32)Index, (UINT32)R0,
              (UINT32)R1, (UINT32)RH, (UINT32)RB);
    return;
  }
  Plan = Ps5M2PlanDisk(Total, Lba0, Head, Back, &Ov);
  Ps5RoLine("disk %u: m2-layout lba0_55aa=%u lba1_efi=%u nested_55aa=%u nested_efi=%u backup_efi=%u plan=%a",
            (UINT32)Index,
            (UINT32)(Lba0[510] == 0x55 && Lba0[511] == 0xAA),
            (UINT32)Ps5M2IsEfiPartSig(Lba1),
            (UINT32)(Head[510] == 0x55 && Head[511] == 0xAA),
            (UINT32)Ps5M2IsEfiPartSig(Head + PS5_M2_SECTOR_SIZE),
            (UINT32)Ps5M2IsEfiPartSig(Back),
            Ps5RoPlanName(Plan));
  if (Plan == PS5_M2_PLAN_OVERLAY) {
    Ps5RoLine("disk %u: m2-layout valid, %u partition(s), usable %Lu..%Lu", (UINT32)Index,
              (UINT32)Ov.PartitionCount, Ov.FirstUsable, Ov.LastUsable);
  }
  /* Entries: sectors 2..33 of the nested head (LBA 65538..65569), 128 bytes each, absolute LBAs. */
  for (E = 0; E < PS5_M2_GPT_ENTRIES && Shown < 64U; E++) {
    CONST UINT8 *P = Head + 2U * PS5_M2_SECTOR_SIZE + E * PS5_M2_GPT_ENTRY_SIZE;
    EFI_GUID Type;
    CHAR8 Name[40];
    UINTN K;
    if (!Ps5M2IsEfiPartSig(Head + PS5_M2_SECTOR_SIZE) || Ps5RoIsZero(P, 16)) {
      continue;
    }
    CopyMem(&Type, P, sizeof(Type));
    for (K = 0; K < 36U; K++) {
      UINT16 C = (UINT16)(P[56 + 2 * K] | (P[57 + 2 * K] << 8));
      if (C == 0) {
        break;
      }
      Name[K] = (C >= 0x20 && C < 0x7F) ? (CHAR8)C : '?';
    }
    Name[K] = 0;
    Ps5RoLine("disk %u: m2-layout entry %u type=%g first=%Lu last=%Lu name=%a", (UINT32)Index, (UINT32)E, &Type,
              Ps5M2R64(P + 32), Ps5M2R64(P + 40), Name);
    Shown++;
  }
}

/* Partitions the firmware's partition driver found on disks not behind USB: number, start and size in blocks, scheme,
 * type and name. The unique partition and disk signatures are not written. */
STATIC VOID Ps5RoPartitions(VOID)
{
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN I;
  Ps5RoLine("[Partitions on disks not behind USB]");
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    return;
  }
  for (I = 0; I < Count && mPs5RoPartitions < 64U; I++) {
    EFI_BLOCK_IO_PROTOCOL *Bio = NULL;
    EFI_DEVICE_PATH_PROTOCOL *Dp = NULL;
    HARDDRIVE_DEVICE_PATH *Hd = NULL;
    EFI_PARTITION_INFO_PROTOCOL *Pi = NULL;
    CHAR16 Wide[37];
    CHAR8 Name[40];
    UINTN Nodes = 0;
    UINT32 Number = 0;
    UINT64 Start = 0;
    UINT64 Size = 0;
    if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&Bio)) || Bio == NULL ||
        Bio->Media == NULL || !Bio->Media->LogicalPartition || Ps5M2BehindUsb(Handles[I])) {
      continue;
    }
    if (!EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiDevicePathProtocolGuid, (VOID **)&Dp)) && Dp != NULL) {
      while (!IsDevicePathEnd(Dp) && Nodes < 32U) {
        Nodes++;
        if (DevicePathType(Dp) == MEDIA_DEVICE_PATH && DevicePathSubType(Dp) == MEDIA_HARDDRIVE_DP) {
          Hd = (HARDDRIVE_DEVICE_PATH *)Dp;
        }
        Dp = NextDevicePathNode(Dp);
      }
    }
    if (Hd != NULL) {
      Number = Hd->PartitionNumber;
      Start = Hd->PartitionStart;
      Size = Hd->PartitionSize;
    }
    if (!EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiPartitionInfoProtocolGuid, (VOID **)&Pi)) && Pi != NULL &&
        Pi->Type == PARTITION_TYPE_GPT) {
      CopyMem(Wide, Pi->Info.Gpt.PartitionName, sizeof(Pi->Info.Gpt.PartitionName));
      Wide[36] = 0;
      Ps5RoLine("partition %u: number=%u start=%Lu size=%Lu scheme=gpt type=%g name=%a", (UINT32)I, Number, Start,
                Size, &Pi->Info.Gpt.PartitionTypeGUID, Ps5RoAsciiName(Wide, Name, sizeof(Name)));
    } else if (Pi != NULL && Pi->Type == PARTITION_TYPE_MBR) {
      Ps5RoLine("partition %u: number=%u start=%Lu size=%Lu scheme=mbr type=%02x", (UINT32)I, Number, Start, Size,
                (UINT32)Pi->Info.Mbr.OSIndicator);
    } else {
      Ps5RoLine("partition %u: number=%u start=%Lu size=%Lu scheme=%a", (UINT32)I, Number, Start, Size,
                Pi != NULL ? "other" : "unknown");
    }
    mPs5RoPartitions++;
  }
  FreePool(Handles);
}

/* Filesystems the firmware mounted (it mounts FAT): bus, the test marker, size and free space. Opening the volume and
 * reading its information are reads. */
STATIC VOID Ps5RoVolumes(VOID)
{
  STATIC UINT8 InfoBuf[512];
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN I;
  Ps5RoLine("[Volumes]");
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles))) {
    return;
  }
  for (I = 0; I < Count && mPs5RoVolumeCount < 32U; I++) {
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Sfs = NULL;
    EFI_FILE_PROTOCOL *Root = NULL;
    EFI_FILE_SYSTEM_INFO *Fsi = (EFI_FILE_SYSTEM_INFO *)InfoBuf;
    UINTN Size = sizeof(InfoBuf);
    CHAR8 Path[160];
    BOOLEAN Usb = Ps5M2BehindUsb(Handles[I]);
    BOOLEAN Marker;
    if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Sfs)) || Sfs == NULL) {
      continue;
    }
    mPs5RoVolumeCount++;
    if (EFI_ERROR(Sfs->OpenVolume(Sfs, &Root)) || Root == NULL) {
      Ps5RoLine("volume %u: usb=%u not readable", (UINT32)I, (UINT32)Usb);
      continue;
    }
    Marker = Ps5RoHasMarker(Root);
    Ps5RoPathKinds(Handles[I], Path, sizeof(Path));
    ZeroMem(InfoBuf, sizeof(InfoBuf));
    if (EFI_ERROR(Root->GetInfo(Root, &gEfiFileSystemInfoGuid, &Size, Fsi))) {
      Ps5RoLine("volume %u: usb=%u marker=%u size unknown path=%a", (UINT32)I, (UINT32)Usb, (UINT32)Marker, Path);
    } else {
      Ps5RoLine("volume %u: usb=%u marker=%u readonly=%u size_mb=%Lu free_mb=%Lu path=%a", (UINT32)I, (UINT32)Usb,
                (UINT32)Marker, (UINT32)Fsi->ReadOnly, Fsi->VolumeSize >> 20, Fsi->FreeSpace >> 20, Path);
    }
    Root->Close(Root);
  }
  FreePool(Handles);
}

STATIC VOID Ps5RoRun(VOID)
{
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN I;
  UINTN Attempt;
  UINTN Mark;
  EFI_STATUS S = EFI_NOT_FOUND;

  mPs5RoLogLen = 0;
  Ps5RoLine("PSW read-only diagnostic (Stage 1), build %a", PS5_FW_RELEASE);
  Ps5RoLine("firmware marker %a", mPs5RoFwRevMarker);
  Ps5RoLine("firmware %s rev %x", gST->FirmwareVendor != NULL ? gST->FirmwareVendor : L"?", gST->FirmwareRevision);
  Ps5RoLine("rules: no write to any disk or the ESP, no UEFI variable kept after power-off; this log goes only to the "
            "USB stick that holds \\PSW\\pswloader-upl.bin");
  Ps5RoLine("variable guard: %a", mPs5RoGuardOn ? "installed before the boot manager" : "NOT installed");

  /* Protection first: nothing below may write, and the hooks are in place before the first read. */
  Ps5RoDenyWrites();
  Ps5RoNvmeFilterInstall();
  Ps5RoPciInventory();

  Ps5RoLine("[Storage]");
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    Ps5RoLine("storage: no BlockIo handles");
  } else {
    for (I = 0; I < Count; I++) {
      EFI_BLOCK_IO_PROTOCOL *Bio = NULL;
      if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&Bio)) || Bio == NULL ||
          Bio->Media == NULL || Bio->Media->LogicalPartition) {
        continue;
      }
      mPs5RoWholeDisks++;
      if (Ps5M2BehindUsb(Handles[I])) {
        mPs5RoWholeDisksUsb++;
      }
      Ps5RoDiskLine(I, Handles[I], Bio);
      if (!Ps5M2BehindUsb(Handles[I]) && Bio->Media->MediaPresent) {
        Ps5RoFingerprint(I, Bio);
        Ps5RoNestedDisk(I, Bio);
      }
    }
    FreePool(Handles);
  }
  Ps5RoPartitions();
  Ps5RoVolumes();
  Ps5RoLine("storage summary: pci mass-storage functions=%u (with a UEFI driver %u), whole disks=%u (behind USB %u, "
            "other %u), partitions on disks not behind USB=%u, volumes=%u", (UINT32)mPs5RoPciStorage,
            (UINT32)mPs5RoPciStorageDriven, (UINT32)mPs5RoWholeDisks, (UINT32)mPs5RoWholeDisksUsb,
            (UINT32)(mPs5RoWholeDisks - mPs5RoWholeDisksUsb), (UINT32)mPs5RoPartitions, (UINT32)mPs5RoVolumeCount);

  /* The USB stick may still be coming up: retry for up to 120 s, connecting drivers and re-checking the hooks every 2 s. */
  for (Attempt = 0; Attempt < PS5_RO_WAIT_ATTEMPTS; Attempt++) {
    Mark = mPs5RoLogLen;
    Ps5RoLine("state: write-deny %u disk(s), %u without a kept original, %u write(s) refused; nvme filter %u "
              "controller(s), %u command(s) passed, %u refused; variable writes refused %u",
              (UINT32)mPs5RoDenied, (UINT32)mPs5RoDenyNoSlot, (UINT32)mPs5RoWritesRefused, (UINT32)mPs5RoPtCount,
              (UINT32)mPs5RoPtAllowed, (UINT32)mPs5RoPtRefused, (UINT32)mPs5RoVarRefused);
    Ps5RoLine("usb log: attempt %u, about %u.%u s", (UINT32)(Attempt + 1), (UINT32)(Attempt / 10),
              (UINT32)(Attempt % 10));
    S = Ps5RoTryUsbLog();
    if (!EFI_ERROR(S)) {
      break;
    }
    mPs5RoLogLen = Mark;   /* the lines of a failed try are dropped; hook lines added below are kept */
    if (Attempt % 20U == 19U) {
      EfiBootManagerConnectAll();
      Ps5RoDenyWrites();
      Ps5RoNvmeFilterInstall();
    }
    gBS->Stall(100000);
  }
  /* Off in every case: after the log, or without one when no marked USB stick took it. Nothing is booted. */
  gRT->ResetSystem(EfiResetShutdown, EFI_SUCCESS, 0, NULL);
  for (;;) {
    gBS->Stall(1000000);
  }
}
