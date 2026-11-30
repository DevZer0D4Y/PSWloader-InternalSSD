/** @file
  Ps5Tpm2AcpiDxe (PSWloader v1.3-beta):
  Reserves a 4 KB CRB memory region (< 4 GB), initializes TCG PC Client CRB registers,
  and installs standard ACPI TPM2 (Rev 4, StartMethod=7 CRB) + SSDT (\_SB.TPM0, MSFT0101)
  so Windows 11 native tpm.sys binds to the PS5 Software TPM 2.0 provider (ps5tpm.sys).
**/
#include <Uefi.h>
#include <IndustryStandard/Acpi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/AcpiTable.h>
#include <Guid/GlobalVariable.h>
#include "Ps5Tpm2Ssdt.h"

#pragma pack(1)
typedef struct {
  EFI_ACPI_DESCRIPTION_HEADER  Header;
  UINT16                       PlatformClass;
  UINT16                       Reserved;
  UINT64                       AddressOfControlArea;
  UINT32                       StartMethod;
  UINT8                        StartMethodParameters[12];
  UINT32                       LogAreaMinimumLength;
  UINT64                       LogAreaStartAddress;
} PS5_ACPI_TPM2_TABLE;
#pragma pack()

STATIC
UINT8
AcpiChecksum (
  IN CONST UINT8  *Buf,
  IN UINTN        Len
  )
{
  UINT8  Sum = 0;
  UINTN  I;
  for (I = 0; I < Len; I++) {
    Sum = (UINT8)(Sum + Buf[I]);
  }
  return (UINT8)(0 - Sum);
}

EFI_STATUS
EFIAPI
Ps5Tpm2AcpiEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS               Status;
  EFI_ACPI_TABLE_PROTOCOL  *AcpiTable;
  EFI_PHYSICAL_ADDRESS     CrbBase;
  UINT8                    *Crb;
  UINT8                    Ssdt[sizeof (ps5tpm2_aml_code)];
  PS5_ACPI_TPM2_TABLE      Tpm2;
  UINTN                    TableKey;
  UINTN                    I;
  BOOLEAN                  Patched;
  UINT32                   Base32;

  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&AcpiTable);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "PS5 TPM2: AcpiTableProtocol missing (%r)\n", Status));
    return Status;
  }

  /* Allocate 1 page (4 KB) below 4 GB as EfiReservedMemoryType for CRB Control Area + Buffer */
  CrbBase = 0xFFFFFFFFULL;
  Status  = gBS->AllocatePages (AllocateMaxAddress, EfiReservedMemoryType, 1, &CrbBase);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "PS5 TPM2: AllocatePages failed (%r)\n", Status));
    return Status;
  }

  Crb = (UINT8 *)(UINTN)CrbBase;
  ZeroMem (Crb, 0x1000);

  /* Initialize TCG PC Client CRB register block (Locality 0 granted, ready for tpm.sys + ps5tpm.sys) */
  *(volatile UINT32 *)(Crb + 0x00) = 0x0000008F;               /* LOC_STATE: tpmEstablished|locAssigned|tpmRegValidSts */
  *(volatile UINT32 *)(Crb + 0x08) = 0x00000000;               /* LOC_CTRL */
  *(volatile UINT32 *)(Crb + 0x0C) = 0x00000001;               /* LOC_STS: Granted */
  *(volatile UINT32 *)(Crb + 0x30) = 0x00000001;               /* INTF_ID: CRB, 64-bit, Rev 1 */
  *(volatile UINT32 *)(Crb + 0x34) = 0x00000000;               /* INTF_ID_HI */
  *(volatile UINT32 *)(Crb + 0x40) = 0x00000000;               /* CTRL_REQ */
  *(volatile UINT32 *)(Crb + 0x44) = 0x00000001;               /* CTRL_STS: not-ready until ps5tpm.sys + ps5tpmd.exe connect (zero early-boot wait) */
  *(volatile UINT32 *)(Crb + 0x48) = 0x00000000;               /* CTRL_CANCEL */
  *(volatile UINT32 *)(Crb + 0x4C) = 0x00000000;               /* CTRL_START */
  *(volatile UINT32 *)(Crb + 0x58) = 0x00000F80;               /* CTRL_CMD_SIZE: 3968 bytes */
  *(volatile UINT32 *)(Crb + 0x5C) = (UINT32)(CrbBase + 0x80); /* CTRL_CMD_LADDR */
  *(volatile UINT32 *)(Crb + 0x60) = 0x00000000;               /* CTRL_CMD_HADDR */
  *(volatile UINT32 *)(Crb + 0x64) = 0x00000F80;               /* CTRL_RSP_SIZE: 3968 bytes */
  *(volatile UINT64 *)(Crb + 0x68) = (UINT64)(CrbBase + 0x80); /* CTRL_RSP_ADDR */

  /* Patch placeholder 0xFED40000 in compiled SSDT AML with actual CrbBase */
  CopyMem (Ssdt, ps5tpm2_aml_code, sizeof (ps5tpm2_aml_code));
  Base32  = (UINT32)CrbBase;
  Patched = FALSE;
  for (I = 0; I + 4 <= sizeof (Ssdt); I++) {
    if (Ssdt[I] == 0x00 && Ssdt[I + 1] == 0x00 && Ssdt[I + 2] == 0xD4 && Ssdt[I + 3] == 0xFE) {
      Ssdt[I]     = (UINT8)(Base32 & 0xFF);
      Ssdt[I + 1] = (UINT8)((Base32 >> 8) & 0xFF);
      Ssdt[I + 2] = (UINT8)((Base32 >> 16) & 0xFF);
      Ssdt[I + 3] = (UINT8)((Base32 >> 24) & 0xFF);
      Patched     = TRUE;
      break;
    }
  }
  if (!Patched) {
    DEBUG ((DEBUG_ERROR, "PS5 TPM2: failed to patch CRB base in SSDT AML\n"));
    return EFI_NOT_FOUND;
  }
  Ssdt[9] = 0;
  Ssdt[9] = AcpiChecksum (Ssdt, sizeof (Ssdt));

  /* Allocate 64 KB TCG2 Event Log Area (LASA/LAML) with valid TCG SpecID Event 03 header (SHA-256) */
  EFI_PHYSICAL_ADDRESS  LogBase = 0xFFFFFFFFULL;
  UINT32                LogSize = 0x10000;
  if (!EFI_ERROR (gBS->AllocatePages (AllocateMaxAddress, EfiACPIMemoryNVS, 16, &LogBase))) {
    UINT8  *Log = (UINT8 *)(UINTN)LogBase;
    ZeroMem (Log, LogSize);
    /* TCG_PCClientPCREvent (PCR=0, EV_NO_ACTION=3, Digest=20x0, EventSize=33) + TCG_EfiSpecIdEvent ("Spec ID Event03\0") */
    static CONST UINT8  SpecIdHdr[] = {
      0x00, 0x00, 0x00, 0x00, /* PCRIndex = 0 */
      0x03, 0x00, 0x00, 0x00, /* EventType = EV_NO_ACTION (3) */
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* Digest[20] = 0 */
      0x21, 0x00, 0x00, 0x00, /* EventSize = 33 bytes */
      'S', 'p', 'e', 'c', ' ', 'I', 'D', ' ', 'E', 'v', 'e', 'n', 't', '0', '3', 0x00,
      0x00, 0x00, 0x00, 0x00, /* platformClass = 0 (Client) */
      0x00,                   /* specVersionMinor = 0 */
      0x02,                   /* specVersionMajor = 2 */
      0x00,                   /* specErrata = 0 */
      0x02,                   /* uintnSize = 2 (64-bit) */
      0x01, 0x00, 0x00, 0x00, /* numberOfAlgorithms = 1 */
      0x0B, 0x00,             /* algorithmId = TPM_ALG_SHA256 (0x000B) */
      0x20, 0x00,             /* digestSize = 32 */
      0x00                    /* vendorInfoSize = 0 */
    };
    CopyMem (Log, SpecIdHdr, sizeof (SpecIdHdr));
  } else {
    LogBase = 0;
    LogSize = 0;
  }

  /* Build standard ACPI TPM2 table (Rev 4, StartMethod = 7 CRB + LAML/LASA TCG2 Event Log) */
  ZeroMem (&Tpm2, sizeof (Tpm2));
  Tpm2.Header.Signature       = SIGNATURE_32 ('T', 'P', 'M', '2');
  Tpm2.Header.Length          = sizeof (Tpm2);
  Tpm2.Header.Revision        = 4;
  CopyMem (Tpm2.Header.OemId, "PS5WIN", 6);
  Tpm2.Header.OemTableId      = SIGNATURE_64 ('P', 'S', '5', 'T', 'P', 'M', '2', ' ');
  Tpm2.Header.OemRevision     = 1;
  Tpm2.Header.CreatorId       = SIGNATURE_32 ('P', 'S', '5', ' ');
  Tpm2.Header.CreatorRevision = 1;
  Tpm2.PlatformClass          = 0;
  Tpm2.AddressOfControlArea   = CrbBase + 0x40;
  Tpm2.StartMethod            = 7; /* CRB */
  Tpm2.LogAreaMinimumLength   = LogSize;
  Tpm2.LogAreaStartAddress    = LogBase;
  Tpm2.Header.Checksum        = AcpiChecksum ((UINT8 *)&Tpm2, sizeof (Tpm2));

  TableKey = 0;
  Status   = AcpiTable->InstallAcpiTable (AcpiTable, &Tpm2, sizeof (Tpm2), &TableKey);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "PS5 TPM2: InstallAcpiTable(TPM2) failed (%r)\n", Status));
    return Status;
  }

  TableKey = 0;
  Status   = AcpiTable->InstallAcpiTable (AcpiTable, Ssdt, sizeof (Ssdt), &TableKey);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "PS5 TPM2: InstallAcpiTable(SSDT) failed (%r)\n", Status));
    return Status;
  }

  /* Publish CrbBase as UEFI Runtime Variable so Ps5InfoDxe & ps5tpm.sys can locate it cleanly */
  gRT->SetVariable (
         L"Ps5TpmCrbBase",
         &gEfiGlobalVariableGuid,
         EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
         sizeof (CrbBase),
         &CrbBase
         );

  DEBUG ((DEBUG_ERROR, "PS5 TPM2 v1.3: published ACPI TPM2 + SSDT (CrbBase=0x%Lx, ControlArea=0x%Lx)\n", CrbBase, CrbBase + 0x40));
  return EFI_SUCCESS;
}
