#ifndef ABL_ENTRY_H_
#define ABL_ENTRY_H_

#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DevicePathLib.h>
#include <Library/DxeServicesLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/Bds.h>
#include <Protocol/Cpu.h>
#include <Protocol/LoadedImage.h>

/**
  Find a driver that is already loaded, by the GUID of its file.

  @return Its loaded image, or NULL.
**/
EFI_LOADED_IMAGE_PROTOCOL *
FindLoaded (
  IN CONST EFI_GUID  *File
  );

/**
  Fix the stock drivers that the menu uses, in memory.
**/
VOID
PatchStockDrivers (
  VOID
  );

#endif
