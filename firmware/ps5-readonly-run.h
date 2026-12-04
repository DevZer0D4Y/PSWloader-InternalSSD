/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * ps5-readonly-run.h - Stage 1 read-only diagnostic, the run. Firmware only: it uses Ps5DiskModel and
 * Ps5DiagAppendPciInventory from Ps5BootWindows.c and ps5-diag-uefi.h, which come before this header in that file.
 *
 * Order: write-deny and NVMe filter (before any read), PCI inventory, storage inventory (reads only), the USB log,
 * power off. Ps5BootPinnedWindows calls Ps5RoRun first; it does not return.
 * Reads per whole disk on the internal bus: LBA 0, LBA 1, the nested table at LBA 65536 (34 sectors) and the backup
 * header at LAST_LBA, which is what Ps5M2PlanDisk classifies. Nothing else is read from a disk.
 */

#include <Protocol/PciIo.h>

/* PCI functions: bus location, vendor and device, subsystem, revision and class. Configuration reads only. */
STATIC VOID Ps5RoPciInventory(VOID)
{
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN I;
  Ps5RoLine("[PCI inventory]");
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiPciIoProtocolGuid, NULL, &Count, &Handles))) {
    return;
  }
  for (I = 0; I < Count && mPs5RoLogLen + 160U < sizeof(mPs5RoLog); I++) {
    EFI_PCI_IO_PROTOCOL *Io = NULL;
    UINTN Seg = 0;
    UINTN Bus = 0;
    UINTN Dev = 0;
    UINTN Func = 0;
    UINT32 Id = 0;
    UINT32 RevCls = 0;
    UINT32 Sub = 0;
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
    Ps5RoLine("  %02x:%02x.%x %04x:%04x sub=%04x:%04x rev=%02x cls=%02x/%02x", (UINT32)Bus, (UINT32)Dev,
              (UINT32)Func, Id & 0xFFFFU, Id >> 16, Sub & 0xFFFFU, Sub >> 16, RevCls & 0xFFU,
              (RevCls >> 24) & 0xFFU, (RevCls >> 16) & 0xFFU);
  }
  FreePool(Handles);
}

/* The loader reads the revision from this marker, in the clear (pswloader patch, psw_fw_rev). The release marker
 * mPs5FwRevMarker in Ps5BootWindows.c is compiled only with the native-setup build, so this build defines its own. */
__attribute__((used)) STATIC CONST CHAR8 mPs5RoFwRevMarker[] = "PSWFWREV:" PS5_FW_RELEASE;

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
    } else {
      Tag = "/other";
    }
    if (Tag != NULL) {
      At += AsciiSPrint(Out + At, Cap - At, "%a", Tag);
    }
    Dp = NextDevicePathNode(Dp);
  }
}

/* One line per whole disk: bus, flags, geometry, model (Identify or Inquiry, no serial number), path kinds. */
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
}

/* Reads and classification of a whole disk on the internal bus (the GameOS layout of ps5-m2-overlay.h). */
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
    Ps5RoLine("disk %u: block size %u, layout not read", (UINT32)Index, (UINT32)M->BlockSize);
    return;
  }
  if (Total <= PS5_M2_SONY_HEAD + PS5_M2_SONY_TAIL + PS5_M2_MIN_ALIGN_SECS) {
    Ps5RoLine("disk %u: %Lu sectors, too small for the nested layout", (UINT32)Index, Total);
    return;
  }
  R0 = !EFI_ERROR(Bio->ReadBlocks(Bio, Id, 0, sizeof(Lba0), Lba0));
  R1 = !EFI_ERROR(Bio->ReadBlocks(Bio, Id, 1, sizeof(Lba1), Lba1));
  RH = !EFI_ERROR(Bio->ReadBlocks(Bio, Id, PS5_M2_SONY_HEAD, sizeof(Head), Head));
  RB = !EFI_ERROR(Bio->ReadBlocks(Bio, Id, Total - 1ULL - PS5_M2_SONY_TAIL, sizeof(Back), Back));
  if (!R0 || !R1 || !RH || !RB) {
    Ps5RoLine("disk %u: read failed (lba0=%u lba1=%u nested=%u backup=%u)", (UINT32)Index, (UINT32)R0, (UINT32)R1,
              (UINT32)RH, (UINT32)RB);
    return;
  }
  Plan = Ps5M2PlanDisk(Total, Lba0, Head, Back, &Ov);
  Ps5RoLine("disk %u: lba0_55aa=%u lba1_efi=%u nested_55aa=%u nested_efi=%u backup_efi=%u plan=%a",
            (UINT32)Index,
            (UINT32)(Lba0[510] == 0x55 && Lba0[511] == 0xAA),
            (UINT32)Ps5M2IsEfiPartSig(Lba1),
            (UINT32)(Head[510] == 0x55 && Head[511] == 0xAA),
            (UINT32)Ps5M2IsEfiPartSig(Head + PS5_M2_SECTOR_SIZE),
            (UINT32)Ps5M2IsEfiPartSig(Back),
            Ps5RoPlanName(Plan));
  if (Plan == PS5_M2_PLAN_OVERLAY) {
    Ps5RoLine("disk %u: nested table valid, %u partition(s), usable %Lu..%Lu", (UINT32)Index,
              (UINT32)Ov.PartitionCount, Ov.FirstUsable, Ov.LastUsable);
  }
  /* Entries: sectors 2..33 of the nested head (LBA 65538..65569), 128 bytes each, absolute LBAs. */
  for (E = 0; E < PS5_M2_GPT_ENTRIES && Shown < 64U; E++) {
    CONST UINT8 *P = Head + 2U * PS5_M2_SECTOR_SIZE + E * PS5_M2_GPT_ENTRY_SIZE;
    EFI_GUID Type;
    CHAR8 Name[40];
    UINTN K;
    if (Ps5RoIsZero(P, 16)) {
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
    Ps5RoLine("disk %u: nested entry %u type=%g first=%Lu last=%Lu name=%a", (UINT32)Index, (UINT32)E, &Type,
              Ps5M2R64(P + 32), Ps5M2R64(P + 40), Name);
    Shown++;
  }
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
  /* The loader takes a stick UPL only when its PSWFWREV marker is in the clear and not older (pswloader patch,
   * psw_fw_rev). Using the marker here keeps the linker from dropping it, and the log shows what the image carries. */
  Ps5RoLine("firmware marker %a", mPs5RoFwRevMarker);
  Ps5RoLine("firmware %s rev %x", gST->FirmwareVendor != NULL ? gST->FirmwareVendor : L"?", gST->FirmwareRevision);
  Ps5RoLine("rules: no write to a disk or the ESP, no UEFI variable kept after power-off; this log goes to USB only");

  /* Protection first: nothing below may write, and the hooks are in place before the first read. */
  Ps5RoDenyWrites();
  Ps5RoNvmeFilterInstall();
  Ps5RoPciInventory();

  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    Ps5RoLine("storage: no BlockIo handles");
  } else {
    for (I = 0; I < Count; I++) {
      EFI_BLOCK_IO_PROTOCOL *Bio = NULL;
      if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&Bio)) || Bio == NULL ||
          Bio->Media == NULL || Bio->Media->LogicalPartition) {
        continue;
      }
      Ps5RoDiskLine(I, Handles[I], Bio);
      if (!Ps5M2BehindUsb(Handles[I]) && Bio->Media->MediaPresent) {
        Ps5RoNestedDisk(I, Bio);
      }
    }
    FreePool(Handles);
  }

  /* The USB stick may still be coming up: retry for up to 120 s, connecting drivers and re-checking the hooks every 2 s. */
  for (Attempt = 0; Attempt < PS5_RO_WAIT_ATTEMPTS; Attempt++) {
    Mark = mPs5RoLogLen;
    Ps5RoLine("state: write-deny %u disk(s), %u failed; nvme filter %u controller(s), %u command(s) allowed, %u refused; "
              "variable writes refused %u",
              (UINT32)mPs5RoDenied, (UINT32)mPs5RoDenyFailed, (UINT32)mPs5RoPtCount, (UINT32)mPs5RoPtAllowed,
              (UINT32)mPs5RoPtRefused, (UINT32)mPs5RoVarRefused);
    Ps5RoLine("usb log: attempt %u, about %u.%u s", (UINT32)(Attempt + 1), (UINT32)(Attempt / 10),
              (UINT32)(Attempt % 10));
    S = Ps5RoTryUsbLog();
    if (!EFI_ERROR(S)) {
      break;
    }
    mPs5RoLogLen = Mark;   /* the attempt lines of a failed try are dropped; new hook lines below are kept */
    if (Attempt % 20U == 19U) {
      EfiBootManagerConnectAll();
      Ps5RoDenyWrites();
      Ps5RoNvmeFilterInstall();
    }
    gBS->Stall(100000);
  }
  /* Off in every case: after the log, or without one when no USB volume took it. Nothing is booted. */
  gRT->ResetSystem(EfiResetShutdown, EFI_SUCCESS, 0, NULL);
  for (;;) {
    gBS->Stall(1000000);
  }
}
