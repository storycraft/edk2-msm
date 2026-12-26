/** @file
  USB host mode in the menu.
**/
#ifndef USB_MENU_H_
#define USB_MENU_H_

#include "../../Include/Tf2UsbHost.h"

/**
  Drop the keys pressed so far. ConIn->Reset must not be used right after a key press:
  the stock button driver then forgets that the button is down and reports it again.
**/
VOID
UiDropKeys (
  VOID
  );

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
