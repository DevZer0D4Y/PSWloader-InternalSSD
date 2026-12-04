/* SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
 * RoRunTest.c - runs the whole Stage 1 read-only diagnostic (firmware/ps5-readonly-run.h, Ps5RoRun) under OVMF in QEMU.
 *
 * SIMULATED ENVIRONMENT. Not a PS5 and not the PS5 firmware. The app includes the headers the firmware includes and
 * calls what the firmware calls: Ps5RoInstallVariableGuard (in the firmware: the first statement of
 * PlatformBootManagerBeforeConsole), then Ps5RoRun (the first statement of Ps5BootPinnedWindows). Ps5RoRun writes the log
 * to the marked USB stick and powers the machine off; it does not return.
 * Two firmware functions are not available here and have stand-ins below: Ps5DiskModel (Ps5BootWindows.c; here a fixed
 * name) and EfiBootManagerConnectAll (UefiBootManagerLib; here ConnectController on every handle).
 */

#define PS5_M2_UEFI_BINDING 1
#define PS5_FW_RELEASE "r6.2.4-sim"

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BaseLib.h>
#include <Library/PrintLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/BlockIo2.h>
#include <Protocol/DevicePath.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/NvmExpressPassthru.h>
#include <Guid/FileInfo.h>
/* The overlay install function is not called by this test (the read-only build does not call it either). */
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../../../ps5-m2-overlay.h"
#include "../../../../ps5-readonly-diag.h"

/* Stand-in for Ps5DiskModel (Ps5BootWindows.c): the simulation does not test the model lookup. */
STATIC VOID Ps5DiskModel(EFI_HANDLE Handle, CHAR8 *Out, UINTN Cap)
{
  (VOID)Handle;
  AsciiSPrint(Out, Cap, "sim");
}

/* Stand-in for EfiBootManagerConnectAll (UefiBootManagerLib): connect every controller, recursively. */
STATIC VOID EfiBootManagerConnectAll(VOID)
{
  EFI_HANDLE *H = NULL;
  UINTN N = 0;
  UINTN I;
  if (EFI_ERROR(gBS->LocateHandleBuffer(AllHandles, NULL, NULL, &N, &H))) {
    return;
  }
  for (I = 0; I < N; I++) {
    gBS->ConnectController(H[I], NULL, NULL, TRUE);
  }
  FreePool(H);
}

#include "../../../../ps5-readonly-run.h"

EFI_STATUS EFIAPI UefiMain(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable)
{
  (VOID)ImageHandle;
  (VOID)SystemTable;
  Print(L"RO-RUN start (simulated, not a PS5)\r\n");
  Ps5RoInstallVariableGuard();
  Ps5RoRun();
  return EFI_SUCCESS;
}
