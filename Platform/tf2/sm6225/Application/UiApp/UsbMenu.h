/** @file
  USB host mode in the menu.
**/
#ifndef USB_MENU_H_
#define USB_MENU_H_

#include "../../Include/Tf2UsbHost.h"

/**
  Choose who gets the USB port. Does nothing without the USB driver.
**/
VOID
UsbMenuMode (
  IN TF2_USB_MODE  Mode
  );

/**
  Show the USB port and the connected devices until a key is pressed.
**/
VOID
UsbMenuShow (
  VOID
  );

#endif
