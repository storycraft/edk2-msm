/** @file
  Implementation for PlatformBootManagerLib library class interfaces.

  Copyright (C) 2015-2016, Red Hat, Inc.
  Copyright (c) 2014 - 2019, ARM Ltd. All rights reserved.<BR>
  Copyright (c) 2004 - 2018, Intel Corporation. All rights reserved.<BR>
  Copyright (c) 2016, Linaro Ltd. All rights reserved.<BR>

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <Guid/EventGroup.h>
#include <Guid/SerialPortLibVendor.h>
#include <Guid/TtyTerm.h>
#include <IndustryStandard/Pci22.h>
#include <Library/BootLogoLib.h>
#include <Library/CapsuleLib.h>
#include <Library/DevicePathLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#include <Library/MsPlatformDevicesLib.h>

#include <Protocol/DevicePath.h>
#include <Protocol/EsrtManagement.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/PciIo.h>
#include <Protocol/PciRootBridgeIo.h>
#include <Protocol/PlatformBootManager.h>

#include "PlatformBm.h"

#include "../../Include/Tf2Abl.h"

VOID XblLogInstall(VOID); // XblLog.c

/**
  TRUE if the XBL has our old boot menu and started this one. It then already did what must
  happen only once.
**/
STATIC BOOLEAN MenuXbl(VOID)
{
  STATIC EFI_GUID   Guid = TF2_ABL_PROTOCOL_GUID;
  TF2_ABL_PROTOCOL *Abl;

  return !EFI_ERROR(gBS->LocateProtocol(&Guid, NULL, (VOID **)&Abl)) &&
         Abl->MenuXbl;
}

#define DP_NODE_LEN(Type)                                                      \
  {                                                                            \
    (UINT8)sizeof(Type), (UINT8)(sizeof(Type) >> 8)                            \
  }

#pragma pack(1)
typedef struct {
  VENDOR_DEVICE_PATH         SerialDxe;
  UART_DEVICE_PATH           Uart;
  VENDOR_DEFINED_DEVICE_PATH TermType;
  EFI_DEVICE_PATH_PROTOCOL   End;
} PLATFORM_SERIAL_CONSOLE;
#pragma pack()

STATIC PLATFORM_SERIAL_CONSOLE mSerialConsole = {
    //
    // VENDOR_DEVICE_PATH SerialDxe
    //
    {{HARDWARE_DEVICE_PATH, HW_VENDOR_DP, DP_NODE_LEN(VENDOR_DEVICE_PATH)},
     EDKII_SERIAL_PORT_LIB_VENDOR_GUID},

    //
    // UART_DEVICE_PATH Uart
    //
    {
        {MESSAGING_DEVICE_PATH, MSG_UART_DP, DP_NODE_LEN(UART_DEVICE_PATH)},
        0,                                     // Reserved
        FixedPcdGet64(PcdUartDefaultBaudRate), // BaudRate
        FixedPcdGet8(PcdUartDefaultDataBits),  // DataBits
        FixedPcdGet8(PcdUartDefaultParity),    // Parity
        FixedPcdGet8(PcdUartDefaultStopBits)   // StopBits
    },

    //
    // VENDOR_DEFINED_DEVICE_PATH TermType
    //
    {
        {MESSAGING_DEVICE_PATH, MSG_VENDOR_DP,
         DP_NODE_LEN(VENDOR_DEFINED_DEVICE_PATH)}
        //
        // Guid to be filled in dynamically
        //
    },

    //
    // EFI_DEVICE_PATH_PROTOCOL End
    //
    {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE,
     DP_NODE_LEN(EFI_DEVICE_PATH_PROTOCOL)}};

#pragma pack(1)
typedef struct {
  USB_CLASS_DEVICE_PATH    Keyboard;
  EFI_DEVICE_PATH_PROTOCOL End;
} PLATFORM_USB_KEYBOARD;
#pragma pack()

STATIC PLATFORM_USB_KEYBOARD mUsbKeyboard = {
    //
    // USB_CLASS_DEVICE_PATH Keyboard
    //
    {
        {MESSAGING_DEVICE_PATH, MSG_USB_CLASS_DP,
         DP_NODE_LEN(USB_CLASS_DEVICE_PATH)},
        0xFFFF, // VendorId: any
        0xFFFF, // ProductId: any
        3,      // DeviceClass: HID
        1,      // DeviceSubClass: boot
        1       // DeviceProtocol: keyboard
    },

    //
    // EFI_DEVICE_PATH_PROTOCOL End
    //
    {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE,
     DP_NODE_LEN(EFI_DEVICE_PATH_PROTOCOL)}};

/**
  Check if the handle satisfies a particular condition.

  @param[in] Handle      The handle to check.
  @param[in] ReportText  A caller-allocated string passed in for reporting
                         purposes. It must never be NULL.

  @retval TRUE   The condition is satisfied.
  @retval FALSE  Otherwise. This includes the case when the condition could not
                 be fully evaluated due to an error.
**/
typedef BOOLEAN(EFIAPI *FILTER_FUNCTION)(
    IN EFI_HANDLE Handle, IN CONST CHAR16 *ReportText);

/**
  Process a handle.

  @param[in] Handle      The handle to process.
  @param[in] ReportText  A caller-allocated string passed in for reporting
                         purposes. It must never be NULL.
**/
typedef VOID(EFIAPI *CALLBACK_FUNCTION)(
    IN EFI_HANDLE Handle, IN CONST CHAR16 *ReportText);

/**
  Locate all handles that carry the specified protocol, filter them with a
  callback function, and pass each handle that passes the filter to another
  callback.

  @param[in] ProtocolGuid  The protocol to look for.

  @param[in] Filter        The filter function to pass each handle to. If this
                           parameter is NULL, then all handles are processed.

  @param[in] Process       The callback function to pass each handle to that
                           clears the filter.
**/
STATIC
VOID FilterAndProcess(
    IN EFI_GUID *ProtocolGuid, IN FILTER_FUNCTION Filter OPTIONAL,
    IN CALLBACK_FUNCTION Process)
{
  EFI_STATUS  Status;
  EFI_HANDLE *Handles;
  UINTN       NoHandles;
  UINTN       Idx;

  Status = gBS->LocateHandleBuffer(
      ByProtocol, ProtocolGuid, NULL /* SearchKey */, &NoHandles, &Handles);
  if (EFI_ERROR(Status)) {
    //
    // This is not an error, just an informative condition.
    //
    DEBUG((EFI_D_VERBOSE, "%a: %g: %r\n", __FUNCTION__, ProtocolGuid, Status));
    return;
  }

  ASSERT(NoHandles > 0);
  for (Idx = 0; Idx < NoHandles; ++Idx) {
    CHAR16 *      DevicePathText;
    STATIC CHAR16 Fallback[] = L"<device path unavailable>";

    //
    // The ConvertDevicePathToText() function handles NULL input transparently.
    //
    DevicePathText = ConvertDevicePathToText(
        DevicePathFromHandle(Handles[Idx]),
        FALSE, // DisplayOnly
        FALSE  // AllowShortcuts
    );
    if (DevicePathText == NULL) {
      DevicePathText = Fallback;
    }

    if (Filter == NULL || Filter(Handles[Idx], DevicePathText)) {
      Process(Handles[Idx], DevicePathText);
    }

    if (DevicePathText != Fallback) {
      FreePool(DevicePathText);
    }
  }
  gBS->FreePool(Handles);
}

/**
  This FILTER_FUNCTION checks if a handle corresponds to a PCI display device.
**/
STATIC
BOOLEAN
EFIAPI
IsPciDisplay(IN EFI_HANDLE Handle, IN CONST CHAR16 *ReportText)
{
  EFI_STATUS           Status;
  EFI_PCI_IO_PROTOCOL *PciIo;
  PCI_TYPE00           Pci;

  Status = gBS->HandleProtocol(Handle, &gEfiPciIoProtocolGuid, (VOID **)&PciIo);
  if (EFI_ERROR(Status)) {
    //
    // This is not an error worth reporting.
    //
    return FALSE;
  }

  Status = PciIo->Pci.Read(
      PciIo, EfiPciIoWidthUint32, 0 /* Offset */, sizeof Pci / sizeof(UINT32),
      &Pci);
  if (EFI_ERROR(Status)) {
    DEBUG((EFI_D_ERROR, "%a: %s: %r\n", __FUNCTION__, ReportText, Status));
    return FALSE;
  }

  return IS_PCI_DISPLAY(&Pci);
}

/**
  This CALLBACK_FUNCTION attempts to connect a handle non-recursively, asking
  the matching driver to produce all first-level child handles.
**/
STATIC
VOID EFIAPI Connect(IN EFI_HANDLE Handle, IN CONST CHAR16 *ReportText)
{
  EFI_STATUS Status;

  Status = gBS->ConnectController(
      Handle, // ControllerHandle
      NULL,   // DriverImageHandle
      NULL,   // RemainingDevicePath -- produce all children
      FALSE   // Recursive
  );
  DEBUG(
      (EFI_ERROR(Status) ? EFI_D_ERROR : EFI_D_VERBOSE, "%a: %s: %r\n",
       __FUNCTION__, ReportText, Status));
}

/**
  This CALLBACK_FUNCTION retrieves the EFI_DEVICE_PATH_PROTOCOL from the
  handle, and adds it to ConOut and ErrOut.
**/
STATIC
VOID EFIAPI AddOutput(IN EFI_HANDLE Handle, IN CONST CHAR16 *ReportText)
{
  EFI_STATUS                Status;
  EFI_DEVICE_PATH_PROTOCOL *DevicePath;

  DevicePath = DevicePathFromHandle(Handle);
  if (DevicePath == NULL) {
    DEBUG(
        (EFI_D_ERROR, "%a: %s: handle %p: device path not found\n",
         __FUNCTION__, ReportText, Handle));
    return;
  }

  Status = EfiBootManagerUpdateConsoleVariable(ConOut, DevicePath, NULL);
  if (EFI_ERROR(Status)) {
    DEBUG(
        (EFI_D_ERROR, "%a: %s: adding to ConOut: %r\n", __FUNCTION__,
         ReportText, Status));
    return;
  }

  Status = EfiBootManagerUpdateConsoleVariable(ErrOut, DevicePath, NULL);
  if (EFI_ERROR(Status)) {
    DEBUG(
        (EFI_D_ERROR, "%a: %s: adding to ErrOut: %r\n", __FUNCTION__,
         ReportText, Status));
    return;
  }

  DEBUG(
      (EFI_D_VERBOSE, "%a: %s: added to ConOut and ErrOut\n", __FUNCTION__,
       ReportText));
}

#if defined(ENABLE_SIMPLE_INIT) || defined(ENABLE_LINUX_SIMPLE_MASS_STORAGE)
STATIC
UINT16
PlatformRegisterFvBootOption(
    CONST EFI_GUID *FileGuid, CHAR16 *Description, UINT32 Attributes)
{
  EFI_STATUS                        Status;
  INTN                              OptionIndex;
  EFI_BOOT_MANAGER_LOAD_OPTION      NewOption;
  EFI_BOOT_MANAGER_LOAD_OPTION *    BootOptions;
  UINTN                             BootOptionCount;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH FileNode;
  EFI_LOADED_IMAGE_PROTOCOL *       LoadedImage;
  EFI_DEVICE_PATH_PROTOCOL *        DevicePath;
  UINT16                            OptionNumber;

  Status = gBS->HandleProtocol(
      gImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&LoadedImage);
  ASSERT_EFI_ERROR(Status);

  EfiInitializeFwVolDevicepathNode(&FileNode, FileGuid);
  DevicePath = DevicePathFromHandle(LoadedImage->DeviceHandle);
  ASSERT(DevicePath != NULL);
  DevicePath =
      AppendDevicePathNode(DevicePath, (EFI_DEVICE_PATH_PROTOCOL *)&FileNode);
  ASSERT(DevicePath != NULL);

  Status = EfiBootManagerInitializeLoadOption(
      &NewOption, LoadOptionNumberUnassigned, LoadOptionTypeBoot, Attributes,
      Description, DevicePath, NULL, 0);
  ASSERT_EFI_ERROR(Status);
  FreePool(DevicePath);

  BootOptions =
      EfiBootManagerGetLoadOptions(&BootOptionCount, LoadOptionTypeBoot);

  OptionIndex =
      EfiBootManagerFindLoadOption(&NewOption, BootOptions, BootOptionCount);

  if (OptionIndex == -1) {
    Status = EfiBootManagerAddLoadOptionVariable(&NewOption, MAX_UINTN);
    ASSERT_EFI_ERROR(Status);
  }
  OptionNumber = NewOption.OptionNumber;
  EfiBootManagerFreeLoadOption(&NewOption);
  EfiBootManagerFreeLoadOptions(BootOptions, BootOptionCount);
  return OptionNumber;
}
#endif

/**
  Delete saved boot options that point to an application we no longer ship.
**/
STATIC VOID RemoveFvBootOption(CONST EFI_GUID *FileGuid)
{
  EFI_BOOT_MANAGER_LOAD_OPTION *Options;
  EFI_DEVICE_PATH_PROTOCOL     *Node;
  EFI_GUID                     *NodeGuid;
  UINTN                         Count;

  Options = EfiBootManagerGetLoadOptions(&Count, LoadOptionTypeBoot);
  for (UINTN Index = 0; Index < Count; Index++) {
    for (Node = Options[Index].FilePath; !IsDevicePathEnd(Node);
         Node = NextDevicePathNode(Node)) {
      NodeGuid = EfiGetNameGuidFromFwVolDevicePathNode(
          (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)Node);
      if (NodeGuid != NULL && CompareGuid(NodeGuid, FileGuid)) {
        EfiBootManagerDeleteLoadOptionVariable(
            Options[Index].OptionNumber, LoadOptionTypeBoot);
        break;
      }
    }
  }
  EfiBootManagerFreeLoadOptions(Options, Count);
}

STATIC
VOID GetPlatformOptions(VOID)
{
  EFI_STATUS                      Status;
  EFI_BOOT_MANAGER_LOAD_OPTION *  CurrentBootOptions;
  EFI_BOOT_MANAGER_LOAD_OPTION *  BootOptions;
  EFI_INPUT_KEY *                 BootKeys;
  PLATFORM_BOOT_MANAGER_PROTOCOL *PlatformBootManager;
  UINTN                           CurrentBootOptionCount;
  UINTN                           Index;
  UINTN                           BootCount;

  Status = gBS->LocateProtocol(
      &gPlatformBootManagerProtocolGuid, NULL, (VOID **)&PlatformBootManager);
  if (EFI_ERROR(Status)) {
    return;
  }
  Status = PlatformBootManager->GetPlatformBootOptionsAndKeys(
      &BootCount, &BootOptions, &BootKeys);
  if (EFI_ERROR(Status)) {
    return;
  }
  //
  // Fetch the existent boot options. If there are none, CurrentBootCount
  // will be zeroed.
  //
  CurrentBootOptions =
      EfiBootManagerGetLoadOptions(&CurrentBootOptionCount, LoadOptionTypeBoot);
  //
  // Process the platform boot options.
  //
  for (Index = 0; Index < BootCount; Index++) {
    INTN  Match;
    UINTN BootOptionNumber;

    //
    // If there are any preexistent boot options, and the subject platform boot
    // option is already among them, then don't try to add it. Just get its
    // assigned boot option number so we can associate a hotkey with it. Note
    // that EfiBootManagerFindLoadOption() deals fine with (CurrentBootOptions
    // == NULL) if (CurrentBootCount == 0).
    //
    Match = EfiBootManagerFindLoadOption(
        &BootOptions[Index], CurrentBootOptions, CurrentBootOptionCount);
    if (Match >= 0) {
      BootOptionNumber = CurrentBootOptions[Match].OptionNumber;
    }
    else {
      //
      // Add the platform boot options as a new one, at the end of the boot
      // order. Note that if the platform provided this boot option with an
      // unassigned option number, then the below function call will assign a
      // number.
      //
      Status =
          EfiBootManagerAddLoadOptionVariable(&BootOptions[Index], MAX_UINTN);
      if (EFI_ERROR(Status)) {
        DEBUG(
            (DEBUG_ERROR, "%a: failed to register \"%s\": %r\n", __FUNCTION__,
             BootOptions[Index].Description, Status));
        continue;
      }
      BootOptionNumber = BootOptions[Index].OptionNumber;
    }

    //
    // Register a hotkey with the boot option, if requested.
    //
    if (BootKeys[Index].UnicodeChar == L'\0') {
      continue;
    }

    Status = EfiBootManagerAddKeyOptionVariable(
        NULL, BootOptionNumber, 0, &BootKeys[Index], NULL);
    if (EFI_ERROR(Status)) {
      DEBUG(
          (DEBUG_ERROR, "%a: failed to register hotkey for \"%s\": %r\n",
           __FUNCTION__, BootOptions[Index].Description, Status));
    }
  }
  EfiBootManagerFreeLoadOptions(CurrentBootOptions, CurrentBootOptionCount);
  EfiBootManagerFreeLoadOptions(BootOptions, BootCount);
  FreePool(BootKeys);
}

/**
  Remove outputs without a display (the stock SimpleTextInOutSerial, 80x25 only)
  from ConOut and ErrOut. ConSplitterDxe only offers modes that every output in
  both lists supports, because the display is in both.
**/
STATIC VOID DropTextOnlyOutputs(VOID)
{
  EFI_HANDLE               *Handles;
  UINTN                     Count;
  EFI_DEVICE_PATH_PROTOCOL *Path;
  VOID                     *Gop;

  if (EFI_ERROR(gBS->LocateHandleBuffer(
          ByProtocol, &gEfiSimpleTextOutProtocolGuid, NULL, &Count,
          &Handles))) {
    return;
  }
  for (UINTN Index = 0; Index < Count; Index++) {
    Path = DevicePathFromHandle(Handles[Index]);
    if (Path != NULL &&
        EFI_ERROR(gBS->HandleProtocol(
            Handles[Index], &gEfiGraphicsOutputProtocolGuid, &Gop))) {
      EfiBootManagerUpdateConsoleVariable(ConOut, NULL, Path);
      EfiBootManagerUpdateConsoleVariable(ErrOut, NULL, Path);
    }
  }
  FreePool(Handles);
}

VOID SetAblVariable(CHAR16 *Name, UINT64 Value)
{
  // gQcomTokenSpaceGuid, same attributes as the stock QcomBds.
  STATIC EFI_GUID Guid = {
      0x882f8c2b, 0x9646, 0x435f, {0x8d, 0xe5, 0xf2, 0x08, 0xff, 0x80, 0xc1, 0xbd}};
  EFI_STATUS Status;

  Status = gRT->SetVariable(
      Name, &Guid, EFI_VARIABLE_BOOTSERVICE_ACCESS, sizeof(Value), &Value);
  if (EFI_ERROR(Status)) {
    Print(L"    %s: %r\n", Name, Status);
  }
}

/**
  Offer the stock Android boot loader (ABL) as the first boot option.

  The option starts our AblEntry a second time, which then starts the stock
  LinuxLoader. Set the variables that it reads, like QcomBds did.
**/
STATIC VOID RegisterAndroid(VOID)
{
  STATIC EFI_GUID HwioGuid = {
      0x9e61de7c, 0x9927, 0x4f28, {0x9f, 0x3d, 0x32, 0x07, 0x05, 0xd8, 0x18, 0x01}};
  STATIC struct {
    MEDIA_FW_VOL_DEVICE_PATH          Volume;
    MEDIA_FW_VOL_FILEPATH_DEVICE_PATH File;
    EFI_DEVICE_PATH_PROTOCOL          End;
  } Path = {
      {{MEDIA_DEVICE_PATH, MEDIA_PIWG_FW_VOL_DP,
        DP_NODE_LEN(MEDIA_FW_VOL_DEVICE_PATH)},
       {0x046fae99, 0xcf2e, 0x49ed, {0xa6, 0xa8, 0xa1, 0x48, 0x8b, 0x7e, 0x80, 0xd3}}},
      {{MEDIA_DEVICE_PATH, MEDIA_PIWG_FW_FILE_DP,
        DP_NODE_LEN(MEDIA_FW_VOL_FILEPATH_DEVICE_PATH)},
       {0xf536d559, 0x459f, 0x48fa, {0x8b, 0xbc, 0x43, 0xb5, 0x54, 0xec, 0xae, 0x8d}}},
      {END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE,
       DP_NODE_LEN(EFI_DEVICE_PATH_PROTOCOL)}};
  struct {
    VOID *Unused;
    EFI_STATUS(EFIAPI *Map)(VOID *This, CONST CHAR8 *Name, UINT64 *Address);
  } * Hwio;
  volatile UINT32             *Imem = (UINT32 *)(UINTN)0x0C125000;
  UINT64                       Address;
  BOOLEAN                      Ufs;
  EFI_BOOT_MANAGER_LOAD_OPTION Option;
  EFI_BOOT_MANAGER_LOAD_OPTION *Options;
  UINTN                        Count;

  // From uefiplat.cfg: SharedIMEMBaseAddr and the "Kernel" region.
  SetAblVariable(L"Shared_IMEM_Base", (UINTN)Imem);
  SetAblVariable(L"KernelBaseAddr", 0x40000000);
  SetAblVariable(L"KernelSize", 0x05700000);
  if (!EFI_ERROR(gBS->LocateProtocol(&HwioGuid, NULL, (VOID **)&Hwio))) {
    if (!EFI_ERROR(Hwio->Map(Hwio, "+SLP_CNTR", &Address))) {
      SetAblVariable(L"MPM2_SLP_CNTR_ADDR", Address);
    }
    // Boot device type left by the boot ROM and SBL1, 8 is UFS.
    Ufs = Imem[0] == 0xC1F8DB40 && Imem[1] >= 3 && Imem[0x50 / 4] == 8;
    if (!EFI_ERROR(Hwio->Map(
            Hwio, Ufs ? "+UFS_MEM_UFS" : "+PERIPH_SS_SDC1_SDCC_SDCC5_HC",
            &Address))) {
      SetAblVariable(L"BootDeviceBaseAddr", Address);
    }
  }

  if (EFI_ERROR(EfiBootManagerInitializeLoadOption(
          &Option, LoadOptionNumberUnassigned, LoadOptionTypeBoot,
          LOAD_OPTION_ACTIVE, L"Android", (EFI_DEVICE_PATH_PROTOCOL *)&Path,
          NULL, 0))) {
    return;
  }
  Options = EfiBootManagerGetLoadOptions(&Count, LoadOptionTypeBoot);
  if (EfiBootManagerFindLoadOption(&Option, Options, Count) == -1) {
    EfiBootManagerAddLoadOptionVariable(&Option, 0);
  }
  EfiBootManagerFreeLoadOption(&Option);
  EfiBootManagerFreeLoadOptions(Options, Count);
}

STATIC
VOID PlatformRegisterOptionsAndKeys(VOID)
{
  EFI_STATUS                   Status;
  EFI_INPUT_KEY                Enter;
  EFI_INPUT_KEY                UP;
  EFI_INPUT_KEY                Down;
  EFI_INPUT_KEY                Esc;
  EFI_BOOT_MANAGER_LOAD_OPTION BootOption;

  GetPlatformOptions();

  //
  // The menu of the XBL images up to v46. If the XBL is a stock one again, its saved
  // option and volume down key are left over, and ours would not get the key. A key
  // whose option is gone does not count.
  //
  if (!MenuXbl()) {
    STATIC CONST EFI_GUID OldMenu = {
        0x462caa21, 0x7614, 0x4503, {0x83, 0x6e, 0x8a, 0xb6, 0xf4, 0x66, 0x23, 0x31}};
    RemoveFvBootOption(&OldMenu);
  }

  //
  // Register the power button as CONTINUE key. It sends SCAN_SUSPEND, and Enter with
  // it on the XBL images up to v46.
  //
  Enter.ScanCode    = SCAN_SUSPEND;
  Enter.UnicodeChar = MenuXbl() ? CHAR_CARRIAGE_RETURN : CHAR_NULL;
  Status            = EfiBootManagerRegisterContinueKeyOption(0, &Enter, NULL);
  ASSERT_EFI_ERROR(Status);

  //
  // Map UP and ESC to Boot Manager Menu or SimpleInitGUI
  //
  UP.ScanCode     = SCAN_UP;
  UP.UnicodeChar  = CHAR_NULL;
  Down.ScanCode    = SCAN_DOWN;
  Down.UnicodeChar = CHAR_NULL;
  Esc.ScanCode    = SCAN_ESC;
  Esc.UnicodeChar = CHAR_NULL;
  Status          = EfiBootManagerGetBootManagerMenu(&BootOption);
  ASSERT_EFI_ERROR(Status);
#ifdef ENABLE_SIMPLE_INIT

  //
  // Register Simple Init GUI APP
  //
  UINT16 OptionSimpleInit = PlatformRegisterFvBootOption(
      &gSimpleInitFileGuid, L"Simple Init", LOAD_OPTION_ACTIVE);
  Status = EfiBootManagerAddKeyOptionVariable(
      NULL, (UINT16)OptionSimpleInit, 0, &UP, NULL);
#else
  Status = EfiBootManagerAddKeyOptionVariable(
      NULL, (UINT16)BootOption.OptionNumber, 0, &UP, NULL);
  ASSERT(Status == EFI_SUCCESS || Status == EFI_ALREADY_STARTED);
  Status = EfiBootManagerAddKeyOptionVariable(
      NULL, (UINT16)BootOption.OptionNumber, 0, &Down, NULL);
#endif
  ASSERT(Status == EFI_SUCCESS || Status == EFI_ALREADY_STARTED);
}

//
// BDS Platform Functions
//
/**
  Do the platform init, can be customized by OEM/IBV
  Possible things that can be done in PlatformBootManagerBeforeConsole:
  > Update console variable: 1. include hot-plug devices;
  >                          2. Clear ConIn and add SOL for AMT
  > Register new Driver#### or Boot####
  > Register new Key####: e.g.: F12
  > Signal ReadyToLock event
  > Authentication action: 1. connect Auth devices;
  >                        2. Identify auto logon user.
**/
VOID EFIAPI PlatformBootManagerBeforeConsole(VOID)
{
  //
  // Signal EndOfDxe PI Event
  //
  if (!MenuXbl()) {
    EfiEventGroupSignal(&gEfiEndOfDxeEventGroupGuid);
  }

  //
  // Dispatch deferred images after EndOfDxe event.
  //
  EfiBootManagerDispatchDeferredImages();

  //
  // Locate the PCI root bridges and make the PCI bus driver connect each,
  // non-recursively. This will produce a number of child handles with PciIo on
  // them.
  //
  FilterAndProcess(&gEfiPciRootBridgeIoProtocolGuid, NULL, Connect);

  //
  // Find all display class PCI devices (using the handles from the previous
  // step), and connect them non-recursively. This should produce a number of
  // child handles with GOPs on them.
  //
  FilterAndProcess(&gEfiPciIoProtocolGuid, IsPciDisplay, Connect);

  //
  // Now add the device path of all handles with GOP on them to ConOut and
  // ErrOut.
  //
  FilterAndProcess(&gEfiGraphicsOutputProtocolGuid, NULL, AddOutput);

  //
  // Add the hardcoded short-form USB keyboard device path to ConIn.
  //
  EfiBootManagerUpdateConsoleVariable(
      ConIn, (EFI_DEVICE_PATH_PROTOCOL *)&mUsbKeyboard, NULL);

  EFI_HANDLE *              handles;
  UINTN                     NoHandles;
  EFI_DEVICE_PATH_PROTOCOL *devicehandle;
  /*CHAR16 *devicepathtxt;*/
  // EfiBootManagerUpdateConsoleVariable(ConIn,
  //  (EFI_DEVICE_PATH_PROTOCOL*)&gQcomKeypadDeviceGuid, NULL);
  // Add every physical text input device (e.g. ButtonsDxe) to ConIn.
  NoHandles = 0;
  handles   = NULL;
  if (!EFI_ERROR(gBS->LocateHandleBuffer(
          ByProtocol, &gEfiSimpleTextInputExProtocolGuid, NULL, &NoHandles,
          &handles))) {
    for (UINTN Index = 0; Index < NoHandles; Index++) {
      devicehandle = DevicePathFromHandle(handles[Index]);
      if (devicehandle != NULL) {
        EfiBootManagerUpdateConsoleVariable(ConIn, devicehandle, NULL);
      }
    }
    FreePool(handles);
  }

  //
  // Add the hardcoded serial console device path to ConIn, ErrOut.
  //
  ASSERT(FixedPcdGet8(PcdDefaultTerminalType) == 4);
  CopyGuid(&mSerialConsole.TermType.Guid, &gEfiTtyTermGuid);

  EfiBootManagerUpdateConsoleVariable(
      ConIn, (EFI_DEVICE_PATH_PROTOCOL *)&mSerialConsole, NULL);
  DropTextOnlyOutputs();
  EfiBootManagerUpdateConsoleVariable(
      ErrOut, (EFI_DEVICE_PATH_PROTOCOL *)&mSerialConsole, NULL);

  //
  // Register platform-specific boot options and keyboard shortcuts.
  //
  PlatformRegisterOptionsAndKeys();
}

STATIC
VOID HandleCapsules(VOID)
{
  ESRT_MANAGEMENT_PROTOCOL *EsrtManagement;
  EFI_PEI_HOB_POINTERS      HobPointer;
  EFI_CAPSULE_HEADER *      CapsuleHeader;
  BOOLEAN                   NeedReset;
  EFI_STATUS                Status;

  DEBUG((DEBUG_INFO, "%a: processing capsules ...\n", __FUNCTION__));

  Status = gBS->LocateProtocol(
      &gEsrtManagementProtocolGuid, NULL, (VOID **)&EsrtManagement);
  if (!EFI_ERROR(Status)) {
    EsrtManagement->SyncEsrtFmp();
  }

  //
  // Find all capsule images from hob
  //
  HobPointer.Raw = GetHobList();
  NeedReset      = FALSE;
  while ((HobPointer.Raw =
              GetNextHob(EFI_HOB_TYPE_UEFI_CAPSULE, HobPointer.Raw)) != NULL) {
    CapsuleHeader = (VOID *)(UINTN)HobPointer.Capsule->BaseAddress;

    Status = ProcessCapsuleImage(CapsuleHeader);
    if (EFI_ERROR(Status)) {
      DEBUG(
          (DEBUG_ERROR, "%a: failed to process capsule %p - %r\n", __FUNCTION__,
           CapsuleHeader, Status));
      return;
    }

    NeedReset      = TRUE;
    HobPointer.Raw = GET_NEXT_HOB(HobPointer);
  }

  if (NeedReset) {
    DEBUG(
        (DEBUG_WARN, "%a: capsule update successful, resetting ...\n",
         __FUNCTION__));

    gRT->ResetSystem(EfiResetCold, EFI_SUCCESS, 0, NULL);
    CpuDeadLoop();
  }
}

/**
  Find the text mode with the most characters.

  @return The mode, or -1 if there is none.
**/
STATIC INT32 LargestTextMode(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Out, UINTN *Area)
{
  UINTN Columns;
  UINTN Rows;
  INT32 BestMode = -1;

  *Area = 0;
  for (INT32 Mode = 0; Mode < Out->Mode->MaxMode; Mode++) {
    if (!EFI_ERROR(Out->QueryMode(Out, (UINTN)Mode, &Columns, &Rows)) &&
        Columns * Rows > *Area) {
      *Area    = Columns * Rows;
      BestMode = Mode;
    }
  }
  return BestMode;
}

/**
  Select the largest text mode. The stock GraphicsConsoleDxe draws smaller modes
  in the middle of the screen, and nothing else picks the full screen one.

  If the console splitter does not offer the full screen mode, use the console of
  the display directly.
**/
STATIC VOID UseFullScreenText(VOID)
{
  EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL *Out;
  EFI_HANDLE                      *Handles;
  VOID                            *Gop;
  UINTN                            Count;
  UINTN                            Area;
  UINTN                            BestArea;
  INT32                            Mode;
  INT32                            BestMode;

  BestMode = LargestTextMode(gST->ConOut, &BestArea);
  if (!EFI_ERROR(gBS->LocateHandleBuffer(
          ByProtocol, &gEfiSimpleTextOutProtocolGuid, NULL, &Count,
          &Handles))) {
    for (UINTN Index = 0; Index < Count; Index++) {
      // The splitter's own handle has no device path.
      if (DevicePathFromHandle(Handles[Index]) == NULL ||
          EFI_ERROR(gBS->HandleProtocol(
              Handles[Index], &gEfiGraphicsOutputProtocolGuid, &Gop)) ||
          EFI_ERROR(gBS->HandleProtocol(
              Handles[Index], &gEfiSimpleTextOutProtocolGuid, (VOID **)&Out))) {
        continue;
      }
      Mode = LargestTextMode(Out, &Area);
      if (Mode >= 0 && Area > BestArea) {
        BestMode              = Mode;
        BestArea              = Area;
        gST->ConOut           = Out;
        gST->ConsoleOutHandle = Handles[Index];
        gST->Hdr.CRC32        = 0;
        gBS->CalculateCrc32(gST, gST->Hdr.HeaderSize, &gST->Hdr.CRC32);
      }
    }
    FreePool(Handles);
  }
  if (BestMode >= 0 && BestMode != gST->ConOut->Mode->Mode) {
    gST->ConOut->SetMode(gST->ConOut, (UINTN)BestMode);
  }
}

#define VERSION_STRING_PREFIX L"Tianocore/EDK2 firmware version "

/**
  Do the platform specific action after the console is ready
  Possible things that can be done in PlatformBootManagerAfterConsole:
  > Console post action:
    > Dynamically switch output mode from 100x31 to 80x25 for certain scenario
    > Signal console ready platform customized event
  > Run diagnostics like memory testing
  > Connect certain devices
  > Dispatch additional option roms
  > Special boot: e.g.: USB boot, enter UI
**/
VOID EFIAPI PlatformBootManagerAfterConsole(VOID)
{
  EFI_STATUS                    Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *GraphicsOutput;
  UINTN                         FirmwareVerLength;
  UINTN                         PosX;
  UINTN                         PosY;

  UseFullScreenText();

  FirmwareVerLength = StrLen(PcdGetPtr(PcdFirmwareVersionString));

  //
  // Show the splash screen.
  //
  Status = BootLogoEnableLogo();
  if (EFI_ERROR(Status)) {
    if (FirmwareVerLength > 0) {
      Print(VERSION_STRING_PREFIX L"%s\n", PcdGetPtr(PcdFirmwareVersionString));
    }
#ifdef ENABLE_SIMPLE_INIT
    Print(L"Press any side button for SimpleInitGUI");
#else
    Print(L"Press volume down for the boot menu");
#endif
  }
  else if (FirmwareVerLength > 0) {
    Status = gBS->HandleProtocol(
        gST->ConsoleOutHandle, &gEfiGraphicsOutputProtocolGuid,
        (VOID **)&GraphicsOutput);
    if (!EFI_ERROR(Status)) {
      PosX = (GraphicsOutput->Mode->Info->HorizontalResolution -
              (StrLen(VERSION_STRING_PREFIX) + FirmwareVerLength) *
                  EFI_GLYPH_WIDTH) /
             2;
      PosY = 0;

      PrintXY(
          PosX, PosY, NULL, NULL, VERSION_STRING_PREFIX L"%s",
          PcdGetPtr(PcdFirmwareVersionString));
    }
  }

  //
  // Connect the rest of the devices.
  //
  Print(L"\n");
  if (!MenuXbl()) {
    XblLogInstall();
  }
  Print(L"[1] Connecting devices\n");
  EfiBootManagerConnectAll();

  //
  // On ARM, there is currently no reason to use the phased capsule
  // update approach where some capsules are dispatched before EndOfDxe
  // and some are dispatched after. So just handle all capsules here,
  // when the console is up and we can actually give the user some
  // feedback about what is going on.
  //
  HandleCapsules();

  //
  // Enumerate all possible boot options.
  //
  // Connecting devices can add a console and change the mode.
  UseFullScreenText();
  {
    UINTN Columns = 0;
    UINTN Rows    = 0;

    gST->ConOut->QueryMode(
        gST->ConOut, (UINTN)gST->ConOut->Mode->Mode, &Columns, &Rows);
    Print(
        L"    Text mode %d of %d: %dx%d\n", gST->ConOut->Mode->Mode,
        gST->ConOut->Mode->MaxMode, (UINT32)Columns, (UINT32)Rows);
    if (!EFI_ERROR(gBS->HandleProtocol(
            gST->ConsoleOutHandle, &gEfiGraphicsOutputProtocolGuid,
            (VOID **)&GraphicsOutput))) {
      Print(
          L"    Screen %dx%d pixels\n",
          GraphicsOutput->Mode->Info->HorizontalResolution,
          GraphicsOutput->Mode->Info->VerticalResolution);
    }
  }
  Print(L"[2] Looking for boot options\n");
  EfiBootManagerRefreshAllBootOption();

  //
  // Neither the shell nor the slot switcher is in the image. Older builds saved
  // boot options for them.
  //
  RemoveFvBootOption(&gUefiShellFileGuid);
  RemoveFvBootOption(&gSwitchSlotsAppFileGuid);

#ifdef ENABLE_LINUX_SIMPLE_MASS_STORAGE
  //
  // Register Built-in Linux Kernel
  //
  PlatformRegisterFvBootOption(
      &gLinuxSimpleMassStorageGuid, L"USB Attached SCSI (UAS) Storage", LOAD_OPTION_ACTIVE);
#endif

  PlatformSetup();
  RegisterAndroid();

  {
    EFI_BOOT_MANAGER_LOAD_OPTION *Options;
    EFI_HANDLE                   *Inputs;
    UINTN                         OptionCount;
    UINTN                         InputCount;

    InputCount = 0;
    Inputs     = NULL;
    if (!EFI_ERROR(gBS->LocateHandleBuffer(
            ByProtocol, &gEfiSimpleTextInputExProtocolGuid, NULL, &InputCount,
            &Inputs))) {
      FreePool(Inputs);
    }
    Options = EfiBootManagerGetLoadOptions(&OptionCount, LoadOptionTypeBoot);
    Print(
        L"[3] %d boot options, %d key inputs\n", (UINT32)OptionCount,
        (UINT32)InputCount);
    for (UINTN Index = 0; Index < OptionCount; Index++) {
      Print(
          L"    Boot%04x %s\n", (UINT32)Options[Index].OptionNumber,
          Options[Index].Description);
    }
    EfiBootManagerFreeLoadOptions(Options, OptionCount);
  }
  Print(L"[4] Press volume down for the menu, power to continue\n");
}

/**
  This function is called each second during the boot manager waits the
  timeout.

  @param TimeoutRemain  The remaining timeout.
**/
VOID EFIAPI PlatformBootManagerWaitCallback(UINT16 TimeoutRemain)
{
  // Keep the text on screen: it shows how far the boot got.
  if (TimeoutRemain == 0) {
    Print(L"\n[5] Trying the boot options\n");
    return;
  }
  Print(L"%d ", (UINT32)TimeoutRemain);
}

/**
  The function is called when no boot option could be launched,
  including platform recovery options and options pointing to applications
  built into firmware volumes.

  If this function returns, BDS attempts to enter an infinite loop.
**/
VOID EFIAPI PlatformBootManagerUnableToBoot(VOID)
{
  EFI_STATUS                   Status;
  EFI_BOOT_MANAGER_LOAD_OPTION BootManagerMenu;

  gBS->SetWatchdogTimer(0, 0, 0, NULL);
  Print(L"[6] Nothing bootable, opening the menu\n");

  Status = EfiBootManagerGetBootManagerMenu(&BootManagerMenu);
  if (EFI_ERROR(Status)) {
    Print(L"[7] Menu not found: %r\n", Status);
    return;
  }

  for (;;) {
    EfiBootManagerBoot(&BootManagerMenu);
    // Only reached when the menu exits or fails to start.
    Print(L"[7] Menu returned: %r\n", BootManagerMenu.Status);
    gBS->Stall(5000000);
  }
}
