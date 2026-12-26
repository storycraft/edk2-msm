/** @file
  The power key and volume down in Windows.
**/
#ifndef KEYS_WINDOWS_H_
#define KEYS_WINDOWS_H_

/**
  Check that the interrupt of the keys belongs to us, before a file starts.
**/
VOID
KeysPrepare (
  VOID
  );

/**
  Call this from an ExitBootServices handler: switches the interrupt on after the last handler.
**/
VOID
KeysHandOver (
  VOID
  );

#endif
