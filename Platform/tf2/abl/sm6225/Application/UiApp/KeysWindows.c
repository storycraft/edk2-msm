/** @file
  Switches the interrupt of the power key and volume down on for Windows.

  Windows has no driver for the power chip. AcpiTables/tf2/keys.dsl has a method for its interrupt,
  which works with the registers of the bus controller. Channel, pin and interrupt are the same there.
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#include "KeysWindows.h"

//
// Registers of the bus controller, as the stock SPMI driver uses them. A channel stands for one
// block of 0x100 registers in the power chip. We are owner 0.
//
#define CHANNELS             512
#define CHANNEL_BLOCK(n)     (0x01C40900 + (n) * 4)     // bits 8-19: block, bit 24: gets its interrupts
#define CHANNEL_OWNER(n)     (0x01C0A700 + (n) * 4)     // bits 0-3
#define CHANNEL_PAGE(n)      (0x01E00000 + (n) * 0x10000)
#define PAGE_ENABLE          0x100
#define PAGE_CLEAR           0x108
#define READ_PAGE(n)         (0x03E00000 + (n) * 0x80)
#define BUS_COMMAND          0x00
#define BUS_STATUS           0x08
#define BUS_WRITE_DATA       0x10
#define BUS_READ_DATA        0x18
#define COMMAND_READ         BIT27

//
// Power-on block of the PM6125. Bit 0: power key, bit 1: volume down.
//
#define KEY_CHANNEL          141
#define KEY_BLOCK            0x008
#define KEY_TYPE             0x11
#define KEY_HIGH             0x12
#define KEY_LOW              0x13
#define KEY_LATCH_CLEAR      0x14
#define KEY_ENABLE           0x15
#define KEY_DISABLE          0x16
#define KEY_MASK             (BIT0 | BIT1)

//
// Not connected on this board. Many pins that the device tree does not name are protected, and
// even a look at them resets the board (56).
//
#define KEY_PIN              (0x00500000 + 15 * 0x1000)
#define PIN_PULL_DOWN        1

STATIC EFI_EVENT  mKeysEvent;

/**
  A bus transfer without the stock driver, which may be gone. No boot services either.
**/
STATIC
BOOLEAN
KeysTransfer (
  IN     UINT32   Register,
  IN OUT UINT8    *Value,
  IN     BOOLEAN  Write
  )
{
  UINTN   Page;
  UINT32  Status;
  UINT32  Wait;

  Page = Write ? CHANNEL_PAGE (KEY_CHANNEL) : READ_PAGE (KEY_CHANNEL);
  if (Write) {
    MmioWrite32 (Page + BUS_WRITE_DATA, *Value);
  }

  MmioWrite32 (Page + BUS_COMMAND, (Write ? 0 : COMMAND_READ) | (Register << 4));
  Status = 0;
  for (Wait = 0; (Wait < 100000) && (Status == 0); Wait++) {
    Status = MmioRead32 (Page + BUS_STATUS) & 0xF;
  }

  if (!Write) {
    *Value = (UINT8)MmioRead32 (Page + BUS_READ_DATA);
  }

  return Status == BIT0;
}

STATIC
BOOLEAN
KeysIsOurs (
  IN UINT32  Channel
  )
{
  return ((MmioRead32 (CHANNEL_BLOCK (Channel)) & BIT24) != 0) && ((MmioRead32 (CHANNEL_OWNER (Channel)) & 0xF) == 0);
}

/**
  Runs after the stock drivers have shut down.
**/
STATIC
VOID
EFIAPI
KeysSwitchOn (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  STATIC CONST UINT8  BothEdges[] = { KEY_TYPE, KEY_HIGH, KEY_LOW };
  UINT32              Index;
  UINT8               Value;

  //
  // All our channels share one interrupt line, and the ACPI method only knows the keys.
  //
  for (Index = 0; Index < CHANNELS; Index++) {
    if (KeysIsOurs (Index)) {
      MmioWrite32 (CHANNEL_PAGE (Index) + PAGE_ENABLE, 0);
    }
  }

  MmioAndThenOr32 (KEY_PIN, ~3U, PIN_PULL_DOWN);
  for (Index = 0; Index < ARRAY_SIZE (BothEdges); Index++) {
    if (!KeysTransfer (BothEdges[Index], &Value, FALSE)) {
      return;
    }

    Value |= KEY_MASK;
    if (!KeysTransfer (BothEdges[Index], &Value, TRUE)) {
      return;
    }
  }

  Value = (UINT8) ~KEY_MASK;
  KeysTransfer (KEY_DISABLE, &Value, TRUE);
  Value = 0xFF;
  KeysTransfer (KEY_LATCH_CLEAR, &Value, TRUE);
  MmioWrite32 (CHANNEL_PAGE (KEY_CHANNEL) + PAGE_CLEAR, 0xFF);
  Value = KEY_MASK;
  if (KeysTransfer (KEY_ENABLE, &Value, TRUE)) {
    MmioWrite32 (CHANNEL_PAGE (KEY_CHANNEL) + PAGE_ENABLE, BIT0);
  }
}

VOID
KeysHandOver (
  VOID
  )
{
  if (mKeysEvent != NULL) {
    gBS->SignalEvent (mKeysEvent);
  }
}

VOID
KeysPrepare (
  VOID
  )
{
  if ((((MmioRead32 (CHANNEL_BLOCK (KEY_CHANNEL)) >> 8) & 0xFFF) != KEY_BLOCK) || !KeysIsOurs (KEY_CHANNEL)) {
    Print (L"Keys: not in channel %d, they will not work in Windows\n", KEY_CHANNEL);
    return;
  }

  if (mKeysEvent == NULL) {
    gBS->CreateEvent (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, KeysSwitchOn, NULL, &mKeysEvent);
  }

  Print (L"Keys: ready for Windows\n");
}
