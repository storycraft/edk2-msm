/** @file
  Starts the touch chip for Windows.
**/
#ifndef TOUCH_WINDOWS_H_
#define TOUCH_WINDOWS_H_

/**
  Start the touch chip and its bus. Call it before a file is started.
**/
VOID
TouchPrepare (
  VOID
  );

/**
  Call this from an ExitBootServices handler.
**/
VOID
TouchHandOver (
  VOID
  );

#endif
