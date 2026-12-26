/** @file
  USB host mode in the menu.
**/
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/UsbIo.h>

#include "UsbMenu.h"

STATIC EFI_GUID  mTf2UsbHostGuid = TF2_USB_HOST_PROTOCOL_GUID;

STATIC
TF2_USB_HOST_PROTOCOL *
UsbMenuDriver (
  VOID
  )
{
  TF2_USB_HOST_PROTOCOL  *Usb;

  return EFI_ERROR (gBS->LocateProtocol (&mTf2UsbHostGuid, NULL, (VOID **)&Usb)) ? NULL : Usb;
}

VOID
UiDropKeys (
  VOID
  )
{
  EFI_INPUT_KEY  Key;

  while (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
  }
}

VOID
UsbMenuMode (
  IN TF2_USB_MODE  Mode
  )
{
  TF2_USB_HOST_PROTOCOL  *Usb;

  Usb = UsbMenuDriver ();
  if (Usb != NULL) {
    Usb->SetMode (Mode);
  }
}

STATIC
CONST CHAR8 *
UsbMenuClass (
  IN UINT8  Class
  )
{
  switch (Class) {
    case 3:
      return "keyboard, mouse";
    case 8:
      return "storage";
    case 9:
      return "hub";
    case 0x0E:
      return "camera";
    case 0xFF:
      return "vendor specific";
    default:
      return "other";
  }
}

/**
  One line for each device: a handle is an interface, so only show the first one.
**/
STATIC
VOID
UsbMenuDevices (
  VOID
  )
{
  EFI_HANDLE                    *Handles;
  EFI_USB_IO_PROTOCOL           *UsbIo;
  EFI_USB_DEVICE_DESCRIPTOR     Device;
  EFI_USB_INTERFACE_DESCRIPTOR  Interface;
  EFI_DEVICE_PATH_PROTOCOL      *Node;
  UINTN                         Count;
  UINTN                         Index;
  UINTN                         Shown;
  UINT8                         Number;

  Shown = 0;
  if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiUsbIoProtocolGuid, NULL, &Count, &Handles))) {
    for (Index = 0; Index < Count; Index++) {
      Node = DevicePathFromHandle (Handles[Index]);
      if ((Node == NULL) ||
          EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiUsbIoProtocolGuid, (VOID **)&UsbIo)) ||
          EFI_ERROR (UsbIo->UsbGetDeviceDescriptor (UsbIo, &Device)) ||
          EFI_ERROR (UsbIo->UsbGetInterfaceDescriptor (UsbIo, &Interface)))
      {
        continue;
      }

      Number = 0;
      for ( ; !IsDevicePathEnd (Node); Node = NextDevicePathNode (Node)) {
        if ((DevicePathType (Node) == MESSAGING_DEVICE_PATH) && (DevicePathSubType (Node) == MSG_USB_DP)) {
          Number = ((USB_DEVICE_PATH *)Node)->InterfaceNumber;
        }
      }

      if (Number != 0) {
        continue;
      }

      Print (L"  Port ");
      for (Node = DevicePathFromHandle (Handles[Index]); !IsDevicePathEnd (Node); Node = NextDevicePathNode (Node)) {
        if ((DevicePathType (Node) == MESSAGING_DEVICE_PATH) && (DevicePathSubType (Node) == MSG_USB_DP)) {
          Print (L"%d.", ((USB_DEVICE_PATH *)Node)->ParentPortNumber + 1);
        }
      }

      Print (L"  %04x:%04x rev %04x  %a\n", Device.IdVendor, Device.IdProduct, Device.BcdDevice, UsbMenuClass (Interface.InterfaceClass));
      Shown++;
    }

    FreePool (Handles);
  }

  if (Shown == 0) {
    Print (L"  None\n");
  }
}

VOID
UsbMenuShow (
  VOID
  )
{
  TF2_USB_HOST_PROTOCOL  *Usb;
  TF2_USB_STATE          State;
  TF2_USB_STATE          Last;
  EFI_INPUT_KEY          Key;
  UINTN                  Devices;
  UINTN                  LastDevices;
  EFI_HANDLE             *Handles;
  UINTN                  Wait;

  Usb = UsbMenuDriver ();
  SetMem (&Last, sizeof (Last), 0xFF);
  ZeroMem (&State, sizeof (State));
  LastDevices = 0;
  gST->ConOut->SetAttribute (gST->ConOut, EFI_LIGHTGRAY | EFI_BACKGROUND_BLACK);
  UiDropKeys ();
  do {
    Devices = 0;
    Handles = NULL;
    if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiUsbIoProtocolGuid, NULL, &Devices, &Handles))) {
      FreePool (Handles);
    }

    if (Usb != NULL) {
      Usb->GetState (&State);
    }

    if ((CompareMem (&State, &Last, sizeof (State)) != 0) || (Devices != LastDevices)) {
      CopyMem (&Last, &State, sizeof (State));
      LastDevices = Devices;
      gST->ConOut->ClearScreen (gST->ConOut);
      if (Usb == NULL) {
        Print (L"USB driver: not found\n");
      } else {
        Print (L"Micro-B port: %a\n", !State.CableKnown ? "not known" : (State.Cable ? "cable connected" : "free"));
        Print (L"USB devices:  %a", State.Host ? "on" : "off");
        if (EFI_ERROR (State.Status)) {
          Print (L" (%r)", State.Status);
        }

        Print (L"\n");
      }

      Print (L"\nConnected:\n");
      UsbMenuDevices ();
      Print (L"\nThe USB devices are off while a cable is in the micro-B port.\nPress a key to go back.\n");
    }

    //
    // Short waits, so that the USB drivers can work in between.
    //
    for (Wait = 0; Wait < 10; Wait++) {
      gBS->Stall (20000);
      if (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
        gST->ConOut->ClearScreen (gST->ConOut);
        return;
      }
    }
  } while (TRUE);
}
