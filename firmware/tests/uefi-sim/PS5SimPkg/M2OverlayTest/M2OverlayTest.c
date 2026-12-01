/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * M2OverlayTest.c - UEFI test application for firmware/ps5-m2-overlay.h, run under OVMF in QEMU.
 *
 * SIMULATED ENVIRONMENT. This is not a PS5 and not the PS5 firmware. It runs the same header the firmware includes
 * (PS5_M2_UEFI_BINDING), so the install path, the overlay hooks and the fail-safe write-deny hooks are the real code,
 * on a generic UEFI stack with an NVMe namespace (QEMU nvme) as the "internal" disk and a USB stick as the log target.
 *
 * What it does:
 *   1. Ps5InstallM2BlockIoOverlay(), as the boot path calls it.
 *   2. Finds the internal disk (exact size SIM_INTERNAL_SECTORS, not removable, not behind USB) and probes it through
 *      the BlockIo it has after the install: reads at LBA 0, the GameOS head and the GameOS tail; writes into the GameOS
 *      head, the GameOS tail and the nested partition area; the head write again through BlockIo2.
 *   3. Prints key=value lines and writes the same lines to \PSWloader\logs\M2SIM.LOG on the USB volume.
 * The host side (firmware/tests/uefi-sim/check-m2-sim.py) compares the lines and the disk image with the expectation
 * for each variant. Only the probes write to the internal disk.
 */

#define PS5_M2_UEFI_BINDING 1

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/PrintLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/BlockIo2.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/FileInfo.h>
#include "../../../../ps5-m2-overlay.h"

/* Must match firmware/tests/uefi-sim/make-images.py */
#define SIM_INTERNAL_SECTORS  112049ULL
#define SIM_HEAD_LBA          1000ULL
#define SIM_TAIL_LBA          110000ULL
#define SIM_NESTED_LBA        65600ULL

STATIC CHAR8 mLog[4096];
STATIC UINTN mLogLen = 0;

STATIC VOID Kv(CONST CHAR8 *Key, CONST CHAR8 *Value) {
  UINTN N = AsciiSPrint(mLog + mLogLen, sizeof(mLog) - mLogLen, "%a=%a\r\n", Key, Value);
  mLogLen += N;
  Print(L"M2SIM %a=%a\r\n", Key, Value);
}

STATIC VOID StatusText(EFI_STATUS S, CHAR8 *Out, UINTN Cap) {
  CONST CHAR8 *Name = "other";
  switch (S) {
    case EFI_SUCCESS:          Name = "success";          break;
    case EFI_WRITE_PROTECTED:  Name = "write_protected";  break;
    case EFI_NOT_FOUND:        Name = "not_found";        break;
    case EFI_ALREADY_STARTED:  Name = "already_started";  break;
    case EFI_OUT_OF_RESOURCES: Name = "out_of_resources"; break;
    case EFI_NO_MEDIA:         Name = "no_media";         break;
    case EFI_DEVICE_ERROR:     Name = "device_error";     break;
    default:                   break;
  }
  AsciiSPrint(Out, Cap, "%a(0x%Lx)", Name, (UINT64)S);
}

STATIC EFI_BLOCK_IO_PROTOCOL *FindInternal(EFI_HANDLE *OutHandle) {
  EFI_HANDLE *H = NULL;
  UINTN N = 0, I;
  EFI_BLOCK_IO_PROTOCOL *Found = NULL;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &N, &H))) return NULL;
  for (I = 0; I < N && Found == NULL; I++) {
    EFI_BLOCK_IO_PROTOCOL *B = NULL;
    if (EFI_ERROR(gBS->HandleProtocol(H[I], &gEfiBlockIoProtocolGuid, (VOID **)&B)) || B == NULL || B->Media == NULL) continue;
    if (!B->Media->MediaPresent || B->Media->LogicalPartition || B->Media->RemovableMedia) continue;
    if ((UINT64)B->Media->LastBlock + 1ULL != SIM_INTERNAL_SECTORS) continue;
    if (Ps5M2BehindUsb(H[I])) continue;
    Found = B;
    if (OutHandle != NULL) *OutHandle = H[I];
  }
  FreePool(H);
  return Found;
}

STATIC UINTN CountLogicalPartitions(VOID) {
  EFI_HANDLE *H = NULL;
  UINTN N = 0, I, Count = 0;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &N, &H))) return 0;
  for (I = 0; I < N; I++) {
    EFI_BLOCK_IO_PROTOCOL *B = NULL;
    if (!EFI_ERROR(gBS->HandleProtocol(H[I], &gEfiBlockIoProtocolGuid, (VOID **)&B)) && B != NULL && B->Media != NULL &&
        B->Media->LogicalPartition) Count++;
  }
  FreePool(H);
  return Count;
}

STATIC UINTN CountNonZero(CONST UINT8 *P, UINTN N) {
  UINTN C = 0;
  while (N--) if (*P++ != 0) C++;
  return C;
}

STATIC VOID EFIAPI NoopNotify(IN EFI_EVENT Event, IN VOID *Context) {
  (VOID)Event;
  (VOID)Context;
}

STATIC EFI_STATUS CloseAll(EFI_FILE_PROTOCOL *A, EFI_FILE_PROTOCOL *B, EFI_FILE_PROTOCOL *C, EFI_FILE_PROTOCOL *D) {
  if (D != NULL) D->Close(D);
  if (C != NULL) C->Close(C);
  if (B != NULL) B->Close(B);
  if (A != NULL) A->Close(A);
  return EFI_SUCCESS;
}

/* \PSWloader\logs\M2SIM.LOG on the first USB volume. Only USB volumes are used, never the internal disk. */
STATIC EFI_STATUS WriteUsbReport(CONST CHAR8 *Text, UINTN Len) {
  EFI_HANDLE *H = NULL;
  UINTN N = 0, I;
  EFI_STATUS S = EFI_NOT_FOUND;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &N, &H))) return EFI_NOT_FOUND;
  for (I = 0; I < N; I++) {
    EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
    EFI_FILE_PROTOCOL *Root = NULL, *Dir1 = NULL, *Dir2 = NULL, *File = NULL;
    if (!Ps5M2BehindUsb(H[I])) continue;
    if (EFI_ERROR(gBS->HandleProtocol(H[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs))) continue;
    if (EFI_ERROR(Fs->OpenVolume(Fs, &Root))) continue;
    if (EFI_ERROR(Root->Open(Root, &Dir1, L"PSWloader", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, EFI_FILE_DIRECTORY))) { CloseAll(Root, NULL, NULL, NULL); continue; }
    if (EFI_ERROR(Dir1->Open(Dir1, &Dir2, L"logs", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, EFI_FILE_DIRECTORY))) { CloseAll(Root, Dir1, NULL, NULL); continue; }
    if (EFI_ERROR(Dir2->Open(Dir2, &File, L"M2SIM.LOG", EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE, 0))) { CloseAll(Root, Dir1, Dir2, NULL); continue; }
    {
      UINTN W = Len;
      S = File->Write(File, &W, (VOID *)Text);
      if (!EFI_ERROR(S)) S = File->Flush(File);
    }
    CloseAll(Root, Dir1, Dir2, File);
    break;
  }
  FreePool(H);
  return S;
}

EFI_STATUS EFIAPI UefiMain(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable) {
  CHAR8 T[96];
  CHAR8 Line[160];
  EFI_HANDLE InternalHandle = NULL;
  EFI_BLOCK_IO_PROTOCOL *Bio;
  EFI_BLOCK_IO2_PROTOCOL *Bio2 = NULL;
  EFI_STATUS S;
  UINT8 Sec[PS5_M2_SECTOR_SIZE];
  UINT8 Pat[PS5_M2_SECTOR_SIZE];
  (VOID)ImageHandle;
  (VOID)SystemTable;

  Kv("sim", "PS5 M2 overlay under OVMF: simulated, not a PS5");
  S = Ps5InstallM2BlockIoOverlay();
  StatusText(S, T, sizeof(T));
  Kv("install", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5M2DenyCount);
  Kv("deny_hooks", T);

  Bio = FindInternal(&InternalHandle);
  if (Bio == NULL) {
    Kv("internal_disk", "not_found");
    goto Report;
  }
  Kv("internal_disk", "found");
  AsciiSPrint(T, sizeof(T), "%a", Bio->WriteBlocks == Ps5M2WriteBlocks ? "overlay" :
                                  (Bio->WriteBlocks == Ps5M2DenyWriteBlocks ? "deny" : "none"));
  Kv("hook_write", T);
  AsciiSPrint(T, sizeof(T), "%u", (UINT32)mPs5M2Ctx.Overlay.Valid);
  Kv("overlay_valid", T);
  AsciiSPrint(T, sizeof(T), "%u", (UINT32)mPs5M2Ctx.Overlay.PartitionCount);
  Kv("overlay_partitions", T);
  AsciiSPrint(T, sizeof(T), "%u", (UINT32)CountLogicalPartitions());
  Kv("logical_partitions", T);

  /* Reads through the hooked BlockIo: this is what Windows would see */
  S = Bio->ReadBlocks(Bio, Bio->Media->MediaId, 0, sizeof(Sec), Sec);
  StatusText(S, T, sizeof(T));
  Kv("read_lba0", T);
  AsciiSPrint(T, sizeof(T), "%02x%02x", (UINT32)Sec[510], (UINT32)Sec[511]);
  Kv("lba0_sig", T);

  S = Bio->ReadBlocks(Bio, Bio->Media->MediaId, SIM_HEAD_LBA, sizeof(Sec), Sec);
  StatusText(S, T, sizeof(T));
  Kv("read_head1000", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)CountNonZero(Sec, sizeof(Sec)));
  Kv("head1000_nonzero", T);

  S = Bio->ReadBlocks(Bio, Bio->Media->MediaId, SIM_TAIL_LBA, sizeof(Sec), Sec);
  StatusText(S, T, sizeof(T));
  Kv("read_tail110000", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)CountNonZero(Sec, sizeof(Sec)));
  Kv("tail110000_nonzero", T);

  /* Writes through BlockIo. The pattern is 0xA5. */
  SetMem(Pat, sizeof(Pat), 0xA5);
  S = Bio->WriteBlocks(Bio, Bio->Media->MediaId, SIM_HEAD_LBA, sizeof(Pat), Pat);
  StatusText(S, T, sizeof(T));
  Kv("write_head1000", T);
  S = Bio->WriteBlocks(Bio, Bio->Media->MediaId, SIM_TAIL_LBA, sizeof(Pat), Pat);
  StatusText(S, T, sizeof(T));
  Kv("write_tail110000", T);
  S = Bio->WriteBlocks(Bio, Bio->Media->MediaId, SIM_NESTED_LBA, sizeof(Pat), Pat);
  StatusText(S, T, sizeof(T));
  Kv("write_nested65600", T);

  /* The same head write through BlockIo2, when the device has it */
  if (!EFI_ERROR(gBS->HandleProtocol(InternalHandle, &gEfiBlockIo2ProtocolGuid, (VOID **)&Bio2)) && Bio2 != NULL) {
    EFI_BLOCK_IO2_TOKEN Tok;
    EFI_EVENT Ev = NULL;
    UINTN Index = 0;
    ZeroMem(&Tok, sizeof(Tok));
    if (!EFI_ERROR(gBS->CreateEvent(EVT_NOTIFY_WAIT, TPL_CALLBACK, NoopNotify, NULL, &Ev))) {
      Tok.Event = Ev;
      S = Bio2->WriteBlocksEx(Bio2, Bio->Media->MediaId, SIM_HEAD_LBA, &Tok, sizeof(Pat), Pat);
      if (!EFI_ERROR(S)) {
        gBS->WaitForEvent(1, &Ev, &Index);
        S = Tok.TransactionStatus;
      }
      gBS->CloseEvent(Ev);
    } else {
      S = EFI_OUT_OF_RESOURCES;
    }
    StatusText(S, T, sizeof(T));
    Kv("write_head1000_ex", T);
  } else {
    Kv("write_head1000_ex", "no_blockio2");
  }

  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5M2DeniedWrites);
  Kv("deny_hook_refusals", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5M2FirstDeniedLba);
  Kv("first_denied_lba", T);
  AsciiSPrint(Line, sizeof(Line), "%Lu", (UINT64)SIM_INTERNAL_SECTORS);
  Kv("internal_sectors", Line);

Report:
  Kv("end", "done");
  S = WriteUsbReport((CONST CHAR8 *)mLog, mLogLen);
  StatusText(S, T, sizeof(T));
  Print(L"M2SIM usb_report=%a\r\n", T);
  gRT->ResetSystem(EfiResetShutdown, EFI_SUCCESS, 0, NULL);
  return EFI_SUCCESS;
}
