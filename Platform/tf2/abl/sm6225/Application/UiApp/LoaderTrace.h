/** @file
  Lets the Windows loader take over from the stock firmware core, and shows a crash
  of the loader after ExitBootServices on screen.
**/
#ifndef LOADER_TRACE_H_
#define LOADER_TRACE_H_

/**
  Start or stop watching. Call it right before a file is started and after it returned.
**/
VOID
LoaderTrace (
  IN BOOLEAN                       Enable,
  IN EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop
  );

#endif
