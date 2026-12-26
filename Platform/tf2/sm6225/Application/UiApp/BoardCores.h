/** @file
  The CPU cores that Windows may use.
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

#endif
