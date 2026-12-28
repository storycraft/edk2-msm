/** @file
  Hands the device tree of the board to Linux, as the UEFI configuration table for it. Boot loaders and
  the kernel find it there, so no "devicetree" line is needed. Such a line still wins.

  The ACPI tables stay: Windows does not look at the device tree, and Linux prefers it to ACPI
  (kernel option "acpi=force" for the other way round).

  The file is DeviceTree/tf2.dtb. Its clocks and pins need drivers that the kernel does not have by itself.
**/
#include <PiDxe.h>
#include <Guid/Fdt.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DxeServicesLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>

#define FDT_MAGIC  0xd00dfeed

//
// Same as in tf2-abl.fdf.inc
//
STATIC CONST EFI_GUID  mDeviceTreeFile = {
  0x3c9e57d1, 0x84b6, 0x4e0a, { 0xa1, 0x7f, 0x62, 0xd8, 0x05, 0xbc, 0x93, 0x4e }
};

EFI_STATUS
EFIAPI
DeviceTreeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS            Status;
  UINT32                *File;
  UINTN                 Size;
  EFI_PHYSICAL_ADDRESS  Table;

  Status = GetSectionFromAnyFv (&mDeviceTreeFile, EFI_SECTION_RAW, 0, (VOID **)&File, &Size);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  //
  // Magic number and size, both big endian
  //
  if ((Size < 40) || (SwapBytes32 (File[0]) != FDT_MAGIC) || (SwapBytes32 (File[1]) > Size)) {
    FreePool (File);
    return EFI_VOLUME_CORRUPTED;
  }

  //
  // The memory type that ACPI tables have, too: the system may use it again after reading it
  //
  Status = gBS->AllocatePages (AllocateAnyPages, EfiACPIReclaimMemory, EFI_SIZE_TO_PAGES (Size), &Table);
  if (!EFI_ERROR (Status)) {
    CopyMem ((VOID *)(UINTN)Table, File, Size);
    Status = gBS->InstallConfigurationTable (&gFdtTableGuid, (VOID *)(UINTN)Table);
    if (EFI_ERROR (Status)) {
      gBS->FreePages (Table, EFI_SIZE_TO_PAGES (Size));
    }
  }

  FreePool (File);
  return Status;
}
