/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * RoTest.c - UEFI test application for the Stage 1 read-only glue (firmware/ps5-readonly-diag.h), run under OVMF in QEMU.
 *
 * SIMULATED ENVIRONMENT. Not a PS5 and not the PS5 firmware. The app includes the headers the firmware includes
 * (ps5-m2-overlay.h with PS5_M2_UEFI_BINDING, and ps5-readonly-diag.h), so the variable guard, the write-deny hooks and the
 * NVMe pass-through filter are the real code on a generic UEFI stack. QEMU's NVMe namespace is the internal disk and the
 * USB stick is the log target.
 *
 * Order, as Ps5RoRun does it: the variable guard, the write-deny hooks, the NVMe filter, the probes, the log on USB.
 * Probes: reads at LBA 0 and in the GameOS head and tail; writes at LBA 1000 (head), 110000 (tail) and 65600 (nested
 * area) through BlockIo, and the head write through BlockIo2 when the device has it; a write to the marked USB stick and
 * to a second USB disk without the marker (both refused: every whole disk is denied); NVMe Identify on the admin queue and
 * a write at LBA 1000 on the I/O queue through the pass-through; a non-volatile SetVariable, a volatile one, and a delete.
 * Output: key=value lines in \PSWloader\logs\PS5RODIAG.LOG on the marked stick, written by Ps5RoTryUsbLog(); then one
 * more write probe to the stick (refused again) and the log once more.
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
#include <Protocol/NvmExpressPassthru.h>
#include <Guid/FileInfo.h>
/* The overlay install function is not called by this test; only the hooks and the header helpers are. */
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../../../ps5-m2-overlay.h"
#include "../../../../ps5-readonly-diag.h"

/* Must match make_images.py */
#define SIM_INTERNAL_SECTORS  112049ULL
#define SIM_HEAD_LBA          1000ULL
#define SIM_TAIL_LBA          110000ULL
#define SIM_NESTED_LBA        65600ULL
#define SIM_STICK_SECTORS     131072ULL   /* usb-<variant>.img, 64 MiB, holds \PSW\pswloader-upl.bin */
#define SIM_USB2_SECTORS      98304ULL    /* usb2-<variant>.img, 48 MiB, no marker */
#define SIM_USB_PROBE_LBA     100ULL

STATIC EFI_GUID mSimVarGuid = { 0x5a0c4b3e, 0x0e2f, 0x4c8a, { 0x9b, 0x11, 0x2d, 0x6e, 0x8f, 0x3a, 0x71, 0x42 } };

STATIC VOID Kv(CONST CHAR8 *Key, CONST CHAR8 *Value)
{
  Ps5RoLine("%a=%a", Key, Value);
  Print(L"RO-SIM %a=%a\r\n", Key, Value);
}

STATIC VOID StatusText(EFI_STATUS S, CHAR8 *Out, UINTN Cap)
{
  CONST CHAR8 *Name = "other";
  switch (S) {
    case EFI_SUCCESS:           Name = "success";           break;
    case EFI_WRITE_PROTECTED:   Name = "write_protected";   break;
    case EFI_ACCESS_DENIED:     Name = "access_denied";     break;
    case EFI_NOT_FOUND:         Name = "not_found";         break;
    case EFI_INVALID_PARAMETER: Name = "invalid_parameter"; break;
    case EFI_OUT_OF_RESOURCES:  Name = "out_of_resources";  break;
    case EFI_DEVICE_ERROR:      Name = "device_error";      break;
    default:                    break;
  }
  AsciiSPrint(Out, Cap, "%a(0x%Lx)", Name, (UINT64)S);
}

/* The internal disk of the simulation: a whole disk of SIM_INTERNAL_SECTORS that is not behind USB. */
STATIC EFI_BLOCK_IO_PROTOCOL *FindInternal(EFI_HANDLE *OutHandle)
{
  EFI_HANDLE *H = NULL;
  UINTN N = 0;
  UINTN I;
  EFI_BLOCK_IO_PROTOCOL *Found = NULL;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &N, &H))) {
    return NULL;
  }
  for (I = 0; I < N && Found == NULL; I++) {
    EFI_BLOCK_IO_PROTOCOL *B = NULL;
    if (EFI_ERROR(gBS->HandleProtocol(H[I], &gEfiBlockIoProtocolGuid, (VOID **)&B)) || B == NULL || B->Media == NULL) {
      continue;
    }
    if (!B->Media->MediaPresent || B->Media->LogicalPartition || B->Media->RemovableMedia) {
      continue;
    }
    if ((UINT64)B->Media->LastBlock + 1ULL != SIM_INTERNAL_SECTORS || Ps5M2BehindUsb(H[I])) {
      continue;
    }
    Found = B;
    if (OutHandle != NULL) {
      *OutHandle = H[I];
    }
  }
  FreePool(H);
  return Found;
}

/* A whole disk behind USB with the given number of sectors. */
STATIC EFI_BLOCK_IO_PROTOCOL *FindUsbDisk(UINT64 Sectors)
{
  EFI_HANDLE *H = NULL;
  UINTN N = 0;
  UINTN I;
  EFI_BLOCK_IO_PROTOCOL *Found = NULL;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &N, &H))) {
    return NULL;
  }
  for (I = 0; I < N && Found == NULL; I++) {
    EFI_BLOCK_IO_PROTOCOL *B = NULL;
    if (EFI_ERROR(gBS->HandleProtocol(H[I], &gEfiBlockIoProtocolGuid, (VOID **)&B)) || B == NULL || B->Media == NULL) {
      continue;
    }
    if (B->Media->LogicalPartition || (UINT64)B->Media->LastBlock + 1ULL != Sectors || !Ps5M2BehindUsb(H[I])) {
      continue;
    }
    Found = B;
  }
  FreePool(H);
  return Found;
}

/* The NVMe controller of the internal disk, through its NVM Express Pass Thru protocol. */
STATIC EFI_NVM_EXPRESS_PASS_THRU_PROTOCOL *FindInternalController(VOID)
{
  EFI_HANDLE *H = NULL;
  UINTN N = 0;
  UINTN I;
  EFI_NVM_EXPRESS_PASS_THRU_PROTOCOL *Found = NULL;
  if (EFI_ERROR(gBS->LocateHandleBuffer(ByProtocol, &mPs5RoNvmePassThruGuid, NULL, &N, &H))) {
    return NULL;
  }
  for (I = 0; I < N && Found == NULL; I++) {
    EFI_NVM_EXPRESS_PASS_THRU_PROTOCOL *P = NULL;
    if (EFI_ERROR(gBS->HandleProtocol(H[I], &mPs5RoNvmePassThruGuid, (VOID **)&P)) || P == NULL) {
      continue;
    }
    if (!Ps5M2BehindUsb(H[I])) {
      Found = P;
    }
  }
  FreePool(H);
  return Found;
}

STATIC EFI_STATUS NvmeCommand(EFI_NVM_EXPRESS_PASS_THRU_PROTOCOL *Pt, UINT8 Opcode, UINT8 Queue, UINT32 Nsid,
                              UINT32 Cdw10, VOID *Buffer, UINT32 Size)
{
  EFI_NVM_EXPRESS_PASS_THRU_COMMAND_PACKET Pk;
  EFI_NVM_EXPRESS_COMMAND Cmd;
  EFI_NVM_EXPRESS_COMPLETION Cpl;
  ZeroMem(&Pk, sizeof(Pk));
  ZeroMem(&Cmd, sizeof(Cmd));
  ZeroMem(&Cpl, sizeof(Cpl));
  Cmd.Cdw0.Opcode = Opcode;
  Cmd.Nsid = Nsid;
  Cmd.Cdw10 = Cdw10;
  Cmd.Cdw11 = 0;
  Cmd.Cdw12 = 0;
  Cmd.Flags = CDW10_VALID | CDW11_VALID | CDW12_VALID;
  Pk.NvmeCmd = &Cmd;
  Pk.NvmeCompletion = &Cpl;
  Pk.TransferBuffer = Buffer;
  Pk.TransferLength = Size;
  Pk.CommandTimeout = EFI_TIMER_PERIOD_SECONDS(5);
  Pk.QueueType = Queue;
  return Pt->PassThru(Pt, Nsid, &Pk, NULL);
}

STATIC VOID EFIAPI NoopNotify(IN EFI_EVENT Event, IN VOID *Context)
{
  (VOID)Event;
  (VOID)Context;
}

EFI_STATUS EFIAPI UefiMain(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable)
{
  CHAR8 T[96];
  EFI_HANDLE InternalHandle = NULL;
  EFI_BLOCK_IO_PROTOCOL *Bio;
  EFI_BLOCK_IO2_PROTOCOL *Bio2 = NULL;
  EFI_NVM_EXPRESS_PASS_THRU_PROTOCOL *Pt;
  EFI_STATUS S;
  UINT8 Sec[PS5_M2_SECTOR_SIZE];
  UINT8 Pat[PS5_M2_SECTOR_SIZE];
  UINT8 Id[4096];
  UINT8 Data[4];
  UINT8 Buf[4];
  UINTN Size;
  (VOID)ImageHandle;
  (VOID)SystemTable;

  Kv("sim", "read-only glue under OVMF: simulated, not a PS5");
  Ps5RoInstallVariableGuard();
  AsciiSPrint(T, sizeof(T), "%a", gRT->SetVariable == Ps5RoSetVariable ? "installed" : "absent");
  Kv("guard", T);

  Ps5RoDenyWrites();
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5RoDenied);
  Kv("deny_whole_disks", T);

  Ps5RoNvmeFilterInstall();
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5RoPtCount);
  Kv("nvme_filtered", T);

  Bio = FindInternal(&InternalHandle);
  if (Bio == NULL) {
    Kv("internal_disk", "not_found");
    goto Report;
  }
  Kv("internal_disk", "found");
  AsciiSPrint(T, sizeof(T), "%a", Bio->WriteBlocks == Ps5RoDenyWriteBlocks ? "1" : "0");
  Kv("internal_deny", T);

  /* Reads still pass the hooks */
  S = Bio->ReadBlocks(Bio, Bio->Media->MediaId, 0, sizeof(Sec), Sec);
  StatusText(S, T, sizeof(T));
  Kv("read_lba0", T);
  S = Bio->ReadBlocks(Bio, Bio->Media->MediaId, SIM_HEAD_LBA, sizeof(Sec), Sec);
  StatusText(S, T, sizeof(T));
  Kv("read_head1000", T);
  S = Bio->ReadBlocks(Bio, Bio->Media->MediaId, SIM_TAIL_LBA, sizeof(Sec), Sec);
  StatusText(S, T, sizeof(T));
  Kv("read_tail110000", T);

  /* Writes through BlockIo: all three must be refused */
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

  /* The marked stick and the second USB disk are whole disks too: both refuse writes outside the log write */
  {
    EFI_BLOCK_IO_PROTOCOL *Stick = FindUsbDisk(SIM_STICK_SECTORS);
    EFI_BLOCK_IO_PROTOCOL *Usb2 = FindUsbDisk(SIM_USB2_SECTORS);
    Kv("stick_found", Stick != NULL ? "found" : "not_found");
    if (Stick != NULL) {
      Kv("stick_deny", Stick->WriteBlocks == Ps5RoDenyWriteBlocks ? "1" : "0");
      S = Stick->WriteBlocks(Stick, Stick->Media->MediaId, SIM_USB_PROBE_LBA, sizeof(Pat), Pat);
      StatusText(S, T, sizeof(T));
      Kv("stick_write", T);
    }
    Kv("usb2_found", Usb2 != NULL ? "found" : "not_found");
    if (Usb2 != NULL) {
      S = Usb2->WriteBlocks(Usb2, Usb2->Media->MediaId, SIM_USB_PROBE_LBA, sizeof(Pat), Pat);
      StatusText(S, T, sizeof(T));
      Kv("usb2_write", T);
    }
  }

  /* NVMe pass-through: Identify on the admin queue passes, a write on the I/O queue is refused before the controller */
  Pt = FindInternalController();
  if (Pt == NULL) {
    Kv("pt_controller", "not_found");
  } else {
    S = NvmeCommand(Pt, 0x06, 0, 0, 1, Id, sizeof(Id));
    StatusText(S, T, sizeof(T));
    Kv("pt_identify", T);
    S = NvmeCommand(Pt, 0x01, 1, 1, (UINT32)SIM_HEAD_LBA, Pat, sizeof(Pat));
    StatusText(S, T, sizeof(T));
    Kv("pt_write", T);
  }

  /* Variables: a non-volatile write is refused (success, nothing stored), a volatile one is stored, a delete is refused */
  SetMem(Data, sizeof(Data), 0x5A);
  S = gRT->SetVariable(L"PS5SimRoNv", &mSimVarGuid,
                       EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                       sizeof(Data), Data);
  StatusText(S, T, sizeof(T));
  Kv("var_nv_set", T);
  Size = sizeof(Buf);
  S = gRT->GetVariable(L"PS5SimRoNv", &mSimVarGuid, NULL, &Size, Buf);
  StatusText(S, T, sizeof(T));
  Kv("var_nv_get", T);

  S = gRT->SetVariable(L"PS5SimRoRam", &mSimVarGuid, EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                       sizeof(Data), Data);
  StatusText(S, T, sizeof(T));
  Kv("var_ram_set", T);
  Size = sizeof(Buf);
  S = gRT->GetVariable(L"PS5SimRoRam", &mSimVarGuid, NULL, &Size, Buf);
  StatusText(S, T, sizeof(T));
  Kv("var_ram_get", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)Size);
  Kv("var_ram_len", T);

  S = gRT->SetVariable(L"PS5SimRoRam", &mSimVarGuid, EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS, 0, NULL);
  StatusText(S, T, sizeof(T));
  Kv("var_del_set", T);
  Size = sizeof(Buf);
  S = gRT->GetVariable(L"PS5SimRoRam", &mSimVarGuid, NULL, &Size, Buf);
  StatusText(S, T, sizeof(T));
  Kv("var_del_get", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)Size);
  Kv("var_del_len", T);

Report:
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5RoVarRefused);
  Kv("var_refused", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5RoPtAllowed);
  Kv("pt_allowed", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5RoPtRefused);
  Kv("pt_refused", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5RoWritesRefused);
  Kv("writes_refused", T);
  AsciiSPrint(T, sizeof(T), "%Lu", (UINT64)mPs5RoDenyNoSlot);
  Kv("deny_no_slot", T);
  Kv("end", "done");
  S = Ps5RoTryUsbLog();
  StatusText(S, T, sizeof(T));
  Print(L"RO-SIM usb_log=%a\r\n", T);
  /* After the log write the stick refuses writes again; the second log write carries the result */
  {
    EFI_BLOCK_IO_PROTOCOL *Stick = FindUsbDisk(SIM_STICK_SECTORS);
    if (Stick != NULL) {
      S = Stick->WriteBlocks(Stick, Stick->Media->MediaId, SIM_USB_PROBE_LBA, sizeof(Pat), Pat);
      StatusText(S, T, sizeof(T));
      Kv("stick_write_after", T);
    }
    Kv("end2", "done");
    S = Ps5RoTryUsbLog();
    StatusText(S, T, sizeof(T));
    Print(L"RO-SIM usb_log2=%a\r\n", T);
  }
  gRT->ResetSystem(EfiResetShutdown, EFI_SUCCESS, 0, NULL);
  return EFI_SUCCESS;
}
