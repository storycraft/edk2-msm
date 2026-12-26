/** @file
  Unpacks a firmware volume with menu and USB drivers. tools/make_core.py
  compresses it with LZMA: together with the stock drivers, which are compressed with
  deflate, they would not fit into the XBL core.
**/
#include <PiDxe.h>
#include <Library/DxeServicesLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/ExtractGuidedSectionLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>

//
// The file with the volume, same GUID as in tools/make_core.py.
//
STATIC CONST EFI_GUID  mPackFile = {
  0x9c2e4a17, 0x3b5d, 0x4c86, { 0xa1, 0x7e, 0x52, 0x0b, 0xd4, 0x68, 0xf3, 0x2c }
};

EFI_STATUS
EFIAPI
PackEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  VOID        *Section;
  VOID        *Volume;
  VOID        *Out;
  VOID        *Scratch;
  UINTN       Size;
  UINT32      OutSize;
  UINT32      ScratchSize;
  UINT16      Attributes;
  UINT32      Authentication;
  EFI_HANDLE  Handle;

  //
  // The raw section holds a whole GUIDed section, which the core must not open itself.
  //
  Status = GetSectionFromFv (&mPackFile, EFI_SECTION_RAW, 0, &Section, &Size);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = ExtractGuidedSectionGetInfo (Section, &OutSize, &ScratchSize, &Attributes);
  if (!EFI_ERROR (Status)) {
    Volume  = AllocatePages (EFI_SIZE_TO_PAGES ((UINTN)OutSize));
    Scratch = AllocatePages (EFI_SIZE_TO_PAGES ((UINTN)ScratchSize));
    Out     = Volume;
    Status  = ((Volume == NULL) || (Scratch == NULL)) ? EFI_OUT_OF_RESOURCES :
              ExtractGuidedSectionDecode (Section, &Out, Scratch, &Authentication);
    if (!EFI_ERROR (Status)) {
      Status = gDS->ProcessFirmwareVolume (Out, OutSize, &Handle);
    }

    if (Scratch != NULL) {
      FreePages (Scratch, EFI_SIZE_TO_PAGES ((UINTN)ScratchSize));
    }
  }

  gBS->FreePool (Section);
  return Status;
}
