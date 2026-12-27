/** @file
  Linked into the HiiDatabaseDxe of edk2, this lets it run next to the stock HII database: what the
  driver installs goes into one private protocol. gBS is a variable of the driver, so nothing else
  in the system is touched.
**/
#include <PiDxe.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include "../../Include/Tf2Hii.h"

STATIC EFI_GUID              mPrivateHiiGuid = PRIVATE_HII_PROTOCOL_GUID;
STATIC PRIVATE_HII_PROTOCOL  mPrivateHii;
STATIC EFI_BOOT_SERVICES     mBootServices;
STATIC EFI_BOOT_SERVICES     *mBs;

/**
  InstallMultipleProtocolInterfaces for this driver. It calls it for the HII protocols only.
**/
STATIC
EFI_STATUS
EFIAPI
InstallPrivate (
  IN OUT EFI_HANDLE  *Handle,
  ...
  )
{
  VA_LIST   Args;
  EFI_GUID  *Guid;
  VOID      *Interface;
  BOOLEAN   Database;

  Database = FALSE;
  VA_START (Args, Handle);
  while ((Guid = VA_ARG (Args, EFI_GUID *)) != NULL) {
    Interface = VA_ARG (Args, VOID *);
    if (CompareGuid (Guid, &gEfiHiiStringProtocolGuid)) {
      mPrivateHii.HiiString = Interface;
    } else if (CompareGuid (Guid, &gEfiHiiDatabaseProtocolGuid)) {
      mPrivateHii.HiiDatabase = Interface;
      Database                = TRUE;
    } else if (CompareGuid (Guid, &gEfiHiiConfigRoutingProtocolGuid)) {
      mPrivateHii.ConfigRouting = Interface;
    } else if (CompareGuid (Guid, &gEfiHiiImageProtocolGuid)) {
      mPrivateHii.HiiImage = Interface;
    }

    //
    // The others are not needed: the font is the stock one, with the characters of the console.
    //
  }

  VA_END (Args);
  return Database ? mBs->InstallProtocolInterface (Handle, &mPrivateHiiGuid, EFI_NATIVE_INTERFACE, &mPrivateHii) : EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
PrivateHiiDatabaseLibConstructor (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  mBs = gBS;
  CopyMem (&mBootServices, mBs, sizeof (mBootServices));
  mBootServices.InstallMultipleProtocolInterfaces = InstallPrivate;
  gBS = &mBootServices;
  return EFI_SUCCESS;
}
