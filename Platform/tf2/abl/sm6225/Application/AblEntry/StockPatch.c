/** @file
  Fix for a stock driver of the XBL. The XBL images v3 to v46 have it in the file; here it is made
  in memory, so that the XBL can stay stock.
**/
#include "AblEntry.h"

typedef struct {
  EFI_GUID        File;
  CONST CHAR16    *Name;
  UINT32          ImageSize;
  UINT32          Offset;
  UINT32          Size;
  UINT8           Old[16];
  UINT8           New[16];
} STOCK_PATCH;

STATIC CONST STOCK_PATCH  mPatches[] = {
  {
    //
    // gNvDefaultStoreSize 0 -> 1: skip a PcdGetSize() stub that always asserts.
    //
    { 0x348c4d62, 0xbfbd, 0x4882, { 0x9e, 0xce, 0xc8, 0x0b, 0xb1, 0xc4, 0x78, 0x3b } },
    L"HiiDatabase", 0x23000, 0x21400, 8,
    { 0 },
    { 1 }
  }
};

/**
  Ask the CPU whether a write to an address would work.
**/
STATIC
BOOLEAN
Writable (
  IN VOID  *Address
  )
{
  UINT64  Par;
  UINT64  Level;

  __asm__ volatile ("mrs %0, CurrentEL" : "=r" (Level));
  if (Level == (2 << 2)) {
    __asm__ volatile ("at s1e2w, %1\n isb\n mrs %0, par_el1" : "=r" (Par) : "r" (Address));
  } else {
    __asm__ volatile ("at s1e1w, %1\n isb\n mrs %0, par_el1" : "=r" (Par) : "r" (Address));
  }

  return (BOOLEAN)((Par & 1) == 0);
}

STATIC
EFI_STATUS
Apply (
  IN CONST STOCK_PATCH  *Patch
  )
{
  EFI_LOADED_IMAGE_PROTOCOL  *Image;
  EFI_CPU_ARCH_PROTOCOL      *Cpu;
  UINT8                      *Target;
  UINTN                      First;
  UINTN                      Pages;

  Image = FindLoaded (&Patch->File);
  if (Image == NULL) {
    return EFI_NOT_FOUND;
  }

  if (((Patch->ImageSize != 0) && (Image->ImageSize != Patch->ImageSize)) ||
      (Image->ImageSize < Patch->Offset + Patch->Size))
  {
    return EFI_INCOMPATIBLE_VERSION;
  }

  Target = (UINT8 *)Image->ImageBase + Patch->Offset;
  if (CompareMem (Target, Patch->New, Patch->Size) == 0) {
    return EFI_ALREADY_STARTED;
  }

  if (CompareMem (Target, Patch->Old, Patch->Size) != 0) {
    return EFI_INCOMPATIBLE_VERSION;
  }

  if (!Writable (Target)) {
    First = (UINTN)Target & ~(UINTN)EFI_PAGE_MASK;
    Pages = EFI_SIZE_TO_PAGES ((UINTN)Target + Patch->Size - First);
    if (!EFI_ERROR (gBS->LocateProtocol (&gEfiCpuArchProtocolGuid, NULL, (VOID **)&Cpu))) {
      Cpu->SetMemoryAttributes (Cpu, First, EFI_PAGES_TO_SIZE (Pages), EFI_MEMORY_WB);
    }

    if (!Writable (Target)) {
      return EFI_WRITE_PROTECTED;
    }
  }

  CopyMem (Target, Patch->New, Patch->Size);
  WriteBackDataCacheRange (Target, Patch->Size);
  InvalidateInstructionCacheRange (Target, Patch->Size);
  return EFI_SUCCESS;
}

VOID
PatchStockDrivers (
  VOID
  )
{
  UINTN       Index;
  EFI_STATUS  Status;

  for (Index = 0; Index < ARRAY_SIZE (mPatches); Index++) {
    Status = Apply (&mPatches[Index]);
    Print (
      L"[abl] %s: %s\n",
      mPatches[Index].Name,
      (Status == EFI_SUCCESS) ? L"patched" :
      (Status == EFI_ALREADY_STARTED) ? L"already patched" :
      (Status == EFI_NOT_FOUND) ? L"not loaded" :
      (Status == EFI_WRITE_PROTECTED) ? L"cannot be written" : L"unknown version, not patched"
      );
  }
}
