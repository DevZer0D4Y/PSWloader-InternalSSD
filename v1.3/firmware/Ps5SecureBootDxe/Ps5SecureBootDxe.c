/** @file
  Ps5SecureBootDxe (PSWloader v1.3):
  Provides on-demand UEFI Secure Boot enrollment (Microsoft db + PS5 Custom Platform Key CA
  as KEK & self-signed PK) via a BootServices protocol so that:
    - v1.3 targets (ESP with PS5-CKS-2026 .cip) enroll PK/KEK/db -> SetupMode=0, SecureBoot=1
      before launching bootmgfw.efi (Confirm-SecureBootUEFI = True, testsigning OFF).
    - Legacy v1.0.5 / v1.2.x targets (no CKS .cip on ESP) stay in SetupMode=1, SecureBoot=0
      so existing Windows installations continue to boot normally without breaking.
**/
#include <Uefi.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Guid/GlobalVariable.h>
#include <Guid/ImageAuthentication.h>
#include "ps5-sb-keys.h"

STATIC EFI_GUID mPs5SbEnrollProtocolGuid = {
  0x50533553, 0x4231, 0x3330, { 0x50, 0x4b, 0x45, 0x4e, 0x52, 0x4f, 0x4c, 0x4c }
};

STATIC
EFI_STATUS
EFIAPI
Ps5SecureBootEnrollNow (
  VOID
  )
{
  EFI_STATUS  Status;
  EFI_STATUS  StDb;
  EFI_STATUS  StKek;
  EFI_STATUS  StPk;
  UINTN       Size;
  UINT8       SetupMode;
  UINT8       SecureBoot;
  UINT32      AuthAttr;

  Size   = 0;
  Status = gRT->GetVariable (L"PK", &gEfiGlobalVariableGuid, NULL, &Size, NULL);
  if (Status == EFI_BUFFER_TOO_SMALL) {
    SetupMode  = 0xFF;
    SecureBoot = 0xFF;
    Size       = sizeof (SetupMode);
    gRT->GetVariable (L"SetupMode", &gEfiGlobalVariableGuid, NULL, &Size, &SetupMode);
    Size = sizeof (SecureBoot);
    gRT->GetVariable (L"SecureBoot", &gEfiGlobalVariableGuid, NULL, &Size, &SecureBoot);
    DEBUG ((DEBUG_ERROR, "PS5 SecureBoot v1.3: PK already enrolled (SetupMode=%u SecureBoot=%u)\n", SetupMode, SecureBoot));
    return EFI_SUCCESS;
  }

  AuthAttr = EFI_VARIABLE_NON_VOLATILE
             | EFI_VARIABLE_BOOTSERVICE_ACCESS
             | EFI_VARIABLE_RUNTIME_ACCESS
             | EFI_VARIABLE_TIME_BASED_AUTHENTICATED_WRITE_ACCESS;

  StDb = gRT->SetVariable (
                EFI_IMAGE_SECURITY_DATABASE,
                &gEfiImageSecurityDatabaseGuid,
                AuthAttr,
                sizeof (mPs5SbDbAuth),
                (VOID *)mPs5SbDbAuth
                );

  StKek = gRT->SetVariable (
                 EFI_KEY_EXCHANGE_KEY_NAME,
                 &gEfiGlobalVariableGuid,
                 AuthAttr,
                 sizeof (mPs5SbKekAuth),
                 (VOID *)mPs5SbKekAuth
                 );

  StPk = gRT->SetVariable (
                EFI_PLATFORM_KEY_NAME,
                &gEfiGlobalVariableGuid,
                AuthAttr,
                sizeof (mPs5SbPkAuth),
                (VOID *)mPs5SbPkAuth
                );

  SetupMode  = 0xFF;
  SecureBoot = 0xFF;
  Size       = sizeof (SetupMode);
  gRT->GetVariable (L"SetupMode", &gEfiGlobalVariableGuid, NULL, &Size, &SetupMode);
  Size = sizeof (SecureBoot);
  gRT->GetVariable (L"SecureBoot", &gEfiGlobalVariableGuid, NULL, &Size, &SecureBoot);

  DEBUG ((
    DEBUG_ERROR,
    "PS5 SecureBoot v1.3: enroll db=%r kek=%r pk=%r -> SetupMode=%u SecureBoot=%u\n",
    StDb,
    StKek,
    StPk,
    SetupMode,
    SecureBoot
    ));

  return (EFI_ERROR (StPk)) ? StPk : EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
Ps5SecureBootEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  Status = gBS->InstallProtocolInterface (
                  &ImageHandle,
                  &mPs5SbEnrollProtocolGuid,
                  EFI_NATIVE_INTERFACE,
                  (VOID *)Ps5SecureBootEnrollNow
                  );

  DEBUG ((
    DEBUG_ERROR,
    "PS5 SecureBoot v1.3: auto-mode ready (protocol=%r; enrolls PK/KEK/db on v1.3 ESP, legacy OFF for v1.2/v1.0.5)\n",
    Status
    ));

  return EFI_SUCCESS;
}
