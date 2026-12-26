/** @file
  Checks what the two keys need to work in Windows through ACPI alone. For a test image.
**/
#ifndef KEY_TEST_H_
#define KEY_TEST_H_

/**
  Show the interrupt of the keys and look for two free pins. Everything it changes is put back.
**/
VOID
KeyTestShow (
  VOID
  );

#ifdef KEY_TEST_MOCK
UINT32
MockRead (
  IN UINTN  Address
  );

VOID
MockWrite (
  IN UINTN   Address,
  IN UINT32  Value
  );

UINT32
MockSpmi (
  IN     UINT32   Address,
  IN OUT UINT8    *Value,
  IN     BOOLEAN  Write
  );

#endif

#endif
