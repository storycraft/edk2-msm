/** @file
  Checks what the two keys need to work in Windows through ACPI alone. For a test image.

  Plan for Windows: the interrupt of the power chip runs an ACPI method (ACPI0013). It reads the
  keys and moves the pull resistors of two free pins, which Windows watches as buttons (ACPI0011).
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#include "KeyTest.h"
#include "UsbMenu.h"

//
// Protocol of the stock SPMI driver, also in UsbHostDxe.h.
//
typedef struct _STOCK_SPMI STOCK_SPMI;
struct _STOCK_SPMI {
  UINT64    Revision;
  UINT32    (EFIAPI *Read)(STOCK_SPMI *This, UINT32 Slave, UINT32 Priority, UINT32 Address, UINT8 *Data, UINT32 Size, UINT32 *Done);
  UINT32    (EFIAPI *Write)(STOCK_SPMI *This, UINT32 Slave, UINT32 Priority, UINT32 Address, UINT8 *Data, UINT32 Size);
};

#define STOCK_SPMI_REVISION  0x10001

//
// Registers of the bus controller, as the stock SPMI driver uses them. A channel stands for one
// block of 0x100 registers in the power chip. We are owner 0.
//
#define CHANNELS             512
#define CHANNEL_BLOCK(n)     (0x01C40900 + (n) * 4)     // bits 8-19: block, bit 24: gets its interrupts
#define CHANNEL_OWNER(n)     (0x01C0A700 + (n) * 4)     // bits 0-3
#define CHANNEL_PAGE(n)      (0x01E00000 + (n) * 0x10000)
#define PAGE_ENABLE          0x100
#define PAGE_STATUS          0x104
#define PAGE_CLEAR           0x108
#define READ_PAGE(n)         (0x03E00000 + (n) * 0x80)
#define OWNER_SUMMARY(n)     (0x03F00000 + (n) * 4)
#define BUS_COMMAND          0x00
#define BUS_STATUS           0x08
#define BUS_WRITE_DATA       0x10
#define BUS_READ_DATA        0x18
#define COMMAND_READ         BIT27

//
// Power-on block of the PM6125. Bit 0: power key, bit 1: volume down.
//
#define KEY_BLOCK            0x008
#define KEY_REGISTER(x)      ((KEY_BLOCK << 8) + (x))
#define KEY_NOW              0x10
#define KEY_TYPE             0x11
#define KEY_HIGH             0x12
#define KEY_LOW              0x13
#define KEY_LATCH_CLEAR      0x14
#define KEY_ENABLE           0x15
#define KEY_DISABLE          0x16
#define KEY_LATCH            0x18
#define KEY_MASK             (BIT0 | BIT1)

#define GICD                 0x0F200000
#define GICD_TYPER           (GICD + 0x004)
#define GICD_ISENABLER(n)    (GICD + 0x100 + (n) * 4)
#define GICD_ISPENDR(n)      (GICD + 0x200 + (n) * 4)
#define GIC_WORDS            32
#define KEY_INTERRUPT        215                        // in the ACPI tables for the power chip
#define PIN_INTERRUPT        259                        // in the ACPI tables for the pins

#define PIN(n)               (0x00500000 + (n) * 0x1000)
#define PIN_CONTROL          0x00
#define PIN_IN_OUT           0x04
#define PIN_INT_CONTROL      0x08
#define PIN_INT_STATUS       0x0C
#define PIN_PULL_DOWN        1
#define PIN_PULL_UP          3
#define PIN_INT_BOTH_EDGES   (BIT0 | (3 << 2) | BIT4 | (3 << 5))  // on, both edges, raw status, to the processor

#define TEST_SECONDS         60

STATIC EFI_GUID  mStockSpmiGuid = {
  0xfa5f306b, 0xf47d, 0x4ac4, { 0xa4, 0x7d, 0x88, 0x2f, 0x82, 0x04, 0xec, 0x30 }
};

//
// Android's device tree has these for devices that this board does not use: a third camera (28, 51),
// NFC (70, 69), the SD card slot (88) and SPI ports (2, 3, 15, 16, 17). Pins that it does not name
// can be protected: a look at pin 56 resets the board. The test stops after two free ones.
//
STATIC CONST UINT8  mPins[] = { 28, 51, 70, 69, 88, 2, 3, 15, 16, 17 };

STATIC STOCK_SPMI  *mSpmi;
STATIC UINT32      mGicWords;

STATIC
UINT32
Get (
  IN UINTN  Address
  )
{
 #ifdef KEY_TEST_MOCK
  return MockRead (Address);
 #else
  return MmioRead32 (Address);
 #endif
}

STATIC
VOID
Put (
  IN UINTN   Address,
  IN UINT32  Value
  )
{
 #ifdef KEY_TEST_MOCK
  MockWrite (Address, Value);
 #else
  MmioWrite32 (Address, Value);
 #endif
}

STATIC
BOOLEAN
ChipRead (
  IN  UINT32  Register,
  OUT UINT8   *Value
  )
{
  UINT32  Done;

  *Value = 0;
 #ifdef KEY_TEST_MOCK
  Done = 0;
  return MockSpmi (KEY_REGISTER (Register), Value, FALSE) == Done;
 #else
  return mSpmi->Read (mSpmi, 0, 0, KEY_REGISTER (Register), Value, 1, &Done) == 0;
 #endif
}

STATIC
BOOLEAN
ChipWrite (
  IN UINT32  Register,
  IN UINT8   Value
  )
{
 #ifdef KEY_TEST_MOCK
  return MockSpmi (KEY_REGISTER (Register), &Value, TRUE) == 0;
 #else
  return mSpmi->Write (mSpmi, 0, 0, KEY_REGISTER (Register), &Value, 1) == 0;
 #endif
}

/**
  One transfer as an ACPI method would do it: only with the registers of the controller.
  The stock driver must not run in between.
**/
STATIC
BOOLEAN
DirectTransfer (
  IN     UINTN    Page,
  IN     UINT32   Register,
  IN OUT UINT8    *Value,
  IN     BOOLEAN  Write
  )
{
  EFI_TPL  Tpl;
  UINT32   Status;
  UINT32   Wait;

  Tpl = gBS->RaiseTPL (TPL_HIGH_LEVEL);
  if (Write) {
    Put (Page + BUS_WRITE_DATA, *Value);
  }

  Put (Page + BUS_COMMAND, (Write ? 0 : COMMAND_READ) | (Register << 4));
  Status = 0;
  for (Wait = 0; (Wait < 1000) && (Status == 0); Wait++) {
    gBS->Stall (1);
    Status = Get (Page + BUS_STATUS) & 0xF;
  }

  if (!Write) {
    *Value = (UINT8)Get (Page + BUS_READ_DATA);
  }

  gBS->RestoreTPL (Tpl);
  return Status == BIT0;
}

STATIC
VOID
ReadPending (
  OUT UINT32  *Pending
  )
{
  UINT32  Index;

  for (Index = 1; Index < mGicWords; Index++) {
    Pending[Index] = Get (GICD_ISPENDR (Index));
  }
}

STATIC
BOOLEAN
IsPending (
  IN UINT32  Interrupt
  )
{
  return (Get (GICD_ISPENDR (Interrupt / 32)) & (1U << (Interrupt % 32))) != 0;
}

STATIC
BOOLEAN
IsEnabled (
  IN UINT32  Interrupt
  )
{
  return (Get (GICD_ISENABLER (Interrupt / 32)) & (1U << (Interrupt % 32))) != 0;
}

/**
  Look for the channel of the keys, and for other channels that share our interrupt line.

  @return  The channel, or CHANNELS.
**/
STATIC
UINT32
FindChannel (
  VOID
  )
{
  UINT32  Index;
  UINT32  Block;
  UINT32  Owner;
  UINT32  Found;
  UINT32  Others;

  Found  = CHANNELS;
  Others = 0;
  for (Index = 0; Index < CHANNELS; Index++) {
    Block = Get (CHANNEL_BLOCK (Index));
    if ((Block & 0xFFF00) == 0) {
      continue;
    }

    Owner = Get (CHANNEL_OWNER (Index)) & 0xF;
    if (((Block >> 8) & 0xFFF) == KEY_BLOCK) {
      Print (L"   Channel %d: owner %d%a, interrupts %a\n", Index, Owner, (Owner == 0) ? " (us)" : "", ((Block & BIT24) != 0) ? "yes" : "no");
      if ((Owner == 0) && ((Block & BIT24) != 0)) {
        Found = Index;
      }
    } else if ((Owner == 0) && ((Block & BIT24) != 0) && ((Get (CHANNEL_PAGE (Index) + PAGE_ENABLE) & BIT0) != 0)) {
      //
      // Pages of other owners are not touched: that can reset the board.
      //
      Others++;
      Print (L"   Also switched on: channel %d, block %03x, status %02x\n", Index, (Block >> 8) & 0xFFF, Get (CHANNEL_PAGE (Index) + PAGE_STATUS));
    }
  }

  Print (L"   Other sources on the same line: %d\n", Others);
  return Found;
}

/**
  Count presses and releases by their interrupts, and find out which interrupt number they have.
**/
STATIC
VOID
TestKeys (
  IN UINT32  Channel
  )
{
  STATIC CONST UINT8  Saved[] = { KEY_TYPE, KEY_HIGH, KEY_LOW, KEY_ENABLE };
  UINT8               Old[ARRAY_SIZE (Saved)];
  UINT32              Idle[GIC_WORDS];
  UINT32              Pending[GIC_WORDS];
  UINT32              After[GIC_WORDS];
  UINT32              Line[GIC_WORDS];
  UINT32              Down[2];
  UINT32              Up[2];
  UINT32              OldEnable;
  UINT32              Status;
  UINT32              Events;
  UINT32              NotCleared;
  UINT32              Latched;
  UINT32              Failed;
  UINT32              Index;
  UINT32              Wait;
  UINT32              Seconds;
  UINTN               Row;
  UINTN               Page;
  UINT8               Now;
  UINT8               Direct;
  UINT8               Value;
  BOOLEAN             Ok;

  Page = CHANNEL_PAGE (Channel);
  Ok   = ChipRead (KEY_NOW, &Now) && DirectTransfer (READ_PAGE (Channel), KEY_NOW, &Direct, FALSE);
  Print (L"   Keys read by registers alone: %a\n", !Ok ? "FAILED" : (Now == Direct) ? "ok" : "WRONG VALUE");
  for (Index = 0; Index < ARRAY_SIZE (Saved); Index++) {
    if (!ChipRead (Saved[Index], &Old[Index])) {
      Print (L"   The power chip does not answer\n");
      return;
    }
  }

  OldEnable = Get (Page + PAGE_ENABLE);
  Print (L"   Settings before: type %02x high %02x low %02x on %02x, channel %x\n", Old[0], Old[1], Old[2], Old[3], OldEnable);
  Print (L"   Interrupt %d is switched on in the firmware: %a\n", KEY_INTERRUPT, IsEnabled (KEY_INTERRUPT) ? "YES" : "no");

  //
  // Both edges of both keys.
  //
  ChipWrite (KEY_TYPE, Old[0] | KEY_MASK);
  ChipWrite (KEY_HIGH, Old[1] | KEY_MASK);
  ChipWrite (KEY_LOW, Old[2] | KEY_MASK);
  ChipWrite (KEY_LATCH_CLEAR, KEY_MASK);
  Put (Page + PAGE_CLEAR, KEY_MASK);
  ChipWrite (KEY_ENABLE, KEY_MASK);
  Put (Page + PAGE_ENABLE, OldEnable | BIT0);
  gBS->Stall (2000);
  ReadPending (Idle);
  SetMem (Line, sizeof (Line), 0xFF);
  Line[0] = 0;
  ZeroMem (Down, sizeof (Down));
  ZeroMem (Up, sizeof (Up));
  Events = NotCleared = Latched = Failed = 0;

  Print (L"\n2. Press and release each key 3 times, SHORT presses (%d seconds)\n", TEST_SECONDS);
  Row = gST->ConOut->Mode->CursorRow;
  for (Seconds = 0; Seconds < TEST_SECONDS; Seconds++) {
    gST->ConOut->SetCursorPosition (gST->ConOut, 0, Row);
    Print (L"   Power:       pressed %d, released %d   \n   Volume down: pressed %d, released %d   \n   %d seconds left   ", Down[0], Up[0], Down[1], Up[1], TEST_SECONDS - Seconds);
    if ((MIN (Down[0], Up[0]) >= 3) && (MIN (Down[1], Up[1]) >= 3)) {
      break;
    }

    for (Wait = 0; Wait < 200; Wait++) {
      gBS->Stall (5000);
      Status = Get (Page + PAGE_STATUS) & 0xFF;
      if (Status == 0) {
        continue;
      }

      //
      // The same steps as in the ACPI method: look, clear, read the keys.
      //
      Events++;
      ReadPending (Pending);
      Put (Page + PAGE_CLEAR, Status);
      gBS->Stall (200);
      ChipRead (KEY_LATCH, &Value);
      if ((Value & Status) != 0) {
        Latched++;
      }

      Value = (UINT8)Status;
      if (!DirectTransfer (Page, KEY_LATCH_CLEAR, &Value, TRUE) || !DirectTransfer (READ_PAGE (Channel), KEY_NOW, &Now, FALSE)) {
        Failed++;
        ChipWrite (KEY_LATCH_CLEAR, (UINT8)Status);
        ChipRead (KEY_NOW, &Now);
      }

      gBS->Stall (200);
      if ((Get (Page + PAGE_STATUS) & Status) != 0) {
        NotCleared++;
      }

      ReadPending (After);
      for (Index = 1; Index < mGicWords; Index++) {
        Line[Index] &= Pending[Index] & ~Idle[Index] & ~After[Index];
      }

      for (Index = 0; Index < 2; Index++) {
        if ((Status & (1U << Index)) != 0) {
          if ((Now & (1U << Index)) != 0) {
            Down[Index]++;
          } else {
            Up[Index]++;
          }
        }
      }
    }
  }

  //
  // Put everything back.
  //
  Put (Page + PAGE_ENABLE, OldEnable);
  ChipWrite (KEY_DISABLE, KEY_MASK & ~Old[3]);
  for (Index = 0; Index < 3; Index++) {
    ChipWrite (Saved[Index], Old[Index]);
  }

  ChipWrite (KEY_LATCH_CLEAR, KEY_MASK);
  Put (Page + PAGE_CLEAR, KEY_MASK);

  Print (L"\n   Interrupts: %d, not cleared: %d, second clear needed: %d, register errors: %d\n", Events, NotCleared, Latched, Failed);
  Print (L"   Interrupt number:");
  Wait = 0;
  for (Index = 32; (Events != 0) && (Index < mGicWords * 32); Index++) {
    if ((Line[Index / 32] & (1U << (Index % 32))) != 0) {
      Print (L" %d", Index);
      Wait++;
    }
  }

  Print (L"%a (expected %d)\n", (Wait == 0) ? " NOT FOUND" : "", KEY_INTERRUPT);
}

/**
  Test one pin. Only its pull resistor changes, it never drives.

  @retval TRUE  Nothing is connected and the pin reports both edges.
**/
STATIC
BOOLEAN
TestPin (
  IN UINT32  Number
  )
{
  EFI_INPUT_KEY  Key;
  EFI_TPL  Tpl;
  UINT32   Control;
  UINT32   Interrupt;
  UINT32   Edges;
  UINT32   Lines;
  UINT32   Index;
  UINT32   Expected;
  BOOLEAN  Follows;

  //
  // Asked before the first access: a protected pin resets the board, and can then be skipped.
  //
  Print (L"   Pin %d: Power = test, Volume down = skip ", Number);
  UiDropKeys ();
  while (EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
    gBS->Stall (20000);
  }

  if (Key.ScanCode == SCAN_DOWN) {
    Print (L"\r   Pin %d: skipped                              \n", Number);
    return FALSE;
  }

  Print (L"\r   Pin %d: testing...                           \r   Pin %d: ", Number, Number);
  Control = Get (PIN (Number) + PIN_CONTROL);
  if (((Control & (BIT9 | (0xF << 2))) != 0) || ((Control & 3) == PIN_PULL_UP)) {
    Print (L"in use (%x), not touched\n", Control);
    return FALSE;
  }

  Tpl       = gBS->RaiseTPL (TPL_HIGH_LEVEL);
  Interrupt = Get (PIN (Number) + PIN_INT_CONTROL);
  Follows   = TRUE;
  for (Index = 0; Index < 4; Index++) {
    Expected = Index & 1;
    Put (PIN (Number) + PIN_CONTROL, (Control & ~3U) | ((Expected != 0) ? PIN_PULL_UP : PIN_PULL_DOWN));
    gBS->Stall (1000);
    if ((Get (PIN (Number) + PIN_IN_OUT) & BIT0) != Expected) {
      Follows = FALSE;
    }
  }

  Edges = Lines = 0;
  if (Follows) {
    Put (PIN (Number) + PIN_INT_CONTROL, PIN_INT_BOTH_EDGES);
    gBS->Stall (100);
    for (Index = 0; Index < 4; Index++) {
      Put (PIN (Number) + PIN_INT_STATUS, 0);
      gBS->Stall (100);
      Put (PIN (Number) + PIN_CONTROL, (Control & ~3U) | (((Index & 1) != 0) ? PIN_PULL_UP : PIN_PULL_DOWN));
      gBS->Stall (1000);
      Edges += Get (PIN (Number) + PIN_INT_STATUS) & BIT0;
      Lines += IsPending (PIN_INTERRUPT) ? 1 : 0;
    }

    Put (PIN (Number) + PIN_INT_CONTROL, Interrupt);
  }

  Put (PIN (Number) + PIN_CONTROL, Control);
  gBS->Stall (1000);
  Put (PIN (Number) + PIN_INT_STATUS, 0);
  gBS->RestoreTPL (Tpl);
  if (!Follows) {
    Print (L"connected to something\n");
    return FALSE;
  }

  Print (L"free, edges %d of 4, interrupt %d: %d of 4\n", Edges, PIN_INTERRUPT, Lines);
  return (Edges == 4) && (Lines == 4);
}

VOID
KeyTestShow (
  VOID
  )
{
  EFI_INPUT_KEY  Key;
  UINT32         Channel;
  UINT32         Index;
  UINT32         Good;

  gST->ConOut->SetAttribute (gST->ConOut, EFI_LIGHTGRAY | EFI_BACKGROUND_BLACK);
  gST->ConOut->ClearScreen (gST->ConOut);
  Print (L"Key check for Windows\n\n1. Power chip\n");
 #ifndef KEY_TEST_MOCK
  if (EFI_ERROR (gBS->LocateProtocol (&mStockSpmiGuid, NULL, (VOID **)&mSpmi)) || (mSpmi->Revision != STOCK_SPMI_REVISION)) {
    mSpmi = NULL;
  }

 #else
  mSpmi = (STOCK_SPMI *)&mStockSpmiGuid;
 #endif
  mGicWords = MIN ((Get (GICD_TYPER) & 0x1F) + 1, GIC_WORDS);
  if (mSpmi == NULL) {
    Print (L"   No driver for the power chip\n");
  } else {
    Channel = FindChannel ();
    if (Channel == CHANNELS) {
      Print (L"   The interrupts of the keys do not belong to us\n");
    } else {
      TestKeys (Channel);
    }
  }

  Print (L"\n3. Free pins (if the board restarts, skip that pin next time)\n");
  Good = 0;
  for (Index = 0; (Index < ARRAY_SIZE (mPins)) && (Good < 2); Index++) {
    Good += TestPin (mPins[Index]) ? 1 : 0;
  }

  Print (L"   Good pins: %d of 2\n\nTake a photo, then press a key to go back.\n", Good);
  gBS->Stall (1500000);
  UiDropKeys ();
  while (EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
    gBS->Stall (20000);
  }

  gST->ConOut->ClearScreen (gST->ConOut);
}
