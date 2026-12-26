/** @file
  First program of our ABL image. It takes the place of the stock LinuxLoader, which is in the
  same volume under another name.

  First start: load our drivers and start the boot menu (BdsDxe). The
  drivers are in a volume inside a file, otherwise the DXE core would start them on its own long
  before the display is on.

  Next start, by the boot option "Android": start the stock LinuxLoader.
**/
#include "AblEntry.h"
#include "../../Include/Tf2Abl.h"
#include "../../Include/Tf2UsbHost.h"

//
// Files of the image, same GUIDs as in tools/make_abl.py.
//
STATIC CONST EFI_GUID  mStockFile = {
  0xc1d3f0a8, 0x52b7, 0x4e6c, { 0x8f, 0x2a, 0x70, 0x9b, 0x1e, 0xd4, 0x36, 0x5b }
};
STATIC CONST EFI_GUID  mVolumeFile = {
  0xe8a46b12, 0x0d9f, 0x4735, { 0xb6, 0xc8, 0x15, 0xfa, 0x82, 0x3d, 0x60, 0x47 }
};

STATIC CONST EFI_GUID  mBdsFile = {
  0x6d33944a, 0xec75, 0x4855, { 0xa5, 0x4d, 0x80, 0x9c, 0x75, 0x24, 0x1f, 0x6c }
};

//
// AcpiPlatform installs our tables with the help of AcpiTableDxe and then unloads itself.
//
STATIC CONST EFI_GUID  mAcpiPlatformFile = {
  0xcb933912, 0xdf8f, 0x4305, { 0xb1, 0xf9, 0x7b, 0x44, 0xfa, 0x11, 0x39, 0x5c }
};
STATIC CONST EFI_GUID  mAcpiTableFile = {
  0x9622e42c, 0x8e38, 0x4a08, { 0x9e, 0x8f, 0x54, 0xf7, 0x84, 0x65, 0x2f, 0x6b }
};

STATIC CONST EFI_GUID  mHiiDatabaseFile = TF2_HII_DATABASE_FILE_GUID;

STATIC EFI_GUID          mTf2AblGuid     = TF2_ABL_PROTOCOL_GUID;
STATIC EFI_GUID          mTf2UsbHostGuid = TF2_USB_HOST_PROTOCOL_GUID;
STATIC TF2_ABL_PROTOCOL  mAbl;

/**
  Find a driver that is already loaded, by the GUID of its file.

  @return Its loaded image, or NULL.
**/
STATIC
EFI_LOADED_IMAGE_PROTOCOL *
FindLoaded (
  IN CONST EFI_GUID  *File
  )
{
  EFI_HANDLE                 *Handles;
  EFI_LOADED_IMAGE_PROTOCOL  *Image;
  EFI_LOADED_IMAGE_PROTOCOL  *Found;
  EFI_DEVICE_PATH_PROTOCOL   *Path;
  EFI_GUID                   *Name;
  UINTN                      Count;
  UINTN                      Index;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiLoadedImageProtocolGuid, NULL, &Count, &Handles))) {
    return NULL;
  }

  Found = NULL;
  for (Index = 0; (Index < Count) && (Found == NULL); Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiLoadedImageProtocolGuid, (VOID **)&Image))) {
      continue;
    }

    for (Path = Image->FilePath; (Path != NULL) && !IsDevicePathEnd (Path); Path = NextDevicePathNode (Path)) {
      Name = EfiGetNameGuidFromFwVolDevicePathNode ((MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)Path);
      if ((Name != NULL) && CompareGuid (Name, File)) {
        Found = Image;
        break;
      }
    }
  }

  FreePool (Handles);
  return Found;
}

/**
  Tell whether the XBL already did the work of one of our drivers. Never for BdsDxe: ours has to run.
**/
STATIC
BOOLEAN
IsDone (
  IN CONST EFI_GUID  *File
  )
{
  if (CompareGuid (File, &mBdsFile)) {
    return FALSE;
  }

  if (CompareGuid (File, &mHiiDatabaseFile)) {
    //
    // The menu drivers of such an XBL are used, and they are bound to its HiiDatabase.
    //
    return mAbl.MenuXbl;
  }

  return (BOOLEAN)(FindLoaded (CompareGuid (File, &mAcpiPlatformFile) ? &mAcpiTableFile : File) != NULL);
}

/**
  Turn the files that are not needed any more into pad files.
**/
STATIC
VOID
DropLoaded (
  IN EFI_FIRMWARE_VOLUME_HEADER  *Volume
  )
{
  EFI_FFS_FILE_HEADER  *File;
  UINTN                Offset;
  UINTN                Size;

  Offset = Volume->HeaderLength;
  if (Volume->ExtHeaderOffset != 0) {
    Offset = Volume->ExtHeaderOffset;
    Offset = ALIGN_VALUE (Offset + ((EFI_FIRMWARE_VOLUME_EXT_HEADER *)((UINT8 *)Volume + Offset))->ExtHeaderSize, 8);
  }

  for ( ; Offset + sizeof (*File) <= Volume->FvLength; Offset += ALIGN_VALUE (Size, 8)) {
    File = (EFI_FFS_FILE_HEADER *)((UINT8 *)Volume + Offset);
    Size = FFS_FILE_SIZE (File);
    if ((Size < sizeof (*File)) || (Size > Volume->FvLength - Offset)) {
      break;
    }

    if ((File->Type == EFI_FV_FILETYPE_DRIVER) && IsDone (&File->Name)) {
      //
      // The sum of all header bytes has to stay the same.
      //
      File->IntegrityCheck.Checksum.Header += EFI_FV_FILETYPE_DRIVER - EFI_FV_FILETYPE_FFS_PAD;
      File->Type                            = EFI_FV_FILETYPE_FFS_PAD;
    }
  }
}

/**
  Load our drivers.

  @param  Bds  Returns the boot manager of our volume.
**/
STATIC
EFI_STATUS
LoadDrivers (
  OUT EFI_BDS_ARCH_PROTOCOL  **Bds
  )
{
  EFI_STATUS                  Status;
  VOID                        *Section;
  EFI_FIRMWARE_VOLUME_HEADER  *Volume;
  UINTN                       Size;
  EFI_HANDLE                  Handle;
  EFI_HANDLE                  *Old;
  EFI_HANDLE                  *New;
  UINTN                       OldCount;
  UINTN                       NewCount;
  UINTN                       Index;
  UINTN                       Seen;

  Status = GetSectionFromFv (&mVolumeFile, EFI_SECTION_RAW, 0, &Section, &Size);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // The volume stays in use, and it has to be aligned.
  //
  Volume = AllocatePages (EFI_SIZE_TO_PAGES (Size));
  if (Volume == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  CopyMem (Volume, Section, Size);
  FreePool (Section);
  DropLoaded (Volume);

  Old      = NULL;
  OldCount = 0;
  gBS->LocateHandleBuffer (ByProtocol, &gEfiBdsArchProtocolGuid, NULL, &OldCount, &Old);
  Status = gDS->ProcessFirmwareVolume (Volume, Size, &Handle);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gDS->Dispatch ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiBdsArchProtocolGuid, NULL, &NewCount, &New);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = EFI_NOT_STARTED;
  for (Index = 0; Index < NewCount; Index++) {
    for (Seen = 0; (Seen < OldCount) && (Old[Seen] != New[Index]); Seen++) {
    }

    if (Seen == OldCount) {
      Status = gBS->HandleProtocol (New[Index], &gEfiBdsArchProtocolGuid, (VOID **)Bds);
      break;
    }
  }

  return Status;
}

/**
  Start the stock LinuxLoader.
**/
STATIC
EFI_STATUS
StartAndroid (
  IN EFI_HANDLE  ImageHandle
  )
{
  EFI_STATUS                         Status;
  EFI_LOADED_IMAGE_PROTOCOL          *Image;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH  Node;
  EFI_DEVICE_PATH_PROTOCOL           *Path;
  EFI_HANDLE                         Handle;
  TF2_USB_HOST_PROTOCOL              *Usb;
  TF2_USB_STATE                      State;

  //
  // Android gets the USB port the way the stock firmware leaves it. Nothing to do if the menu was
  // never open, the port is untouched then.
  //
  if (!EFI_ERROR (gBS->LocateProtocol (&mTf2UsbHostGuid, NULL, (VOID **)&Usb))) {
    Usb->GetState (&State);
    if (State.Host || State.CableKnown) {
      Usb->SetMode (Tf2UsbDevice);
    }
  }

  Status = gBS->HandleProtocol (ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  EfiInitializeFwVolDevicepathNode (&Node, &mStockFile);
  Path = AppendDevicePathNode (DevicePathFromHandle (Image->DeviceHandle), (EFI_DEVICE_PATH_PROTOCOL *)&Node);
  if (Path == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = gBS->LoadImage (FALSE, ImageHandle, Path, NULL, 0, &Handle);
  FreePool (Path);
  if (!EFI_ERROR (Status)) {
    Status = gBS->StartImage (Handle, NULL, NULL);
  }

  Print (L"[abl] Android boot loader: %r\n", Status);
  return Status;
}

EFI_STATUS
EFIAPI
AblEntryMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS             Status;
  TF2_ABL_PROTOCOL       *Abl;
  EFI_BDS_ARCH_PROTOCOL  *Bds;
  EFI_HANDLE             Handle;

  if (!EFI_ERROR (gBS->LocateProtocol (&mTf2AblGuid, NULL, (VOID **)&Abl))) {
    return StartAndroid (ImageHandle);
  }

  Print (L"\n[abl] Boot menu in the abl partition\n");
  mAbl.MenuXbl = (BOOLEAN)(FindLoaded (&mBdsFile) != NULL);
  Handle       = NULL;
  Status       = gBS->InstallMultipleProtocolInterfaces (&Handle, &mTf2AblGuid, &mAbl, NULL);
  if (!EFI_ERROR (Status)) {
    if (mAbl.MenuXbl) {
      //
      // "Android" of that menu. Its USB driver would take everything we start for Android.
      //
      gRT->SetVariable (L"BootCurrent", &gEfiGlobalVariableGuid, 0, 0, NULL);
    }

    Status = LoadDrivers (&Bds);
  }

  if (!EFI_ERROR (Status)) {
    Bds->Entry (Bds);
  }

  //
  // Without the menu, at least Android has to start.
  //
  Print (L"[abl] No boot menu: %r\n", Status);
  return StartAndroid (ImageHandle);
}
