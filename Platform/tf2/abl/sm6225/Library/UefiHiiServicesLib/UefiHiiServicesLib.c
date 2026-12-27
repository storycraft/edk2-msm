/** @file
  The stock HiiDatabase of the XBL stops at an assert when a form is added. The ABL image brings its
  own one, and this library gives it to our drivers and the menu. Everything else in the system
  keeps the stock one.

  An XBL with our menu (v3 to v46) has a fixed HiiDatabase that its menu drivers use. AblEntry does
  not load ours then, and we take the one of the XBL too.

  Some edk2 modules look for the database themselves instead of using this library. gBS is a variable
  of each module, so LocateProtocol can give them ours without a change in their code.
**/
#include <PiDxe.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiHiiServicesLib.h>
#include "../../Include/Tf2Hii.h"

EFI_HII_FONT_PROTOCOL            *gHiiFont          = NULL;
EFI_HII_STRING_PROTOCOL          *gHiiString        = NULL;
EFI_HII_IMAGE_PROTOCOL           *gHiiImage         = NULL;
EFI_HII_DATABASE_PROTOCOL        *gHiiDatabase      = NULL;
EFI_HII_CONFIG_ROUTING_PROTOCOL  *gHiiConfigRouting = NULL;

STATIC EFI_BOOT_SERVICES    mBootServices;
STATIC EFI_LOCATE_PROTOCOL  mLocateProtocol;

STATIC
EFI_STATUS
EFIAPI
LocateOwnHii (
  IN  EFI_GUID  *Protocol,
  IN  VOID      *Registration  OPTIONAL,
  OUT VOID      **Interface
  )
{
  if (CompareGuid (Protocol, &gEfiHiiDatabaseProtocolGuid)) {
    *Interface = gHiiDatabase;
    return EFI_SUCCESS;
  }

  if (CompareGuid (Protocol, &gEfiHiiConfigRoutingProtocolGuid)) {
    *Interface = gHiiConfigRouting;
    return EFI_SUCCESS;
  }

  return mLocateProtocol (Protocol, Registration, Interface);
}

EFI_STATUS
EFIAPI
UefiHiiServicesLibConstructor (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  STATIC EFI_GUID       Guid = PRIVATE_HII_PROTOCOL_GUID;
  PRIVATE_HII_PROTOCOL  *Own;
  EFI_STATUS            Status;

  //
  // The stock console has put its characters into the stock database.
  //
  gBS->LocateProtocol (&gEfiHiiFontProtocolGuid, NULL, (VOID **)&gHiiFont);

  if (!EFI_ERROR (gBS->LocateProtocol (&Guid, NULL, (VOID **)&Own))) {
    gHiiString        = Own->HiiString;
    gHiiDatabase      = Own->HiiDatabase;
    gHiiConfigRouting = Own->ConfigRouting;
    gHiiImage         = Own->HiiImage;

    CopyMem (&mBootServices, gBS, sizeof (mBootServices));
    mLocateProtocol              = gBS->LocateProtocol;
    mBootServices.LocateProtocol = LocateOwnHii;
    gBS                          = &mBootServices;
    return EFI_SUCCESS;
  }

  Status = gBS->LocateProtocol (&gEfiHiiStringProtocolGuid, NULL, (VOID **)&gHiiString);
  ASSERT_EFI_ERROR (Status);
  Status = gBS->LocateProtocol (&gEfiHiiDatabaseProtocolGuid, NULL, (VOID **)&gHiiDatabase);
  ASSERT_EFI_ERROR (Status);
  Status = gBS->LocateProtocol (&gEfiHiiConfigRoutingProtocolGuid, NULL, (VOID **)&gHiiConfigRouting);
  ASSERT_EFI_ERROR (Status);
  gBS->LocateProtocol (&gEfiHiiImageProtocolGuid, NULL, (VOID **)&gHiiImage);
  return EFI_SUCCESS;
}
