/** @file
  What the runtime services of the stock firmware need for an operating system
  other than Android.

  - SetVirtualAddressMap stops for good at a pointer to a driver that is gone: some boot
    drivers leave their status code handler registered. Such a pointer gets a function
    that does nothing. Without this, the assert prints to the serial port, which the
    Windows loader has not mapped.
  - ResetSystem writes to the PS_HOLD register at its physical address, also when the
    operating system runs. Windows has not mapped it and stops with a blue screen. The
    operating system gets PSCI instead.
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/ResetSystemLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

STATIC EFI_CONVERT_POINTER  mConvertPointer;
STATIC EFI_RESET_SYSTEM     mResetSystem;

STATIC
EFI_STATUS
EFIAPI
OsNothing (
  VOID
  )
{
  return EFI_UNSUPPORTED;
}

STATIC
EFI_STATUS
EFIAPI
OsConvertPointer (
  IN     UINTN  DebugDisposition,
  IN OUT VOID   **Address
  )
{
  EFI_STATUS  Status;

  Status = mConvertPointer (DebugDisposition, Address);
  if (Status == EFI_NOT_FOUND) {
    *Address = (VOID *)OsNothing;
    Status   = mConvertPointer (0, Address);
  }

  return Status;
}

STATIC
VOID
EFIAPI
OsResetSystem (
  IN EFI_RESET_TYPE  ResetType,
  IN EFI_STATUS      ResetStatus,
  IN UINTN           DataSize,
  IN VOID            *ResetData OPTIONAL
  )
{
  if (!EfiAtRuntime ()) {
    mResetSystem (ResetType, ResetStatus, DataSize, ResetData);
  } else if (ResetType == EfiResetShutdown) {
    ResetShutdown ();
  } else {
    ResetCold ();
  }
}

EFI_STATUS
EFIAPI
OsRuntimeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  mConvertPointer     = gRT->ConvertPointer;
  mResetSystem        = gRT->ResetSystem;
  gRT->ConvertPointer = OsConvertPointer;
  gRT->ResetSystem    = OsResetSystem;
  gRT->Hdr.CRC32      = 0;
  gBS->CalculateCrc32 (gRT, gRT->Hdr.HeaderSize, &gRT->Hdr.CRC32);
  return EFI_SUCCESS;
}
