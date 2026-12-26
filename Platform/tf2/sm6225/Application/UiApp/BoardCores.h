/** @file
  The CPU cores that Windows may use, and the switch for its GPU driver.
**/
#ifndef BOARD_CORES_H_
#define BOARD_CORES_H_

/**
  Take the cores that are disabled in the chip out of the ACPI table and print
  how many are left.
**/
VOID
CoreHideDisabled (
  VOID
  );

/**
  Hide the GPU from Windows until the next restart, so that it starts without the GPU driver.

  @retval EFI_NOT_FOUND  The ACPI table of the GPU is not there, or it is off already.
**/
EFI_STATUS
BoardHideGpu (
  VOID
  );

#endif
