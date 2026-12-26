/** @file
  Starts the touch chip and its I2C bus for Windows and keeps them running.

  Uses the I2C and GPIO drivers of the stock core.
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/IoLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/EFII2C.h>
#include <Protocol/EFITlmm.h>

#include "TouchWindows.h"

//
// From the device tree: qupv3_se2_i2c is bus 3 of the stock driver (0x4a88000, GPIO 6
// and 7), interrupt GPIO 80, reset GPIO 86, supply L9 of the first PMIC.
//
#define TOUCH_BUS       3
#define TOUCH_INT       EFI_GPIO_CFG (80, 0, GPIO_INPUT, GPIO_PULL_UP, GPIO_2MA)
#define TOUCH_RESET     EFI_GPIO_CFG (86, 0, GPIO_OUTPUT, GPIO_PULL_UP, GPIO_8MA)
#define ILITEK_ADDRESS  0x41

#define HID_DESCRIPTOR_SIZE  30

//
// For Windows: it has no driver for the clocks and pins of this chip, so they have to
// stay as they are here. The GPIO driver looks for a pin at three places and takes the
// first one whose status register has bit 0 set.
//
#define TLMM_PIN(Base, Pin)  ((Base) + (Pin) * 0x1000)
#define TLMM_BASE            0x00500000
#define TLMM_CONTROL         0x00
#define TLMM_IN_OUT          0x04
#define GCC_SE2_CMD          0x0141F3A8
#define GCC_SE2_CFG          0x0141F3AC
#define GCC_VOTE             0x0147900C
#define GCC_VOTE_TOUCH       0x13C0     // QUP bus clocks (6, 7), core clocks (8, 9), engine 2 (12)

STATIC EFI_GUID  mI2cGuid  = QCOM_I2C_PROTOCOL_GUID;
STATIC EFI_GUID  mTlmmGuid = QCOM_TLMM_PROTOCOL_GUID;

STATIC EFI_QCOM_I2C_PROTOCOL   *mI2c;
STATIC EFI_QCOM_TLMM_PROTOCOL  *mTlmm;
STATIC VOID                    *mBus;

STATIC CONST UINT8  mKeptPins[] = { 6, 7, 80, 86 };
STATIC UINT32       mKeptControl[ARRAY_SIZE (mKeptPins)];
STATIC EFI_EVENT    mKeepEvent;

/**
  Write some bytes, wait, then read. A repeated start is used when Wait is 0.
**/
STATIC
I2C_STATUS
TouchTransfer (
  IN  UINT32  Address,
  IN  UINT8   *Write,
  IN  UINT32  WriteLength,
  IN  UINT32  Wait,
  OUT UINT8   *Read,
  IN  UINT32  ReadLength
  )
{
  I2C_SLAVE_CONFIG  Config;
  I2C_DESCRIPTOR    Transfer[2];
  I2C_STATUS        Status;
  UINT32            Done;

  ZeroMem (&Config, sizeof (Config));
  ZeroMem (Read, ReadLength);
  Config.BusFrequency  = I2C_FAST_MODE_FREQ_KHZ;
  Config.SlaveAddress  = Address;
  Config.Mode          = I2C;
  Transfer[0].Buffer   = Write;
  Transfer[0].Length   = WriteLength;
  Transfer[0].Flags    = (Wait == 0) ? I2C_WR_RD_WRITE : I2C_WRITE_TRANSFER;
  Transfer[1].Buffer   = Read;
  Transfer[1].Length   = ReadLength;
  Transfer[1].Flags    = I2C_READ_TRANSFER;
  Done                 = 0;
  if (WriteLength == 0) {
    return mI2c->Transfer (mBus, &Config, &Transfer[1], 1, NULL, NULL, 0, &Done);
  }

  if (Wait == 0) {
    return mI2c->Transfer (mBus, &Config, Transfer, 2, NULL, NULL, 0, &Done);
  }

  Status = mI2c->Transfer (mBus, &Config, Transfer, 1, NULL, NULL, 0, &Done);
  if (Status != I2C_SUCCESS) {
    return Status;
  }

  gBS->Stall (Wait);
  return mI2c->Transfer (mBus, &Config, &Transfer[1], 1, NULL, NULL, 0, &Done);
}

STATIC
VOID
TouchReset (
  VOID
  )
{
  mTlmm->ConfigGpio (TOUCH_INT, TLMM_GPIO_ENABLE);
  mTlmm->ConfigGpio (TOUCH_RESET, TLMM_GPIO_ENABLE);
  mTlmm->GpioOut (TOUCH_RESET, GPIO_HIGH_VALUE);
  gBS->Stall (10000);
  mTlmm->GpioOut (TOUCH_RESET, GPIO_LOW_VALUE);
  gBS->Stall (20000);
  mTlmm->GpioOut (TOUCH_RESET, GPIO_HIGH_VALUE);
  gBS->Stall (300000);
}

/**
  Runs after the stock drivers have shut down: gives the pins and clocks of the touch
  bus back, because nothing in Windows does.
**/
STATIC
VOID
EFIAPI
TouchKeep (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  UINT32  Index;

  for (Index = 0; Index < ARRAY_SIZE (mKeptPins); Index++) {
    MmioWrite32 (TLMM_PIN (TLMM_BASE, mKeptPins[Index]) + TLMM_CONTROL, mKeptControl[Index]);
  }

  MmioWrite32 (TLMM_PIN (TLMM_BASE, 86) + TLMM_IN_OUT, 2);

  //
  // The I2C driver of Windows counts on 19.2 MHz, the plain crystal.
  //
  MmioWrite32 (GCC_SE2_CFG, 0);
  MmioOr32 (GCC_SE2_CMD, 1);
  MmioOr32 (GCC_VOTE, GCC_VOTE_TOUCH);
}

/**
  Call this from an ExitBootServices handler. All handlers are queued by then, so an
  event signalled now runs after the last of them.
**/
VOID
TouchHandOver (
  VOID
  )
{
  if (mKeepEvent != NULL) {
    gBS->SignalEvent (mKeepEvent);
  }
}

/**
  Start the touch chip and its bus for Windows. Windows also starts without it.
**/
VOID
TouchPrepare (
  VOID
  )
{
  UINT8   Register[2] = { 1, 0 };
  UINT8   Data[HID_DESCRIPTOR_SIZE];
  UINT32  Index;

  if (EFI_ERROR (gBS->LocateProtocol (&mI2cGuid, NULL, (VOID **)&mI2c)) ||
      EFI_ERROR (gBS->LocateProtocol (&mTlmmGuid, NULL, (VOID **)&mTlmm)))
  {
    Print (L"Touch chip: no I2C or GPIO driver\n");
    return;
  }

  TouchReset ();
  if (mBus == NULL) {
    if (mI2c->Open (TOUCH_BUS, &mBus) != I2C_SUCCESS) {
      mBus = NULL;
      Print (L"Touch chip: the I2C bus does not open\n");
      return;
    }
  }

  if ((TouchTransfer (ILITEK_ADDRESS, Register, 2, 0, Data, sizeof (Data)) != I2C_SUCCESS) ||
      (Data[0] != HID_DESCRIPTOR_SIZE))
  {
    Print (L"Touch chip: no answer\n");
    return;
  }

  for (Index = 0; Index < ARRAY_SIZE (mKeptPins); Index++) {
    mKeptControl[Index] = MmioRead32 (TLMM_PIN (TLMM_BASE, mKeptPins[Index]) + TLMM_CONTROL);
  }

  if (mKeepEvent == NULL) {
    gBS->CreateEvent (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, TouchKeep, NULL, &mKeepEvent);
  }

  Print (L"Touch chip: ready for Windows\n");
}
