/** @file
  Adds the RAM that is missing in the EFI memory list.

  XBL makes the list from a fixed table (uefiplat.cfg) and the RAM table of the early boot stage.
  It adds RAM only outside of the fixed table, so holes stay between the entries. Android does not
  see them: its boot loader passes the RAM table on. Linux and Windows take the EFI list.

  None of the areas touches one that the device tree reserves. Android does not get them this way:
  its boot loader puts the kernel into the first one without asking.
**/
#include <PiDxe.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include "MissingMemory.h"

typedef struct {
  UINT64    Base;
  UINT64    Length;
} RAM_AREA;

STATIC CONST RAM_AREA  mAreas[] = {
  { 0x40000000, 0x05700000 },   // in the list, but reserved: Android's kernel is loaded there
  { 0x48000000, 0x02B00000 },   // from the protected memory of the compute processor to the modem
  { 0x57500000, 0x04B00000 },   // up to the screen memory
  { 0x5D000000, 0x02800000 }    // up to the firmware
};

STATIC BOOLEAN  mAdded[ARRAY_SIZE (mAreas)];

//
// Qualcomm's protocol for the RAM table
//
typedef struct _RAM_PARTITION_PROTOCOL RAM_PARTITION_PROTOCOL;
struct _RAM_PARTITION_PROTOCOL {
  UINT64        Revision;
  VOID          *GetVersion;
  VOID          *GetHighestBankBit;
  EFI_STATUS    (EFIAPI *GetRamPartitions)(
    IN RAM_PARTITION_PROTOCOL  *This,
    OUT RAM_AREA               *Table,
    IN OUT UINT32              *Count
    );
  VOID          *GetMinPasrSize;
};

STATIC EFI_GUID  mRamPartitionProtocolGuid = {
  0x5172ffb5, 0x4253, 0x7d51, { 0xc6, 0x41, 0xa7, 0x01, 0xf9, 0x73, 0x10, 0x3c }
};

/**
  The entries of the RAM table may be split, but one of them never ends inside of an area.
**/
STATIC
BOOLEAN
IsRam (
  IN CONST RAM_AREA  *Table,
  IN UINT32          Count,
  IN CONST RAM_AREA  *Area
  )
{
  UINT32  Index;

  for (Index = 0; Index < Count; Index++) {
    if ((Table[Index].Base <= Area->Base) &&
        (Area->Base + Area->Length <= Table[Index].Base + Table[Index].Length))
    {
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
EFI_STATUS
AddArea (
  IN CONST RAM_AREA  *Area,
  IN UINT64          Capabilities
  )
{
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR  Space;
  EFI_PHYSICAL_ADDRESS             Address;
  EFI_STATUS                       Status;

  Status = gDS->GetMemorySpaceDescriptor (Area->Base, &Space);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if ((Space.BaseAddress > Area->Base) ||
      (Space.BaseAddress + Space.Length < Area->Base + Area->Length))
  {
    return EFI_UNSUPPORTED;
  }

  if (Space.GcdMemoryType == EfiGcdMemoryTypeSystemMemory) {
    //
    // Reserved. XBL maps it without the right to run programs, but the kernel may be put there.
    //
    Status = gDS->SetMemorySpaceAttributes (Area->Base, Area->Length, EFI_MEMORY_WB);
    if (!EFI_ERROR (Status)) {
      Status = gBS->FreePages (Area->Base, EFI_SIZE_TO_PAGES (Area->Length));
    }

    return Status;
  }

  if (Space.GcdMemoryType != EfiGcdMemoryTypeNonExistent) {
    return EFI_UNSUPPORTED;
  }

  Status = gDS->AddMemorySpace (EfiGcdMemoryTypeSystemMemory, Area->Base, Area->Length, Capabilities);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gDS->SetMemorySpaceAttributes (Area->Base, Area->Length, EFI_MEMORY_WB);
  if (EFI_ERROR (Status)) {
    //
    // In the list, but not mapped: nobody may get it.
    //
    Address = Area->Base;
    gBS->AllocatePages (AllocateAddress, EfiReservedMemoryType, EFI_SIZE_TO_PAGES (Area->Length), &Address);
  }

  return Status;
}

VOID
MissingMemoryAdd (
  VOID
  )
{
  RAM_PARTITION_PROTOCOL           *Ram;
  RAM_AREA                         Table[32];
  UINT32                           Count;
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR  Normal;
  UINTN                            Index;

  Count = ARRAY_SIZE (Table);
  if (EFI_ERROR (gBS->LocateProtocol (&mRamPartitionProtocolGuid, NULL, (VOID **)&Ram)) ||
      EFI_ERROR (Ram->GetRamPartitions (Ram, Table, &Count)) ||
      (Count > ARRAY_SIZE (Table)))
  {
    return;
  }

  //
  // The new areas get the same abilities as the large area that is always in the list.
  //
  if (EFI_ERROR (gDS->GetMemorySpaceDescriptor (0x80000000, &Normal)) ||
      (Normal.GcdMemoryType != EfiGcdMemoryTypeSystemMemory) ||
      ((Normal.Capabilities & EFI_MEMORY_WB) == 0))
  {
    return;
  }

  for (Index = 0; Index < ARRAY_SIZE (mAreas); Index++) {
    if (!mAdded[Index] && IsRam (Table, Count, &mAreas[Index])) {
      mAdded[Index] = !EFI_ERROR (AddArea (&mAreas[Index], Normal.Capabilities));
    }
  }
}

VOID
MissingMemoryTakeBack (
  VOID
  )
{
  EFI_PHYSICAL_ADDRESS  Address;
  UINTN                 Index;

  for (Index = 0; Index < ARRAY_SIZE (mAreas); Index++) {
    if (mAdded[Index]) {
      Address = mAreas[Index].Base;
      if (!EFI_ERROR (
             gBS->AllocatePages (
                    AllocateAddress,
                    EfiReservedMemoryType,
                    EFI_SIZE_TO_PAGES (mAreas[Index].Length),
                    &Address
                    )
             ))
      {
        mAdded[Index] = FALSE;
      }
    }
  }
}
