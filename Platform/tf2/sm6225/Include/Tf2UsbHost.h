/** @file
  Switches the USB port of the tf2 board between host and device mode.
**/
#ifndef TF2_USB_HOST_H_
#define TF2_USB_HOST_H_

#define TF2_USB_HOST_PROTOCOL_GUID \
  { 0x5b0a9d6e, 0x7c13, 0x4f0b, { 0x9a, 0x42, 0x1d, 0xe8, 0x33, 0x70, 0xc5, 0x9f } }

typedef enum {
  Tf2UsbIdle,     ///< Nothing is touched. The state until the menu opens.
  Tf2UsbAuto,     ///< Host mode while no cable is in the micro-B port.
  Tf2UsbHost,     ///< Always host mode: for a started operating system.
  Tf2UsbDevice    ///< Never host mode: for fastboot.efi and Android.
} TF2_USB_MODE;

typedef struct {
  BOOLEAN       CableKnown;
  BOOLEAN       Cable;        ///< 5 V on the micro-B port.
  BOOLEAN       Host;         ///< Host mode is on.
  EFI_STATUS    Status;       ///< Result of the last switch.
} TF2_USB_STATE;

typedef struct {
  EFI_STATUS    (EFIAPI *SetMode)(IN TF2_USB_MODE Mode);
  VOID          (EFIAPI *GetState)(OUT TF2_USB_STATE *State);
} TF2_USB_HOST_PROTOCOL;

#endif
