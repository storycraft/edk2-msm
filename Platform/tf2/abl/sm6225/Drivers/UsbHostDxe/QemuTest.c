/** @file
  Stand-ins for the parts of the board that QEMU does not have. Only in UsbHostTestDxe,
  which never goes into an image: see tools/emulator/menu.
**/
#include "UsbHostDxe.h"
#include <IndustryStandard/Acpi10.h>
#include <Library/UefiLib.h>
#include <Protocol/ComponentName2.h>
#include <Protocol/DriverBinding.h>
#include <Protocol/LoadedImage.h>

UINTN  gTestUsbBase;

STATIC struct {
  UINTN              Address;
  volatile UINT32    Value;
} mRegisters[64] = {
  { 0x0141A004, BIT31 },                // power on
  { 0x0C600020, 1 },                    // SMMU: one entry
  { 0x0C600800, BIT31 | 0x120 },
  { 0x0C602000, 1 }                     // bank 0: translation on
};

UINTN
TestRegister (
  IN UINTN  Address
  )
{
  UINTN  Index;

  for (Index = 0; mRegisters[Index].Address != Address; Index++) {
    if (mRegisters[Index].Address == 0) {
      mRegisters[Index].Address = Address;
      break;
    }
  }

  return (UINTN)&mRegisters[Index].Value;
}

STATIC
EFI_STATUS
EFIAPI
TestConfigUsb (
  IN STOCK_USB_CONFIG  *This,
  IN UINT32            Mode,
  IN UINT32            Core
  )
{
  //
  // The bank must be translated again when the device mode comes back.
  //
  Print (L"[test: mode %d, smmu %d, hub pin %d]", Mode, MmioRead32 (TestRegister (0x0C602000)), MmioRead32 (TestRegister (0x0050E004)));
  return EFI_SUCCESS;
}

STATIC
UINT32
EFIAPI
TestSpmiRead (
  IN  STOCK_SPMI  *This,
  IN  UINT32      Slave,
  IN  UINT32      Priority,
  IN  UINT32      Address,
  OUT UINT8       *Data,
  IN  UINT32      Size,
  OUT UINT32      *Done
  )
{
  STATIC UINT32  Reads;

  //
  // Four reads a second: the cable is there from second 25 to second 40 of the menu.
  //
  Reads++;
  *Data = (UINT8)(0x80 | (((Reads > 100) && (Reads <= 160)) ? 1 : 0));
  *Done = 1;
  return (Address == 0xC808) ? 0 : 1;
}

STATIC
UINT32
EFIAPI
TestSpmiWrite (
  IN STOCK_SPMI  *This,
  IN UINT32      Slave,
  IN UINT32      Priority,
  IN UINT32      Address,
  IN UINT8       *Data,
  IN UINT32      Size
  )
{
  return 0;
}

STATIC STOCK_USB_CONFIG  mTestUsb  = { STOCK_USB_REVISION, NULL, TestConfigUsb };
STATIC STOCK_SPMI        mTestSpmi = { STOCK_SPMI_REVISION, TestSpmiRead, TestSpmiWrite };

/**
  Retire the USB drivers of QEMU's own firmware, so that the ones of the image are used.
**/
STATIC
VOID
TestRetireDrivers (
  VOID
  )
{
  EFI_HANDLE                    *Handles;
  EFI_LOADED_IMAGE_PROTOCOL     *Own;
  EFI_LOADED_IMAGE_PROTOCOL     *Image;
  EFI_DRIVER_BINDING_PROTOCOL   *Binding;
  EFI_COMPONENT_NAME2_PROTOCOL  *Names;
  CHAR16                        *Name;
  UINTN                         Count;
  UINTN                         Index;

  gBS->HandleProtocol (gImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Own);
  if (EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiDriverBindingProtocolGuid, NULL, &Count, &Handles))) {
    return;
  }

  for (Index = 0; Index < Count; Index++) {
    gBS->HandleProtocol (Handles[Index], &gEfiDriverBindingProtocolGuid, (VOID **)&Binding);
    if (EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiComponentName2ProtocolGuid, (VOID **)&Names)) ||
        EFI_ERROR (Names->GetDriverName (Names, "en", &Name)) || (StrnCmp (Name, L"Usb ", 4) != 0) ||
        EFI_ERROR (gBS->HandleProtocol (Binding->ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image)))
    {
      continue;
    }

    //
    // The drivers of this build have no names (PcdComponentName2Disable), so they stay.
    //
    if (Image->DeviceHandle != Own->DeviceHandle) {
      gBS->UninstallProtocolInterface (Handles[Index], &gEfiDriverBindingProtocolGuid, Binding);
      Print (L"[test: retired: %s]\n", Name);
    }
  }
}

//
// The stock button driver: a reset while the button is down reports the press again.
// The button counts as down for some reads after its key.
//
STATIC EFI_INPUT_READ_KEY  mTestRead;
STATIC EFI_INPUT_RESET     mTestReset;
STATIC EFI_INPUT_KEY       mTestKey;
STATIC UINTN               mTestDown;
STATIC BOOLEAN             mTestAgain;

STATIC
EFI_STATUS
EFIAPI
TestReadKey (
  IN  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  OUT EFI_INPUT_KEY                   *Key
  )
{
  EFI_STATUS  Status;

  if (mTestAgain) {
    mTestAgain = FALSE;
    CopyMem (Key, &mTestKey, sizeof (*Key));
    Print (L"[test: key again]");
    return EFI_SUCCESS;
  }

  Status = mTestRead (This, Key);
  if (!EFI_ERROR (Status)) {
    CopyMem (&mTestKey, Key, sizeof (*Key));
    mTestDown = 10;
  } else if (mTestDown > 0) {
    mTestDown--;
  }

  return Status;
}

STATIC
EFI_STATUS
EFIAPI
TestResetKeys (
  IN EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  IN BOOLEAN                         Extended
  )
{
  mTestAgain = (mTestDown > 0);
  return mTestReset (This, Extended);
}

/**
  Take the xHCI controller of QEMU away from the PCI driver.
**/
EFI_STATUS
TestPrepare (
  VOID
  )
{
  EFI_HANDLE                         *Handles;
  EFI_HANDLE                         Handle;
  EFI_PCI_IO_PROTOCOL                *Pci;
  EFI_ACPI_ADDRESS_SPACE_DESCRIPTOR  *Bar;
  EFI_STATUS                         Status;
  UINTN                              Count;
  UINTN                              Index;
  UINT8                              Class[3];

  Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiPciIoProtocolGuid, NULL, &Count, &Handles);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (Index = 0; Index < Count; Index++) {
    gBS->HandleProtocol (Handles[Index], &gEfiPciIoProtocolGuid, (VOID **)&Pci);
    Pci->Pci.Read (Pci, EfiPciIoWidthUint8, 9, 3, Class);
    if ((Class[0] == 0x30) && (Class[1] == 3) && (Class[2] == 0x0C)) {
      break;
    }
  }

  if (Index == Count) {
    return EFI_NOT_FOUND;
  }

  Status = gBS->OpenProtocol (
                  Handles[Index],
                  &gEfiPciIoProtocolGuid,
                  (VOID **)&Pci,
                  gImageHandle,
                  Handles[Index],
                  EFI_OPEN_PROTOCOL_BY_DRIVER | EFI_OPEN_PROTOCOL_EXCLUSIVE
                  );
  if (!EFI_ERROR (Status)) {
    Status = Pci->GetBarAttributes (Pci, 0, NULL, (VOID **)&Bar);
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }

  TestRetireDrivers ();
  mTestRead                 = gST->ConIn->ReadKeyStroke;
  mTestReset                = gST->ConIn->Reset;
  gST->ConIn->ReadKeyStroke = TestReadKey;
  gST->ConIn->Reset         = TestResetKeys;
  gTestUsbBase = (UINTN)Bar->AddrRangeMin;
  Pci->Attributes (Pci, EfiPciIoAttributeOperationEnable, EFI_PCI_DEVICE_ENABLE, NULL);
  Handle = NULL;
  return gBS->InstallMultipleProtocolInterfaces (&Handle, &mUsbConfigGuid, &mTestUsb, &mSpmiGuid, &mTestSpmi, NULL);
}
