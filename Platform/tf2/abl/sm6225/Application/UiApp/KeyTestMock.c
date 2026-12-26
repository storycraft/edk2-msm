/** @file
  Stand-in for the registers of the board, for the key check in QEMU. Empty unless KEY_TEST_MOCK is defined.

  Channel 5 has the keys, 7 is another source of ours, 9 the same block of another owner. Pin 28 is
  connected, 51 in use, 70 and 69 are free. Every 40 looks at the status a key goes down or up.
**/
#include <Uefi.h>
#include <Library/BaseLib.h>
#include "KeyTest.h"

#ifdef KEY_TEST_MOCK

STATIC UINT8    mChip[0x20];
STATIC UINT32   mEnable;
STATIC UINT32   mStatus;
STATIC UINT32   mData;
STATIC UINT32   mLooks;
STATIC UINT32   mStep;
STATIC UINT32   mPinControl[4] = { 1, 0x201, 1, 1 };
STATIC UINT32   mPinInt[4];
STATIC UINT32   mPinStatus[4];

STATIC
UINTN
MockPin (
  IN UINTN  Address
  )
{
  switch (Address >> 12) {
    case 0x500 + 28:
      return 0;
    case 0x500 + 51:
      return 1;
    case 0x500 + 70:
      return 2;
    case 0x500 + 69:
      return 3;
    default:
      return 4;
  }
}

UINT32
MockSpmi (
  IN     UINT32   Address,
  IN OUT UINT8    *Value,
  IN     BOOLEAN  Write
  )
{
  UINT32  Register;

  Register = Address & 0x1F;
  if (!Write) {
    *Value = mChip[Register];
  } else if (Register == 0x14) {
    mChip[0x18] &= ~*Value;
  } else if (Register == 0x16) {
    mChip[0x15] &= ~*Value;
  } else if (Register == 0x15) {
    mChip[0x15] |= *Value;
  } else {
    mChip[Register] = *Value;
  }

  return 0;
}

STATIC
VOID
MockKeys (
  VOID
  )
{
  STATIC CONST UINT8  Keys[] = { 1, 1, 2, 2, 1, 1, 1, 1, 2, 2, 2, 2 };
  UINT8               Bit;

  if ((++mLooks % 40 == 0) && (mStep < sizeof (Keys))) {
    Bit = Keys[mStep++];
    mChip[0x10] ^= Bit;
    if (((mChip[0x15] & mChip[0x11] & mChip[0x12] & mChip[0x13] & Bit) != 0) && ((mChip[0x18] & Bit) == 0)) {
      mChip[0x18] |= Bit;
      mStatus     |= Bit;
    }
  }
}

UINT32
MockRead (
  IN UINTN  Address
  )
{
  UINTN  Pin;

  switch (Address) {
    case 0x01C40900 + 5 * 4:
    case 0x01C40900 + 9 * 4:
      return 0x01000800;
    case 0x01C40900 + 7 * 4:
      return 0x01006100;
    case 0x01C0A700 + 9 * 4:
      return 3;
    case 0x01E50100:
      return mEnable;
    case 0x01E70100:
      return 1;
    case 0x01E50104:
      MockKeys ();
      return mStatus;
    case 0x01E50008:
    case 0x03E00000 + 5 * 0x80 + 8:
      return 1;
    case 0x03E00000 + 5 * 0x80 + 0x18:
      return mData;
    case 0x0F200004:
      return 8;
    case 0x0F200200 + 6 * 4:
      return ((mStatus != 0) && (mEnable != 0)) ? 1U << 23 : 0;
    case 0x0F200200 + 8 * 4:
      return ((mPinStatus[2] & mPinInt[2]) | (mPinStatus[3] & mPinInt[3])) << 3;
  }

  if ((Address >= 0x01E90000) && (Address < 0x01EA0000)) {
    CpuDeadLoop ();     // page of another owner
  }

  Pin = MockPin (Address);
  if (Pin < 4) {
    switch (Address & 0xFFF) {
      case 0:
        return mPinControl[Pin];
      case 4:
        return ((Pin == 0) || ((mPinControl[Pin] & 3) == 3)) ? 1 : 0;
      case 8:
        return mPinInt[Pin];
      case 12:
        return mPinStatus[Pin];
    }
  }

  return 0;
}

VOID
MockWrite (
  IN UINTN   Address,
  IN UINT32  Value
  )
{
  UINTN  Pin;
  UINT8  Byte;

  switch (Address) {
    case 0x01E50100:
      mEnable = Value;
      return;
    case 0x01E50108:
      mStatus &= ~Value;
      return;
    case 0x01E50010:
      mData = Value;
      return;
    case 0x01E50000:
      Byte = (UINT8)mData;
      MockSpmi ((Value >> 4) & 0xFF, &Byte, TRUE);
      return;
    case 0x03E00000 + 5 * 0x80:
      MockSpmi ((Value >> 4) & 0xFF, &Byte, FALSE);
      mData = Byte;
      return;
  }

  Pin = MockPin (Address);
  if (Pin < 4) {
    switch (Address & 0xFFF) {
      case 0:
        if ((((Value ^ mPinControl[Pin]) & 2) != 0) && (mPinInt[Pin] == 0x7D)) {
          mPinStatus[Pin] = 1;
        }

        mPinControl[Pin] = Value;
        return;
      case 8:
        mPinInt[Pin] = Value;
        return;
      case 12:
        mPinStatus[Pin] = Value;
        return;
    }
  }
}

#endif
