/** @file
  Shared parts of the USB host driver.
**/
#ifndef USB_HOST_DXE_H_
#define USB_HOST_DXE_H_

#include <Uefi.h>
#include <Guid/EventGroup.h>
#include <Guid/GlobalVariable.h>
#include <Protocol/Cpu.h>
#include <Protocol/DevicePath.h>
#include <Protocol/PciIo.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include "../../Include/Tf2UsbHost.h"

//
// Protocol of the stock UsbConfigDxe, revision 0x10004. Only the used call is typed.
// StopController is not used: it frees the device driver, but UsbDeviceDxe keeps a
// pointer to it.
//
typedef struct _STOCK_USB_CONFIG STOCK_USB_CONFIG;
struct _STOCK_USB_CONFIG {
  UINT64        Revision;
  VOID          *GetCoreBaseAddr;
  EFI_STATUS    (EFIAPI *ConfigUsb)(STOCK_USB_CONFIG *This, UINT32 Mode, UINT32 Core);
};

#define STOCK_USB_REVISION  0x10004
#define USB_MODE_HOST       1
#define USB_MODE_DEVICE     4

//
// Protocol of the stock SPMI driver: the bus to the power chip (PM6125).
//
typedef struct _STOCK_SPMI STOCK_SPMI;
struct _STOCK_SPMI {
  UINT64    Revision;
  UINT32    (EFIAPI *Read)(STOCK_SPMI *This, UINT32 Slave, UINT32 Priority, UINT32 Address, UINT8 *Data, UINT32 Size, UINT32 *Done);
  UINT32    (EFIAPI *Write)(STOCK_SPMI *This, UINT32 Slave, UINT32 Priority, UINT32 Address, UINT8 *Data, UINT32 Size);
};

#define STOCK_SPMI_REVISION  0x10001

extern EFI_GUID  mUsbConfigGuid;
extern EFI_GUID  mSpmiGuid;

#ifdef TF2_QEMU_TEST
//
// The emulator has a real xHCI controller, but not the other registers of the board.
//
extern UINTN  gTestUsbBase;
UINTN
TestRegister (
  IN UINTN  Address
  );
EFI_STATUS
TestPrepare (
  VOID
  );
#define USB_BASE     gTestUsbBase
#define USB_GCTL     TestRegister (0x04E0C110)
#define REG(Address) TestRegister (Address)
#else
#define USB_BASE     ((UINTN)0x04E00000)
#define USB_GCTL     (USB_BASE + 0xC110)
#define REG(Address) ((UINTN)(Address))
#endif

/**
  Make the PCI view of the controller, which the xHCI driver of edk2 needs.
**/
EFI_STATUS
UsbPciInit (
  VOID
  );

extern EFI_PCI_IO_PROTOCOL  mUsbPci;

#endif
