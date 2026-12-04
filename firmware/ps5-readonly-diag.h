/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * ps5-readonly-diag.h - Stage 1 read-only diagnostic, UEFI side. The decisions are in ps5-readonly-policy.h.
 *
 * Installed by PlatformBootManagerBeforeConsole (Ps5RoInstallVariableGuard, see ps5_boot_manager.py) and used by
 * ps5-readonly-run.h, which Ps5BootPinnedWindows calls first.
 *  - gRT->SetVariable: a refused write returns EFI_SUCCESS and stores nothing. Returning an error would trip the
 *    ASSERT_EFI_ERROR checks of the boot manager (DEBUG build) and could stop the console before the log is written.
 *    Every refused name is counted and the first ones are logged.
 *  - BlockIo and BlockIo2 of every whole disk, USB disks included: WriteBlocks returns EFI_WRITE_PROTECTED. The interface
 *    of the console's own SSD is not known, so "behind USB" is not taken as "not the console's storage".
 *  - The log goes to one volume only: a volume behind USB that holds \PSW\pswloader-upl.bin, the stick of the console
 *    test. The writes of that volume's whole disk are lifted for the log write and denied again right after it.
 *  - NVM Express Pass Thru of every controller: only the commands of ps5-readonly-policy.h pass.
 * Not covered: writes made before PlatformBootManagerBeforeConsole runs (the platform's own DXE drivers), and commands
 * sent through other pass-through protocols (SCSI, ATA, USB). This build sends none.
 */
#ifndef PS5_READONLY_DIAG_H
#define PS5_READONLY_DIAG_H

#include <Protocol/NvmExpressPassthru.h>
#include <Library/PrintLib.h>
#include "ps5-readonly-policy.h"

#define PS5_RO_LOG_BYTES      98304U
#define PS5_RO_LOG_NAME       L"PS5RODIAG.LOG"
#define PS5_RO_MARKER         L"\\PSW\\pswloader-upl.bin"
#define PS5_RO_PT_MAX         4U
#define PS5_RO_DENY_MAX       16U
#define PS5_RO_REFUSE_LINES   32U
#define PS5_RO_PASS_LINES     16U
#define PS5_RO_WAIT_ATTEMPTS  1200U      /* 100 ms each: up to 120 s for the marked USB stick */

STATIC CHAR8  mPs5RoLog[PS5_RO_LOG_BYTES];
STATIC UINTN  mPs5RoLogLen = 0;

/* One CRLF-terminated line of the report. A line that does not fit is cut, never written past the buffer. */
STATIC VOID EFIAPI Ps5RoLine(CONST CHAR8 *Fmt, ...)
{
  VA_LIST Va;
  UINTN Room;
  if (mPs5RoLogLen + 3U >= sizeof(mPs5RoLog)) {
    return;
  }
  Room = sizeof(mPs5RoLog) - mPs5RoLogLen - 2U;   /* keep room for the CRLF */
  VA_START(Va, Fmt);
  mPs5RoLogLen += AsciiVSPrint(mPs5RoLog + mPs5RoLogLen, Room, Fmt, Va);
  VA_END(Va);
  mPs5RoLog[mPs5RoLogLen++] = '\r';
  mPs5RoLog[mPs5RoLogLen++] = '\n';
}

/* ASCII copy of a UEFI name for the log: printable characters as they are, anything else as '?'. */
STATIC CHAR8 *Ps5RoAsciiName(CONST CHAR16 *Name, CHAR8 *Out, UINTN Cap)
{
  UINTN I = 0;
  if (Cap == 0) {
    return Out;
  }
  if (Name != NULL) {
    for (; Name[I] != 0 && I + 1 < Cap; I++) {
      Out[I] = (Name[I] >= 0x20 && Name[I] < 0x7F) ? (CHAR8)Name[I] : '?';
    }
  }
  Out[I] = 0;
  return Out;
}

/* ---- SetVariable guard -------------------------------------------------------------------------------------------- */

STATIC EFI_SET_VARIABLE mPs5RoSetVariableOrig = NULL;
STATIC BOOLEAN          mPs5RoGuardOn = FALSE;
STATIC UINTN            mPs5RoVarRefused = 0;

STATIC EFI_STATUS EFIAPI Ps5RoSetVariable(CHAR16 *VariableName, EFI_GUID *VendorGuid, UINT32 Attributes,
                                          UINTN DataSize, VOID *Data)
{
  if (VariableName != NULL && !Ps5RoSetVariableAllowed(Attributes, DataSize)) {
    CHAR8 Name[40];
    mPs5RoVarRefused++;
    if (mPs5RoVarRefused <= PS5_RO_REFUSE_LINES) {
      Ps5RoLine("variable write refused, nothing stored: %a attr=%08x size=%u",
                Ps5RoAsciiName(VariableName, Name, sizeof(Name)), Attributes, (UINT32)DataSize);
    }
    return EFI_SUCCESS;
  }
  return mPs5RoSetVariableOrig(VariableName, VendorGuid, Attributes, DataSize, Data);
}

/* Called once from PlatformBootManagerBeforeConsole, before any boot option or console variable is written. */
VOID Ps5RoInstallVariableGuard(VOID)
{
  if (mPs5RoGuardOn || gRT == NULL || gRT->SetVariable == NULL) {
    return;
  }
  mPs5RoSetVariableOrig = gRT->SetVariable;
  gRT->SetVariable = Ps5RoSetVariable;
  mPs5RoGuardOn = TRUE;
}

/* ---- write-deny on every whole disk ------------------------------------------------------------------------------- */

typedef struct {
  EFI_BLOCK_IO_PROTOCOL     *Bio;
  EFI_BLOCK_WRITE           OrigWrite;
  EFI_BLOCK_IO2_PROTOCOL    *Bio2;
  EFI_BLOCK_WRITE_EX        OrigWriteEx;
} PS5_RO_DENY_ENTRY;

STATIC PS5_RO_DENY_ENTRY mPs5RoDeny[PS5_RO_DENY_MAX];
STATIC UINTN mPs5RoDenyCount = 0;       /* disks whose original write functions are kept (only these can be lifted) */
STATIC UINTN mPs5RoDenied = 0;          /* whole disks that refuse every write */
STATIC UINTN mPs5RoDenyNoSlot = 0;      /* denied without a kept original: never lifted, so never the log disk */
STATIC UINTN mPs5RoWritesRefused = 0;   /* writes refused by the hooks */

STATIC VOID Ps5RoRefused(UINT64 Lba, UINTN Bytes)
{
  mPs5RoWritesRefused++;
  if (mPs5RoWritesRefused <= PS5_RO_REFUSE_LINES) {
    Ps5RoLine("disk write refused: lba=%Lu bytes=%u", Lba, (UINT32)Bytes);
  }
}

STATIC EFI_STATUS EFIAPI Ps5RoDenyWriteBlocks(EFI_BLOCK_IO_PROTOCOL *This, UINT32 MediaId, EFI_LBA Lba,
                                              UINTN BufferSize, VOID *Buffer)
{
  (VOID)This;
  (VOID)MediaId;
  (VOID)Buffer;
  if (BufferSize == 0) {
    return EFI_SUCCESS;
  }
  Ps5RoRefused((UINT64)Lba, BufferSize);
  return EFI_WRITE_PROTECTED;
}

/* A refused write returns EFI_WRITE_PROTECTED synchronously; the token event is not signalled on an error. */
STATIC EFI_STATUS EFIAPI Ps5RoDenyWriteBlocksEx(EFI_BLOCK_IO2_PROTOCOL *This, UINT32 MediaId, EFI_LBA Lba,
                                                EFI_BLOCK_IO2_TOKEN *Token, UINTN BufferSize, VOID *Buffer)
{
  (VOID)This;
  (VOID)MediaId;
  (VOID)Buffer;
  if (BufferSize == 0) {
    if (Token != NULL && Token->Event != NULL) {
      Token->TransactionStatus = EFI_SUCCESS;
      gBS->SignalEvent(Token->Event);
    }
    return EFI_SUCCESS;
  }
  Ps5RoRefused((UINT64)Lba, BufferSize);
  return EFI_WRITE_PROTECTED;
}

/* Idempotent: a disk that already refuses writes is skipped without a log line. */
STATIC VOID Ps5RoDenyWrites(VOID)
{
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN I;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    return;
  }
  for (I = 0; I < Count; I++) {
    EFI_BLOCK_IO_PROTOCOL *Bio = NULL;
    EFI_BLOCK_IO2_PROTOCOL *Bio2 = NULL;
    BOOLEAN Partition = FALSE;
    if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&Bio)) || Bio == NULL) {
      continue;
    }
    if (Bio->Media != NULL && Bio->Media->LogicalPartition) {
      Partition = TRUE;
    }
    if (!Ps5RoDenyDisk(Partition) || Bio->WriteBlocks == Ps5RoDenyWriteBlocks) {
      continue;
    }
    if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiBlockIo2ProtocolGuid, (VOID **)&Bio2))) {
      Bio2 = NULL;
    }
    if (mPs5RoDenyCount < PS5_RO_DENY_MAX) {
      mPs5RoDeny[mPs5RoDenyCount].Bio = Bio;
      mPs5RoDeny[mPs5RoDenyCount].OrigWrite = Bio->WriteBlocks;
      mPs5RoDeny[mPs5RoDenyCount].Bio2 = Bio2;
      mPs5RoDeny[mPs5RoDenyCount].OrigWriteEx = (Bio2 != NULL) ? Bio2->WriteBlocksEx : NULL;
      mPs5RoDenyCount++;
    } else {
      mPs5RoDenyNoSlot++;
    }
    Bio->WriteBlocks = Ps5RoDenyWriteBlocks;
    if (Bio2 != NULL) {
      Bio2->WriteBlocksEx = Ps5RoDenyWriteBlocksEx;
    }
    mPs5RoDenied++;
    Ps5RoLine("write-deny: whole disk %u (usb=%u) refuses every write", (UINT32)I, (UINT32)Ps5M2BehindUsb(Handles[I]));
  }
  FreePool(Handles);
}

STATIC PS5_RO_DENY_ENTRY *Ps5RoDenyEntry(EFI_BLOCK_IO_PROTOCOL *Bio)
{
  UINTN I;
  for (I = 0; I < mPs5RoDenyCount; I++) {
    if (mPs5RoDeny[I].Bio == Bio) {
      return &mPs5RoDeny[I];
    }
  }
  return NULL;
}

/* Lift (TRUE) or restore (FALSE) the write-deny of one disk. Only the log disk is ever lifted, and only for the write. */
STATIC VOID Ps5RoLift(PS5_RO_DENY_ENTRY *E, BOOLEAN Lift)
{
  E->Bio->WriteBlocks = Lift ? E->OrigWrite : Ps5RoDenyWriteBlocks;
  if (E->Bio2 != NULL) {
    E->Bio2->WriteBlocksEx = Lift ? E->OrigWriteEx : Ps5RoDenyWriteBlocksEx;
  }
}

/* ---- NVM Express Pass Thru filter --------------------------------------------------------------------------------- */

typedef struct {
  EFI_NVM_EXPRESS_PASS_THRU_PROTOCOL    *Proto;
  EFI_NVM_EXPRESS_PASS_THRU_PASSTHRU    Orig;
} PS5_RO_PT_ENTRY;

STATIC PS5_RO_PT_ENTRY mPs5RoPt[PS5_RO_PT_MAX];
STATIC UINTN           mPs5RoPtCount = 0;
STATIC UINTN           mPs5RoPtAllowed = 0;
STATIC UINTN           mPs5RoPtRefused = 0;
STATIC EFI_GUID        mPs5RoNvmePassThruGuid = {0x52c78312,0x8edc,0x4233,{0x98,0xf2,0x1a,0x1a,0xa5,0xe3,0x88,0xa5}};

STATIC EFI_STATUS EFIAPI Ps5RoPassThru(EFI_NVM_EXPRESS_PASS_THRU_PROTOCOL *This, UINT32 NamespaceId,
                                       EFI_NVM_EXPRESS_PASS_THRU_COMMAND_PACKET *Packet, EFI_EVENT Event)
{
  UINTN I;
  for (I = 0; I < mPs5RoPtCount; I++) {
    if (mPs5RoPt[I].Proto == This) {
      break;
    }
  }
  if (I == mPs5RoPtCount) {
    return EFI_ACCESS_DENIED;   /* not a controller this run filtered */
  }
  if (Packet == NULL || Packet->NvmeCmd == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  if (!Ps5RoNvmeAllowed((UINT8)Packet->NvmeCmd->Cdw0.Opcode, Packet->QueueType)) {
    mPs5RoPtRefused++;
    if (mPs5RoPtRefused <= PS5_RO_REFUSE_LINES) {
      Ps5RoLine("nvme command refused: opcode %02x queue %u nsid %u", (UINT32)Packet->NvmeCmd->Cdw0.Opcode,
                (UINT32)Packet->QueueType, NamespaceId);
    }
    return EFI_ACCESS_DENIED;
  }
  mPs5RoPtAllowed++;
  if (mPs5RoPtAllowed <= PS5_RO_PASS_LINES) {
    Ps5RoLine("nvme command passed: opcode %02x queue %u nsid %u", (UINT32)Packet->NvmeCmd->Cdw0.Opcode,
              (UINT32)Packet->QueueType, NamespaceId);
  }
  return mPs5RoPt[I].Orig(This, NamespaceId, Packet, Event);
}

/* Idempotent: a controller already filtered is skipped. Every controller is filtered, USB or not. */
STATIC VOID Ps5RoNvmeFilterInstall(VOID)
{
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN I;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &mPs5RoNvmePassThruGuid, NULL, &Count, &Handles))) {
    return;
  }
  for (I = 0; I < Count; I++) {
    EFI_NVM_EXPRESS_PASS_THRU_PROTOCOL *Pt = NULL;
    if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &mPs5RoNvmePassThruGuid, (VOID **)&Pt)) || Pt == NULL) {
      continue;
    }
    if (Pt->PassThru == Ps5RoPassThru) {
      continue;
    }
    if (mPs5RoPtCount >= PS5_RO_PT_MAX) {
      Ps5RoLine("nvme filter: no slot for controller %u, not filtered", (UINT32)I);
      continue;
    }
    mPs5RoPt[mPs5RoPtCount].Proto = Pt;
    mPs5RoPt[mPs5RoPtCount].Orig = Pt->PassThru;
    mPs5RoPtCount++;
    Pt->PassThru = Ps5RoPassThru;
    Ps5RoLine("nvme filter: controller %u (usb=%u), identify and reads only", (UINT32)I,
              (UINT32)Ps5M2BehindUsb(Handles[I]));
  }
  FreePool(Handles);
}

/* ---- USB log -------------------------------------------------------------------------------------------------------- */

STATIC UINTN mPs5RoMarkerVolumes = 0;   /* volumes with the marker found by the last attempt */

/* Writes \PSWloader\logs\PS5RODIAG.LOG under Root, replacing an older copy. Only the report buffer is written. */
STATIC EFI_STATUS Ps5RoWriteLogIn(EFI_FILE_PROTOCOL *Root)
{
  EFI_FILE_PROTOCOL *Dir1 = NULL;
  EFI_FILE_PROTOCOL *Dir2 = NULL;
  EFI_FILE_PROTOCOL *Old = NULL;
  EFI_FILE_PROTOCOL *File = NULL;
  EFI_STATUS S;
  UINTN W;
  EFI_STATUS F;
  S = Root->Open(Root, &Dir1, L"PSWloader", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE,
                 EFI_FILE_DIRECTORY);
  if (EFI_ERROR(S)) {
    return S;
  }
  S = Dir1->Open(Dir1, &Dir2, L"logs", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE,
                 EFI_FILE_DIRECTORY);
  Dir1->Close(Dir1);
  if (EFI_ERROR(S)) {
    return S;
  }
  if (!EFI_ERROR(Dir2->Open(Dir2, &Old, PS5_RO_LOG_NAME, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0))) {
    Old->Delete(Old);   /* Delete also closes the handle */
  }
  S = Dir2->Open(Dir2, &File, PS5_RO_LOG_NAME, EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0);
  if (!EFI_ERROR(S)) {
    W = mPs5RoLogLen;
    S = File->Write(File, &W, (VOID *)mPs5RoLog);
    if (!EFI_ERROR(S) && W != mPs5RoLogLen) {
      S = EFI_DEVICE_ERROR;
    }
    F = File->Flush(File);
    if (!EFI_ERROR(S)) {
      S = F;
    }
    File->Close(File);
  }
  Dir2->Close(Dir2);
  return S;
}

STATIC BOOLEAN Ps5RoHasMarker(EFI_FILE_PROTOCOL *Root)
{
  EFI_FILE_PROTOCOL *F = NULL;
  if (EFI_ERROR(Root->Open(Root, &F, PS5_RO_MARKER, EFI_FILE_MODE_READ, 0)) || F == NULL) {
    return FALSE;
  }
  F->Close(F);
  return TRUE;
}

/* TRUE when the device path of Disk is the start of the device path of Volume (the volume lies on that disk). */
STATIC BOOLEAN Ps5RoOnDisk(EFI_HANDLE Disk, EFI_HANDLE Volume)
{
  EFI_DEVICE_PATH_PROTOCOL *Dp = NULL;
  EFI_DEVICE_PATH_PROTOCOL *Vp = NULL;
  UINTN Dn;
  UINTN Vn;
  if (EFI_ERROR(gBS->HandleProtocol(Disk, &gEfiDevicePathProtocolGuid, (VOID **)&Dp)) || Dp == NULL ||
      EFI_ERROR(gBS->HandleProtocol(Volume, &gEfiDevicePathProtocolGuid, (VOID **)&Vp)) || Vp == NULL) {
    return FALSE;
  }
  Dn = GetDevicePathSize(Dp);
  Vn = GetDevicePathSize(Vp);
  if (Dn < END_DEVICE_PATH_LENGTH || Vn < Dn) {
    return FALSE;
  }
  return (BOOLEAN)(CompareMem(Dp, Vp, Dn - END_DEVICE_PATH_LENGTH) == 0);
}

/* The whole disk a volume lies on: the whole-disk BlockIo whose device path starts the volume's (longest match). */
STATIC EFI_BLOCK_IO_PROTOCOL *Ps5RoVolumeDisk(EFI_HANDLE Volume)
{
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN I;
  UINTN Best = 0;
  EFI_BLOCK_IO_PROTOCOL *Found = NULL;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles))) {
    return NULL;
  }
  for (I = 0; I < Count; I++) {
    EFI_BLOCK_IO_PROTOCOL *Bio = NULL;
    EFI_DEVICE_PATH_PROTOCOL *Dp = NULL;
    if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiBlockIoProtocolGuid, (VOID **)&Bio)) || Bio == NULL ||
        Bio->Media == NULL || Bio->Media->LogicalPartition || !Ps5RoOnDisk(Handles[I], Volume)) {
      continue;
    }
    if (!EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiDevicePathProtocolGuid, (VOID **)&Dp)) && Dp != NULL &&
        GetDevicePathSize(Dp) > Best) {
      Best = GetDevicePathSize(Dp);
      Found = Bio;
    }
  }
  FreePool(Handles);
  return Found;
}

/* One attempt: the first USB volume with the marker takes the log. Every disk is denied first, so a disk that appeared
 * since the last pass is covered too; then only the log volume's disk is lifted, for the write, and denied again. */
STATIC EFI_STATUS Ps5RoTryUsbLog(VOID)
{
  EFI_HANDLE *Handles = NULL;
  UINTN Count = 0;
  UINTN I;
  EFI_STATUS Last = EFI_NOT_FOUND;
  Ps5RoDenyWrites();
  mPs5RoMarkerVolumes = 0;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &Count, &Handles))) {
    return EFI_NOT_FOUND;
  }
  for (I = 0; I < Count; I++) {
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Sfs = NULL;
    EFI_FILE_PROTOCOL *Root = NULL;
    EFI_BLOCK_IO_PROTOCOL *Disk;
    PS5_RO_DENY_ENTRY *E;
    BOOLEAN Usb = Ps5M2BehindUsb(Handles[I]);
    EFI_STATUS S;
    if (!Usb) {
      continue;
    }
    if (EFI_ERROR(gBS->HandleProtocol(Handles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Sfs)) || Sfs == NULL) {
      continue;
    }
    if (EFI_ERROR(Sfs->OpenVolume(Sfs, &Root)) || Root == NULL) {
      continue;
    }
    if (!Ps5RoLogTargetOk(Usb, Ps5RoHasMarker(Root))) {
      Root->Close(Root);
      continue;
    }
    mPs5RoMarkerVolumes++;
    Disk = Ps5RoVolumeDisk(Handles[I]);
    E = (Disk != NULL) ? Ps5RoDenyEntry(Disk) : NULL;
    if (E == NULL) {
      Root->Close(Root);
      Ps5RoLine("log target: volume %u holds the marker, but its disk cannot be lifted; not written", (UINT32)I);
      Last = EFI_ACCESS_DENIED;
      continue;
    }
    Ps5RoLine("log target: volume %u (USB, holds \\PSW\\pswloader-upl.bin)", (UINT32)I);
    Ps5RoLift(E, TRUE);
    S = Ps5RoWriteLogIn(Root);
    Root->Close(Root);
    Ps5RoLift(E, FALSE);
    if (!EFI_ERROR(S)) {
      FreePool(Handles);
      return EFI_SUCCESS;
    }
    Last = S;
  }
  FreePool(Handles);
  return Last;
}

#endif /* PS5_READONLY_DIAG_H */
