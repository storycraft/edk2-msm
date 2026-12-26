/** @file
  USB host mode of the tf2 board.

  The board has one USB controller. It is connected to the micro-B port (EDL, fastboot,
  adb), or to an internal hub with the USB ports and the network chip. 5 V on the micro-B
  port, from a PC, means device mode. Without it the controller is a host. Android does
  the same: gpio-usbdetect reads GPIO 9 of the PM6125, high = cable.

  Nothing is touched before the menu opens, so a plain start of Android is not affected.
**/
#include "UsbHostDxe.h"

EFI_GUID  mUsbConfigGuid = {
  0xe722b03f, 0xb250, 0x42ce, { 0x8e, 0xbd, 0x5b, 0xd5, 0x18, 0x12, 0xd0, 0x37 }
};
EFI_GUID  mSpmiGuid = {
  0xfa5f306b, 0xf47d, 0x4ac4, { 0xa4, 0x7d, 0x88, 0x2f, 0x82, 0x04, 0xec, 0x30 }
};
//
// fastboot.efi and the Android boot loader signal it to start the stock device mode.
//
STATIC EFI_GUID  mInitUsbControllerGuid = {
  0x1c0cffce, 0xfc8d, 0x4e44, { 0x8c, 0x78, 0x9c, 0x9e, 0x5b, 0x53, 0x0d, 0x36 }
};
STATIC EFI_GUID  mTf2UsbHostGuid = TF2_USB_HOST_PROTOCOL_GUID;

#define GCTL_ROLE_MASK  0x3000
#define GCTL_ROLE_HOST  0x1000
#define GCC_USB_GDSC    REG (0x0141A004)
#define GDSC_ON         BIT31

//
// GPIO 9 of the PM6125: input, 30 uA pull-up, supply 1, as in the device tree.
//
#define CABLE_GPIO         0xC800
#define CABLE_GPIO_STATUS  (CABLE_GPIO + 0x08)

//
// The SMMU decides if the controller can reach memory.
//
#define SMMU_BASE        0x0C600000
#define SMMU_IDR0        REG (SMMU_BASE + 0x20)
#define SMMU_IDR1        REG (SMMU_BASE + 0x24)
#define SMMU_SMR(Index)  REG (SMMU_BASE + 0x800 + (Index) * 4)
#define SMMU_S2CR(Index) REG (SMMU_BASE + 0xC00 + (Index) * 4)
#define SMMU_USB_STREAM  0x120

//
// "hub-en-gpios" (14) and "vbus_int_default" (35, 89) of the device tree. Android keeps
// all three high. The pins are split over register blocks: a write to a pin in the wrong
// block crashes the board.
//
#define TLMM_WEST       0x00500000
#define TLMM_EAST       0x00D00000
#define PIN_14          (TLMM_WEST + 14 * 0x1000)
#define PIN_35          (TLMM_EAST + 35 * 0x1000)
#define PIN_89          (TLMM_WEST + 89 * 0x1000)
#define PIN_OUTPUT      0x200           // GPIO, output, no pull, 2 mA
#define PIN_OUTPUT_8MA  0x2C3           // GPIO, output, pull-up, 8 mA
#define PIN_HIGH        BIT1

//
// The enable registers (bit 0) of the clocks of the controller and its PHY.
//
STATIC CONST UINT32  mClocks[] = {
  0x0141A010, 0x0141A014, 0x0141A018, 0x0141A054, 0x0141A058, 0x0141A080, 0x0141A084, 0x0141D008
};
STATIC UINT32        mClockState[ARRAY_SIZE (mClocks)];

#pragma pack (1)
typedef struct {
  VENDOR_DEVICE_PATH          Vendor;
  EFI_DEVICE_PATH_PROTOCOL    End;
} USB_HOST_PATH;
#pragma pack ()

STATIC USB_HOST_PATH  mPath = {
  {
    { HARDWARE_DEVICE_PATH,  HW_VENDOR_DP, { sizeof (VENDOR_DEVICE_PATH), 0 } },
    TF2_USB_HOST_PROTOCOL_GUID
  },
  { END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE, { sizeof (EFI_DEVICE_PATH_PROTOCOL), 0 } }
};

//
// The volume of the Android boot loader, see RegisterAndroid in PlatformBm.c.
//
STATIC CONST EFI_GUID  mAndroidVolume = {
  0x046fae99, 0xcf2e, 0x49ed, { 0xa6, 0xa8, 0xa1, 0x48, 0x8b, 0x7e, 0x80, 0xd3 }
};

#define POLL_INTERVAL  EFI_TIMER_PERIOD_MILLISECONDS (250)

STATIC STOCK_USB_CONFIG  *mUsb;
STATIC STOCK_SPMI        *mSpmi;
STATIC EFI_HANDLE        mHandle;
STATIC EFI_EVENT         mPollEvent;
STATIC EFI_EVENT         mKeepEvent;
STATIC TF2_USB_MODE      mMode;
STATIC TF2_USB_STATE     mState;
STATIC BOOLEAN           mLastRead;
STATIC BOOLEAN           mTried;
STATIC UINTN             mSmmuBank;

/**
  Give the controller plain access to memory. The stock firmware gives it a translation
  that only knows the buffers of its own drivers. The bank belongs to USB alone.
**/
STATIC
VOID
SmmuOpen (
  VOID
  )
{
  UINT32  Count;
  UINT32  Index;
  UINT32  Match;
  UINT32  Id;
  UINT32  Action;
  UINTN   Bank;

  Count = MmioRead32 (SMMU_IDR0) & 0xFF;
  for (Index = 0; Index < Count; Index++) {
    Match = MmioRead32 (SMMU_SMR (Index));
    if (((Match & BIT31) != 0) && (((Match ^ SMMU_USB_STREAM) & ~(Match >> 16) & 0x7FFF) == 0)) {
      break;
    }
  }

  if (Index == Count) {
    return;
  }

  Action = MmioRead32 (SMMU_S2CR (Index));
  if (((Action >> 16) & 3) != 0) {
    return;
  }

  Id   = MmioRead32 (SMMU_IDR1);
  Bank = REG (SMMU_BASE + (((UINTN)1 << (((Id >> 28) & 7) + 1)) + (Action & 0x7F)) * (((Id & BIT31) != 0) ? SIZE_64KB : SIZE_4KB));
  if ((MmioRead32 (Bank) & BIT0) != 0) {
    MmioAnd32 (Bank, ~(UINT32)BIT0);
    MemoryFence ();
    MmioRead32 (Bank);
    mSmmuBank = Bank;
  }
}

/**
  Give the stock device driver its translation back.
**/
STATIC
VOID
SmmuRestore (
  VOID
  )
{
  if (mSmmuBank != 0) {
    MmioOr32 (mSmmuBank, BIT0);
    MemoryFence ();
    MmioRead32 (mSmmuBank);
    mSmmuBank = 0;
  }
}

STATIC
VOID
PinHigh (
  IN UINTN   Pin,
  IN UINT32  Config
  )
{
  MmioWrite32 (REG (Pin + 4), PIN_HIGH);
  MmioWrite32 (REG (Pin), Config);
}

/**
  Set up the pin that sees the 5 V of a cable, the way Android does.
**/
STATIC
VOID
CablePrepare (
  VOID
  )
{
  STATIC CONST UINT8  Setup[][2] = {
    { 0x40, 0x00 },     // input
    { 0x41, 0x01 },     // supply
    { 0x42, 0x00 },     // pull-up, 30 uA
    { 0x46, 0x80 }      // on
  };
  UINT32              Index;
  UINT8               Value;

  if (mSpmi == NULL) {
    return;
  }

  for (Index = 0; Index < ARRAY_SIZE (Setup); Index++) {
    Value = Setup[Index][1];
    if (mSpmi->Write (mSpmi, 0, 0, CABLE_GPIO + Setup[Index][0], &Value, 1) != 0) {
      mSpmi = NULL;
      return;
    }
  }

  gBS->Stall (1000);
}

/**
  Look for a cable. A change counts when two reads in a row see it.
**/
STATIC
VOID
CableRead (
  IN BOOLEAN  Now
  )
{
  UINT8    Value;
  UINT32   Done;
  BOOLEAN  Cable;

  mState.CableKnown = (mSpmi != NULL) && (mSpmi->Read (mSpmi, 0, 0, CABLE_GPIO_STATUS, &Value, 1, &Done) == 0);
  if (!mState.CableKnown) {
    return;
  }

  Cable = (Value & BIT0) != 0;
  if ((Now || (Cable == mLastRead)) && (Cable != mState.Cable)) {
    mState.Cable = Cable;
    mTried       = FALSE;
  }

  mLastRead = Cable;
}

STATIC
EFI_STATUS
HostStop (
  VOID
  )
{
  EFI_STATUS  Status;

  Status = gBS->DisconnectController (mHandle, NULL, NULL);
  if (EFI_ERROR (Status) && (Status != EFI_NOT_FOUND)) {
    return Status;
  }

  Status = gBS->UninstallMultipleProtocolInterfaces (
                  mHandle,
                  &gEfiDevicePathProtocolGuid,
                  &mPath,
                  &gEfiPciIoProtocolGuid,
                  &mUsbPci,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mHandle     = NULL;
  mState.Host = FALSE;
  SmmuRestore ();
  return mUsb->ConfigUsb (mUsb, USB_MODE_DEVICE, 0);
}

STATIC
EFI_STATUS
HostStart (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT32      Index;

  Status = mUsb->ConfigUsb (mUsb, USB_MODE_HOST, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if ((MmioRead32 (GCC_USB_GDSC) & GDSC_ON) == 0) {
    return EFI_NOT_READY;
  }

  PinHigh (PIN_35, PIN_OUTPUT);
  PinHigh (PIN_89, PIN_OUTPUT);
  PinHigh (PIN_14, PIN_OUTPUT_8MA);
  SmmuOpen ();
  for (Index = 0; Index < ARRAY_SIZE (mClocks); Index++) {
    mClockState[Index] = MmioRead32 (REG (mClocks[Index]));
  }

  Status = gBS->InstallMultipleProtocolInterfaces (
                  &mHandle,
                  &gEfiDevicePathProtocolGuid,
                  &mPath,
                  &gEfiPciIoProtocolGuid,
                  &mUsbPci,
                  NULL
                  );
  if (EFI_ERROR (Status)) {
    SmmuRestore ();
    return Status;
  }

  mState.Host = TRUE;
  Status      = gBS->ConnectController (mHandle, NULL, NULL, TRUE);
  if (EFI_ERROR (Status)) {
    HostStop ();
  }

  return Status;
}

/**
  Bring the controller into the mode that is wanted now. A failed switch is tried again
  when the cable or the wanted mode changes.
**/
STATIC
VOID
Update (
  VOID
  )
{
  BOOLEAN  Want;

  if ((mMode == Tf2UsbIdle) || (mUsb == NULL)) {
    return;
  }

  Want = (mMode == Tf2UsbHost) || ((mMode == Tf2UsbAuto) && !(mState.CableKnown && mState.Cable));
  if ((Want == mState.Host) || mTried) {
    return;
  }

  mTried        = TRUE;
  mState.Status = Want ? HostStart () : HostStop ();
  if (!EFI_ERROR (mState.Status)) {
    mTried = FALSE;
  }
}

STATIC
VOID
EFIAPI
Poll (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  CableRead (FALSE);
  Update ();
}

STATIC
EFI_STATUS
EFIAPI
SetMode (
  IN TF2_USB_MODE  Mode
  );

/**
  Somebody starts the stock device mode. The controller has to be free before that. The
  handler of the stock driver was registered earlier, so it runs after this one.
**/
STATIC
VOID
EFIAPI
DeviceModeWanted (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mMode != Tf2UsbIdle) {
    SetMode (Tf2UsbDevice);
  }
}

/**
  Runs after all drivers have shut down. Windows has no driver for the clocks, the PHY and
  the SMMU of this board, so they have to stay on. Its xHCI driver resets the controller.
**/
STATIC
VOID
EFIAPI
Keep (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  UINT32  Index;

  if ((MmioRead32 (GCC_USB_GDSC) & GDSC_ON) == 0) {
    //
    // The controller lost its power and state. Do not touch it.
    //
    return;
  }

  for (Index = 0; Index < ARRAY_SIZE (mClocks); Index++) {
    if ((mClockState[Index] & BIT0) != 0) {
      MmioOr32 (REG (mClocks[Index]), BIT0);
    }
  }

  MemoryFence ();
  if ((MmioRead32 (USB_GCTL) & GCTL_ROLE_MASK) != GCTL_ROLE_HOST) {
    MmioAndThenOr32 (USB_GCTL, ~(UINT32)GCTL_ROLE_MASK, GCTL_ROLE_HOST);
  }

  SmmuOpen ();
}

STATIC
VOID
EFIAPI
ExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  gBS->SetTimer (mPollEvent, TimerCancel, 0);
  if (mState.Host) {
    gBS->SignalEvent (mKeepEvent);
  }
}

/**
  Android gets the port the way the stock firmware leaves it.
**/
STATIC
VOID
EFIAPI
ReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  STATIC UINT8  Option[512];
  CHAR16        Name[] = L"Boot0000";
  UINT16        Current;
  UINTN         Size;
  UINTN         Index;

  if (mMode != Tf2UsbAuto) {
    return;
  }

  Size = sizeof (Current);
  if (EFI_ERROR (gRT->GetVariable (L"BootCurrent", &gEfiGlobalVariableGuid, NULL, &Size, &Current))) {
    return;
  }

  for (Index = 0; Index < 4; Index++) {
    Name[4 + Index] = L"0123456789ABCDEF"[(Current >> (12 - 4 * Index)) & 0xF];
  }

  Size = sizeof (Option);
  if (EFI_ERROR (gRT->GetVariable (Name, &gEfiGlobalVariableGuid, NULL, &Size, Option))) {
    return;
  }

  for (Index = 0; Index + sizeof (EFI_GUID) <= Size; Index++) {
    if (CompareMem (Option + Index, &mAndroidVolume, sizeof (EFI_GUID)) == 0) {
      SetMode (Tf2UsbDevice);
      return;
    }
  }
}

/**
  Find the stock drivers and register the handlers, once.
**/
STATIC
EFI_STATUS
Open (
  VOID
  )
{
  STATIC BOOLEAN  Done;
  EFI_STATUS      Status;
  EFI_EVENT       Event;

  if (Done) {
    return EFI_SUCCESS;
  }

 #ifdef TF2_QEMU_TEST
  Status = TestPrepare ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

 #endif
  Status = gBS->LocateProtocol (&mUsbConfigGuid, NULL, (VOID **)&mUsb);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (mUsb->Revision != STOCK_USB_REVISION) {
    return EFI_INCOMPATIBLE_VERSION;
  }

  Status = gBS->LocateProtocol (&mSpmiGuid, NULL, (VOID **)&mSpmi);
  if (EFI_ERROR (Status) || (mSpmi->Revision != STOCK_SPMI_REVISION)) {
    mSpmi = NULL;
  }

  Status = UsbPciInit ();
  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK, Poll, NULL, &mPollEvent);
  }

  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEvent (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, Keep, NULL, &mKeepEvent);
  }

  if (!EFI_ERROR (Status)) {
    Status = gBS->CreateEvent (EVT_SIGNAL_EXIT_BOOT_SERVICES, TPL_CALLBACK, ExitBootServices, NULL, &Event);
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }

  gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, DeviceModeWanted, NULL, &mInitUsbControllerGuid, &Event);
  gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, ReadyToBoot, NULL, &gEfiEventReadyToBootGuid, &Event);
  CablePrepare ();
  Done = TRUE;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
SetMode (
  IN TF2_USB_MODE  Mode
  )
{
  EFI_TPL     Tpl;
  EFI_STATUS  Status;

  Tpl    = gBS->RaiseTPL (TPL_CALLBACK);
  Status = Open ();
  if (EFI_ERROR (Status)) {
    mState.Status = Status;
    gBS->RestoreTPL (Tpl);
    return Status;
  }

  mMode         = Mode;
  mTried        = FALSE;
  mState.Status = EFI_SUCCESS;
  CableRead (TRUE);
  Update ();
  Status = mState.Status;
  gBS->SetTimer (mPollEvent, (Mode == Tf2UsbIdle) ? TimerCancel : TimerPeriodic, POLL_INTERVAL);
  gBS->RestoreTPL (Tpl);
  return Status;
}

STATIC
VOID
EFIAPI
GetState (
  OUT TF2_USB_STATE  *State
  )
{
  CopyMem (State, &mState, sizeof (*State));
}

STATIC TF2_USB_HOST_PROTOCOL  mProtocol = { SetMode, GetState };

EFI_STATUS
EFIAPI
UsbHostEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  return gBS->InstallMultipleProtocolInterfaces (&ImageHandle, &mTf2UsbHostGuid, &mProtocol, NULL);
}
