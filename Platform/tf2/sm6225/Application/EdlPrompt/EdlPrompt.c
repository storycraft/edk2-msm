/** @file
  The only program that we add to the stock XBL. The stock boot manager (QcomBds) starts it in the
  place of QcomChargerApp, after the display is on and before it looks for LinuxLoader.

  It offers EDL for a moment and then loads the abl partition. The stock PILDxe would load ABL long
  before the display is on, and turn the board off if that fails (tools/make_xbl.py takes ABL out
  of its [AUTO] list). This way EDL can be reached with any content of the abl partition.
**/
#include <PiDxe.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/SimpleTextIn.h>
#include <Library/BaseLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#define PROMPT          L"Press vol down to enter EDL"
#define PROMPT_SECONDS  3
#define POLL_MS         20

//
// Protocol of the stock PILDxe. The names of the images are in uefipil.cfg.
//
typedef struct {
  UINT64        Revision;
  EFI_STATUS    (EFIAPI *LoadByName)(
    IN CHAR16  *Name
    );
} PIL_PROTOCOL;

STATIC EFI_GUID  mPilGuid = {
  0x1f4f1da3, 0x4d8d, 0x4894, { 0xba, 0x2a, 0x13, 0xd3, 0x20, 0x7f, 0x97, 0x39 }
};

//
// LinuxLoader, stock or ours. The stock boot manager starts it from the volume 046fae99.
//
STATIC EFI_GUID  mLoaderFile = {
  0xf536d559, 0x459f, 0x48fa, { 0x8b, 0xbc, 0x43, 0xb5, 0x54, 0xec, 0xae, 0x8d }
};

/**
  Read all waiting keys of all input devices, whether or not they are part of the console.
**/
STATIC
BOOLEAN
VolumeDownPressed (
  VOID
  )
{
  EFI_HANDLE                      *Handles;
  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *Input;
  EFI_INPUT_KEY                   Key;
  UINTN                           Count;
  UINTN                           Index;
  UINTN                           Keys;
  BOOLEAN                         Pressed;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleTextInProtocolGuid, NULL, &Count, &Handles))) {
    return FALSE;
  }

  Pressed = FALSE;
  for (Index = 0; Index < Count; Index++) {
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleTextInProtocolGuid, (VOID **)&Input))) {
      continue;
    }

    for (Keys = 0; (Keys < 32) && !EFI_ERROR (Input->ReadKeyStroke (Input, &Key)); Keys++) {
      if (Key.ScanCode == SCAN_DOWN) {
        Pressed = TRUE;
      }
    }
  }

  FreePool (Handles);
  return Pressed;
}

STATIC
VOID
EnterEdl (
  VOID
  )
{
  Print (L"\r\nRebooting to EDL\r\n");
  //
  // The stock ResetRuntimeDxe expects just this string as reset data.
  //
  gRT->ResetSystem (EfiResetPlatformSpecific, EFI_SUCCESS, sizeof (L"EDL"), L"EDL");
  Print (L"Reboot to EDL failed\r\n");
}

STATIC
BOOLEAN
LoaderPresent (
  VOID
  )
{
  EFI_HANDLE                     *Handles;
  EFI_FIRMWARE_VOLUME2_PROTOCOL  *Volume;
  EFI_FV_FILETYPE                Type;
  EFI_FV_FILE_ATTRIBUTES         Attributes;
  UINT32                         Authentication;
  UINTN                          Count;
  UINTN                          Index;
  UINTN                          Size;
  BOOLEAN                        Found;

  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiFirmwareVolume2ProtocolGuid, NULL, &Count, &Handles))) {
    return FALSE;
  }

  Found = FALSE;
  for (Index = 0; (Index < Count) && !Found; Index++) {
    if (!EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiFirmwareVolume2ProtocolGuid, (VOID **)&Volume))) {
      Found = (BOOLEAN)!EFI_ERROR (Volume->ReadFile (Volume, &mLoaderFile, NULL, &Size, &Type, &Attributes, &Authentication));
    }
  }

  FreePool (Handles);
  return Found;
}

STATIC
EFI_STATUS
LoadAbl (
  VOID
  )
{
  EFI_STATUS    Status;
  PIL_PROTOCOL  *Pil;

  if (LoaderPresent ()) {
    return EFI_SUCCESS;
  }

  Status = gBS->LocateProtocol (&mPilGuid, NULL, (VOID **)&Pil);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = Pil->LoadByName (L"ABL");
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // The volume with LinuxLoader is inside a file of the volume that was loaded. The dispatcher opens it.
  //
  if (!LoaderPresent ()) {
    gDS->Dispatch ();
  }

  return LoaderPresent () ? EFI_SUCCESS : EFI_NOT_FOUND;
}

EFI_STATUS
EFIAPI
EdlPromptMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  UINTN       Time;

  Print (L"\r" PROMPT);
  for (Time = 0; Time < PROMPT_SECONDS * 1000; Time += POLL_MS) {
    if (VolumeDownPressed ()) {
      EnterEdl ();
      break;
    }

    gBS->Stall (POLL_MS * 1000);
  }

  //
  // Take the text off the screen. One space for each letter.
  //
  Print (L"\r%*a\r", (UINTN)(ARRAY_SIZE (PROMPT) - 1), "");

  Status = LoadAbl ();
  if (!EFI_ERROR (Status)) {
    return EFI_SUCCESS;
  }

  gBS->SetWatchdogTimer (0, 0, 0, NULL);
  Print (L"\r\nThe abl partition cannot be started: %r\r\n" PROMPT, Status);
  while (TRUE) {
    if (VolumeDownPressed ()) {
      EnterEdl ();
    }

    gBS->Stall (POLL_MS * 1000);
  }
}
