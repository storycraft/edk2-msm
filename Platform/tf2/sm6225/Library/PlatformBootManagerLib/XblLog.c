/** @file
  Shows the fatal serial messages of the stock Qualcomm modules on the display.

  Every stock module writes through one function table ("SerialPort Lib", owned
  by SEC). On ASSERT or an exception they print to it and then drop PS_HOLD,
  which powers the board off. Hook the table, draw the text, and never return
  after a fatal message so that it can be read.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/HobLib.h>
#include <Library/PrintLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/GraphicsOutput.h>
// FrameBufferSerialPortLib defines the same global.
#define font5x12 mXblLogFont
#include <Resources/font5x12.h>

typedef UINTN (*SIO_WRITE)(UINT8 *Buffer, UINTN Size);
typedef struct {
  UINT32    LibVersion;
  VOID     *Read;
  SIO_WRITE Write;
} SIO_LIB;
typedef struct {
  UINT32 LoaderVersion;
  VOID  *InstallLib;
  EFI_STATUS (*LoadLib)(CHAR8 *Name, UINT32 Version, VOID **Interface);
} SHLIB_LOADER;

STATIC EFI_GUID mShLibHobGuid = {
    0xbedaeabc, 0x5e70, 0x4d66, {0x97, 0x33, 0x21, 0x3d, 0x07, 0x2b, 0x9d, 0x04}};

#define SCALE  2
#define CELL_W (6 * SCALE)
#define CELL_H (12 * SCALE)

STATIC SIO_WRITE mOldWrite;
STATIC UINT8    *mFb;
STATIC UINT32    mWidth, mHeight, mStride, mBpp;
STATIC UINT32    mTop, mRows, mCols, mRow, mCol;
STATIC UINT32    mFatal; // 0 no, 1 message seen, 2 exception dump
STATIC BOOLEAN   mSkipLine;
STATIC UINT8     mBack;

STATIC VOID ClearRow(UINT32 Row)
{
  UINT8 *Line = mFb + (UINTN)(mTop + Row * CELL_H) * mStride * mBpp;
  SetMem(Line, (UINTN)CELL_H * mStride * mBpp, mBack);
  WriteBackDataCacheRange(Line, (UINTN)CELL_H * mStride * mBpp);
}

STATIC VOID NewLine(VOID)
{
  mCol = 0;
  mRow = (mRow + 1) % mRows;
  ClearRow(mRow);
}

STATIC VOID PutChar(CHAR8 Char)
{
  UINT32 X, Y, Bits, Px, Py;
  UINT8 *Dot;

  if (Char == '\n') {
    NewLine();
    return;
  }
  if (Char < 32 || Char > 126) {
    return;
  }
  if (mCol >= mCols) {
    NewLine();
  }
  for (Y = 0; Y < 12 * SCALE; Y++) {
    Bits = font5x12[(Char - 32) * 2 + (Y / SCALE) / 6] >> (((Y / SCALE) % 6) * 5);
    Py   = mTop + mRow * CELL_H + Y;
    for (X = 0; X < 5 * SCALE; X++) {
      if ((Bits >> (X / SCALE)) & 1) {
        Px  = mCol * CELL_W + X;
        Dot = mFb + ((UINTN)Py * mStride + Px) * mBpp;
        SetMem(Dot, mBpp, 0xFF);
      }
    }
    WriteBackDataCacheRange(
        mFb + ((UINTN)Py * mStride + mCol * CELL_W) * mBpp, CELL_W * mBpp);
  }
  mCol++;
}

STATIC VOID PutText(CONST CHAR8 *Text)
{
  while (*Text != 0) {
    PutChar(*Text++);
  }
}

STATIC BOOLEAN Contains(CONST UINT8 *Buffer, UINTN Size, CONST CHAR8 *Text)
{
  UINTN Length = AsciiStrLen(Text);
  for (UINTN Index = 0; Index + Length <= Size; Index++) {
    if (CompareMem(Buffer + Index, Text, Length) == 0) {
      return TRUE;
    }
  }
  return FALSE;
}

// "offset in image / image size" identifies the module, stock or ours.
STATIC VOID PutAddress(UINTN Address)
{
  CHAR8  Line[64];
  UINTN  Base;
  UINT32 Pe;

  for (Base = Address & ~(UINTN)0xFFF;
       Base > 0x40000000 && Address - Base < SIZE_1MB; Base -= SIZE_4KB) {
    if (*(UINT16 *)Base == 0x5A4D) {
      Pe = *(UINT32 *)(Base + 0x3C);
      if (Pe < 0x1000 && *(UINT32 *)(Base + Pe) == 0x4550) {
        AsciiSPrint(
            Line, sizeof(Line), " +%x/%x", (UINT32)(Address - Base),
            *(UINT32 *)(Base + Pe + 0x50));
        PutText(Line);
        return;
      }
    }
  }
  AsciiSPrint(Line, sizeof(Line), " %lx", (UINT64)Address);
  PutText(Line);
}

STATIC VOID PutBacktrace(VOID)
{
  UINTN *Frame = (UINTN *)__builtin_frame_address(0);

  PutText("\ncalls:");
  for (UINTN Depth = 0; Depth < 18; Depth++) {
    if ((UINTN)Frame < 0x40000000 || (UINTN)Frame >= 0x100000000ULL ||
        ((UINTN)Frame & 7) != 0) {
      break;
    }
    if (Frame[1] >= 0x40000000 && Frame[1] < 0x100000000ULL) {
      PutAddress(Frame[1]);
    }
    if (Frame[0] <= (UINTN)Frame) {
      break;
    }
    Frame = (UINTN *)Frame[0];
  }
  PutText("\n");
}

STATIC VOID Hold(VOID)
{
  PutText("\n-- stopped here, please take a photo --");
  for (;;) {
    MicroSecondDelay(1000000);
  }
}

STATIC VOID TakeScreen(VOID)
{
  mFatal = 1;
  mBack  = 0x40;
  mTop   = 0;
  mRows  = mHeight / CELL_H;
  for (mRow = 0; mRow < mRows; mRow++) {
    ClearRow(mRow);
  }
  mRow = mCol = 0;
}

STATIC UINTN HookWrite(UINT8 *Buffer, UINTN Size)
{
  UINTN   Result = mOldWrite(Buffer, Size);
  BOOLEAN Assert;
  BOOLEAN Exception;

  if (Buffer == NULL) {
    return Result;
  }

  // "ASSERT_EFI_ERROR (...)" comes first; "ASSERT file +line" is the last line.
  Assert    = Contains(Buffer, Size, "ASSERT ");
  Exception = Contains(Buffer, Size, "Exception at");
  if (mFatal == 0 && (Assert || Exception || Contains(Buffer, Size, "ASSERT_") ||
                      Contains(Buffer, Size, "FATAL ERROR - "))) {
    TakeScreen();
  }
  if (Exception) {
    mFatal = 2;
  }

  // FP/SIMD registers only push the useful lines off the screen.
  mSkipLine = (BOOLEAN)(mFatal == 2 && Contains(Buffer, Size, " V") &&
                        Contains(Buffer, Size, " 0x"));
  // Only fatal messages, anything else would draw over the menu.
  if (mFatal != 0 && !mSkipLine) {
    for (UINTN Index = 0; Index < Size; Index++) {
      PutChar((CHAR8)Buffer[Index]);
    }
  }

  if (Assert) {
    PutBacktrace();
    Hold();
  }
  if (mFatal == 2 && Contains(Buffer, Size, "Stack dump")) {
    Hold();
  }
  return Result;
}

VOID XblLogInstall(VOID)
{
  EFI_STATUS                    Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  VOID                         *Hob;
  SHLIB_LOADER                 *Loader;
  SIO_LIB                      *Sio = NULL;

  if (mOldWrite != NULL) {
    return;
  }
  Status = gBS->LocateProtocol(
      &gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop);
  Hob = GetFirstGuidHob(&mShLibHobGuid);
  if (EFI_ERROR(Status) || Hob == NULL) {
    Print(L"[log] no display or library table\n");
    return;
  }
  Loader = *(SHLIB_LOADER **)GET_GUID_HOB_DATA(Hob);
  Status = Loader->LoadLib("SerialPort Lib", 0, (VOID **)&Sio);

  mWidth  = Gop->Mode->Info->HorizontalResolution;
  mHeight = Gop->Mode->Info->VerticalResolution;
  mStride = Gop->Mode->Info->PixelsPerScanLine;
  mFb     = (UINT8 *)(UINTN)Gop->Mode->FrameBufferBase;
  if (mStride < mWidth) {
    mStride = mWidth;
  }
  mBpp = (mStride * mHeight == 0)
             ? 0
             : (UINT32)(Gop->Mode->FrameBufferSize / ((UINTN)mStride * mHeight));
  Print(
      L"[log] %dx%d stride %d bytes %d at %lx, table %r\n", mWidth, mHeight,
      mStride, mBpp, (UINT64)(UINTN)mFb, Status);
  if (EFI_ERROR(Status) || Sio == NULL || Sio->Write == NULL || mFb == NULL ||
      mBpp < 2 || mBpp > 4) {
    Print(L"[log] not installed\n");
    return;
  }

  mCols = mWidth / CELL_W;
  mRows = (mHeight / 3) / CELL_H;
  mTop  = mHeight - mRows * CELL_H;

  mOldWrite  = Sio->Write;
  Sio->Write = HookWrite;
}
