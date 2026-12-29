/** @file
  RAM that is missing in the EFI memory list. See MissingMemory.c.
**/
#ifndef MISSING_MEMORY_H_
#define MISSING_MEMORY_H_

/**
  Add the missing RAM, right before a system starts. Not for Android.
**/
VOID
MissingMemoryAdd (
  VOID
  );

/**
  The program came back: reserve the RAM again, Android's kernel is loaded there.
**/
VOID
MissingMemoryTakeBack (
  VOID
  );

#endif
