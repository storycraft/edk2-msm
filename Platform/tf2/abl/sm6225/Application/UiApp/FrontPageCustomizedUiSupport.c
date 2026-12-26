/** @file

  This library class defines a set of interfaces to customize Ui module

Copyright (c) 2016, Intel Corporation. All rights reserved.<BR>
SPDX-License-Identifier: BSD-2-Clause-Patent

**/
#include <Uefi.h>

#include <Guid/MdeModuleHii.h>
#include <Guid/GlobalVariable.h>

#include <Protocol/LoadedImage.h>
#include <Protocol/HiiConfigAccess.h>
#include <Protocol/HiiString.h>

#include <Library/HiiLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/PcdLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiHiiServicesLib.h>
#include <Library/DevicePathLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/FileExplorerLib.h>
#include <Library/IoLib.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/SimpleTextInEx.h>
#include "FrontPageCustomizedUiSupport.h"
#include "LoaderTrace.h"
#include "TouchWindows.h"
#include "BoardCores.h"
#include "UsbMenu.h"
#include "KeyTest.h"

//
// This is the VFR compiler generated header file which defines the
// string identifiers.
//
#define PRINTABLE_LANGUAGE_NAME_STRING_ID  0x0001

#define UI_HII_DRIVER_LIST_SIZE  0x8

#define FRONT_PAGE_KEY_CONTINUE  0x1000
#define FRONT_PAGE_KEY_RESET     0x1001
#define FRONT_PAGE_KEY_LANGUAGE  0x1002
#define FRONT_PAGE_KEY_FILE      0x1003
#define FRONT_PAGE_KEY_FASTBOOT  0x1004
#define FRONT_PAGE_KEY_USB       0x1005
#define FRONT_PAGE_KEY_KEYTEST   0x1006
#define FRONT_PAGE_KEY_DRIVER    0x2000

typedef struct {
  EFI_STRING_ID    PromptId;
  EFI_STRING_ID    HelpId;
  EFI_STRING_ID    DevicePathId;
  EFI_GUID         FormSetGuid;
  BOOLEAN          EmptyLineAfter;
} UI_HII_DRIVER_INSTANCE;

CHAR8                   *gLanguageString;
EFI_STRING_ID           *gLanguageToken;
UI_HII_DRIVER_INSTANCE  *gHiiDriverList;
extern EFI_HII_HANDLE   gStringPackHandle;
UINT8                   gCurrentLanguageIndex;

/**
  Get next language from language code list (with separator ';').

  If LangCode is NULL, then ASSERT.
  If Lang is NULL, then ASSERT.

  @param  LangCode    On input: point to first language in the list. On
                                 output: point to next language in the list, or
                                 NULL if no more language in the list.
  @param  Lang           The first language in the list.

**/
VOID
GetNextLanguage (
  IN OUT CHAR8  **LangCode,
  OUT CHAR8     *Lang
  )
{
  UINTN  Index;
  CHAR8  *StringPtr;

  ASSERT (LangCode != NULL);
  ASSERT (*LangCode != NULL);
  ASSERT (Lang != NULL);

  Index     = 0;
  StringPtr = *LangCode;
  while (StringPtr[Index] != 0 && StringPtr[Index] != ';') {
    Index++;
  }

  CopyMem (Lang, StringPtr, Index);
  Lang[Index] = 0;

  if (StringPtr[Index] == ';') {
    Index++;
  }

  *LangCode = StringPtr + Index;
}

/**
  This function processes the language changes in configuration.

  @param Value           A pointer to the data being sent to the original exporting driver.


  @retval  TRUE          The callback successfully handled the action.
  @retval  FALSE         The callback not supported in this handler.

**/
EFI_STATUS
LanguageChangeHandler (
  IN  EFI_IFR_TYPE_VALUE  *Value
  )
{
  CHAR8       *LangCode;
  CHAR8       *Lang;
  UINTN       Index;
  EFI_STATUS  Status;

  //
  // Allocate working buffer for RFC 4646 language in supported LanguageString.
  //
  Lang = AllocatePool (AsciiStrSize (gLanguageString));
  ASSERT (Lang != NULL);

  Index    = 0;
  LangCode = gLanguageString;
  while (*LangCode != 0) {
    GetNextLanguage (&LangCode, Lang);

    if (Index == Value->u8) {
      gCurrentLanguageIndex = Value->u8;
      break;
    }

    Index++;
  }

  if (Index == Value->u8) {
    Status = gRT->SetVariable (
                    L"PlatformLang",
                    &gEfiGlobalVariableGuid,
                    EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS | EFI_VARIABLE_RUNTIME_ACCESS,
                    AsciiStrSize (Lang),
                    Lang
                    );
    if (EFI_ERROR (Status)) {
      FreePool (Lang);
      return EFI_DEVICE_ERROR;
    }
  } else {
    ASSERT (FALSE);
  }

  FreePool (Lang);

  return EFI_SUCCESS;
}

STATIC EFI_DEVICE_PATH_PROTOCOL  *mChosenFile;

/**
  Remember the file picked in the file explorer and close it.

  @param  FilePath  Device path of the file.

  @retval TRUE  Close the file explorer.
**/
STATIC
BOOLEAN
EFIAPI
UiFileChosen (
  IN EFI_DEVICE_PATH_PROTOCOL  *FilePath
  )
{
  mChosenFile = DuplicateDevicePath (FilePath);
  return TRUE;
}

//
// SM6225 application processor watchdog. The stock QcomWDogDxe stops it only when
// it started it itself, and an operating system without a driver never feeds it.
//
#define APSS_WDT_RESET   0x0F017004
#define APSS_WDT_ENABLE  0x0F017008

typedef struct {
  EFI_PHYSICAL_ADDRESS    Start;
  EFI_PHYSICAL_ADDRESS    End;
} UI_MEMORY_RANGE;

//
// Memory that the device tree of the board marks as no-map. Touching what the
// secure world or the hypervisor owns resets the device.
//
STATIC CONST UI_MEMORY_RANGE  mNoMap[] = {
  { 0x45700000, 0x45D00000 }, // hypervisor
  { 0x45E00000, 0x46000000 }, // xbl_aop, sec_apps
  { 0x46000000, 0x46200000 }, // smem
  { 0x46200000, 0x48000000 }, // cdsp_sec
  { 0x4AB00000, 0x55D17000 }, // modem, wlan, cdsp, adsp, ipa, gpu, video
  { 0x60000000, 0x63900000 }  // removed: secure world
};

/**
  Stop the hardware watchdog.
**/
STATIC
VOID
UiStopWatchdog (
  VOID
  )
{
  MmioWrite32 (APSS_WDT_RESET, 1);
  MmioWrite32 (APSS_WDT_ENABLE, 0);
}

/**
  Reserve the parts of the no-map memory that the memory map offers as free.
**/
STATIC
VOID
UiReserveNoMapMemory (
  VOID
  )
{
  EFI_STATUS             Status;
  EFI_MEMORY_DESCRIPTOR  *Map;
  EFI_MEMORY_DESCRIPTOR  *Entry;
  UINTN                  MapSize;
  UINTN                  MapKey;
  UINTN                  DescriptorSize;
  UINT32                 DescriptorVersion;
  UI_MEMORY_RANGE        Free[32];
  UINTN                  Count;
  UINTN                  Index;
  UINT64                 InUse;
  EFI_PHYSICAL_ADDRESS   Start;
  EFI_PHYSICAL_ADDRESS   End;

  MapSize = 0;
  Status  = gBS->GetMemoryMap (&MapSize, NULL, &MapKey, &DescriptorSize, &DescriptorVersion);
  if (Status != EFI_BUFFER_TOO_SMALL) {
    Print (L"Memory map: %r\n", Status);
    return;
  }

  MapSize += 8 * DescriptorSize;
  Map      = AllocatePool (MapSize);
  if (Map == NULL) {
    return;
  }

  Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescriptorSize, &DescriptorVersion);
  if (EFI_ERROR (Status)) {
    Print (L"Memory map: %r\n", Status);
    FreePool (Map);
    return;
  }

  Count = 0;
  InUse = 0;
  for (Entry = Map; (UINT8 *)Entry < (UINT8 *)Map + MapSize; Entry = NEXT_MEMORY_DESCRIPTOR (Entry, DescriptorSize)) {
    for (Index = 0; Index < ARRAY_SIZE (mNoMap); Index++) {
      Start = MAX (Entry->PhysicalStart, mNoMap[Index].Start);
      End   = MIN (Entry->PhysicalStart + EFI_PAGES_TO_SIZE ((UINTN)Entry->NumberOfPages), mNoMap[Index].End);
      if (Start >= End) {
        continue;
      }

      if ((Entry->Type == EfiConventionalMemory) && (Count < ARRAY_SIZE (Free))) {
        Free[Count].Start = Start;
        Free[Count].End   = End;
        Count++;
      } else if ((Entry->Type >= EfiLoaderCode) && (Entry->Type <= EfiConventionalMemory) &&
                 (Entry->Type != EfiRuntimeServicesCode) && (Entry->Type != EfiRuntimeServicesData))
      {
        InUse += End - Start;
      }
    }
  }

  FreePool (Map);
  for (Index = 0; Index < Count; Index++) {
    Start  = Free[Index].Start;
    Status = gBS->AllocatePages (AllocateAddress, EfiReservedMemoryType, EFI_SIZE_TO_PAGES ((UINTN)(Free[Index].End - Start)), &Start);
    Print (L"Was free, now reserved: %lx-%lx %r\n", Free[Index].Start, Free[Index].End, Status);
  }

  Print (L"Off-limits memory: %d free ranges, %ld KB in use by the firmware\n", Count, RShiftU64 (InUse, 10));
}

/**
  The started file takes over the machine. Stop the watchdog, because
  nobody serves it from now on.

  @param  Event    The event.
  @param  Context  Not used.
**/
STATIC
VOID
EFIAPI
UiHandOver (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  TouchHandOver ();
  UiStopWatchdog ();
}

//
// The power key arrives as SCAN_SUSPEND, which the Android boot loader reads and the
// menu takes for Enter. Started files, such as the Windows Boot Manager, do not know
// it, so they get a plain Enter.
//

STATIC EFI_INPUT_READ_KEY                 mReadKey;
STATIC EFI_INPUT_READ_KEY_EX              mReadKeyEx;
STATIC EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *mConInEx;

STATIC
EFI_STATUS
EFIAPI
UiReadKey (
  IN  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  OUT EFI_INPUT_KEY                   *Key
  )
{
  EFI_STATUS  Status;

  Status = mReadKey (This, Key);
  if (!EFI_ERROR (Status) && (Key->ScanCode == SCAN_SUSPEND)) {
    Key->ScanCode    = SCAN_NULL;
    Key->UnicodeChar = CHAR_CARRIAGE_RETURN;
  }

  return Status;
}

STATIC
EFI_STATUS
EFIAPI
UiReadKeyEx (
  IN  EFI_SIMPLE_TEXT_INPUT_EX_PROTOCOL  *This,
  OUT EFI_KEY_DATA                       *KeyData
  )
{
  EFI_STATUS  Status;

  Status = mReadKeyEx (This, KeyData);
  if (!EFI_ERROR (Status) && (KeyData->Key.ScanCode == SCAN_SUSPEND)) {
    KeyData->Key.ScanCode    = SCAN_NULL;
    KeyData->Key.UnicodeChar = CHAR_CARRIAGE_RETURN;
  }

  return Status;
}

/**
  Turn the plain Enter key for started files on or off.

  @param  Enable  TRUE before the file starts, FALSE after it returned.
**/
STATIC
VOID
UiPlainEnter (
  IN BOOLEAN  Enable
  )
{
  if (Enable) {
    mReadKey                  = gST->ConIn->ReadKeyStroke;
    gST->ConIn->ReadKeyStroke = UiReadKey;
    mConInEx                  = NULL;
    gBS->HandleProtocol (gST->ConsoleInHandle, &gEfiSimpleTextInputExProtocolGuid, (VOID **)&mConInEx);
    if (mConInEx != NULL) {
      mReadKeyEx                 = mConInEx->ReadKeyStrokeEx;
      mConInEx->ReadKeyStrokeEx = UiReadKeyEx;
    }
  } else {
    gST->ConIn->ReadKeyStroke = mReadKey;
    if (mConInEx != NULL) {
      mConInEx->ReadKeyStrokeEx = mReadKeyEx;
    }
  }
}

/**
  Prepare the board, start a file and come back to the menu when it returns.

  @param  Option  What to start. It is freed.
**/
STATIC
VOID
UiStart (
  IN EFI_BOOT_MANAGER_LOAD_OPTION  *Option
  )
{
  EFI_INPUT_KEY                 Key;
  INT32                         Mode;
  EFI_EVENT                     HandOver;
  EFI_GRAPHICS_OUTPUT_PROTOCOL  *Gop;

  Mode = gST->ConOut->Mode->Mode;
  gST->ConOut->SetAttribute (gST->ConOut, EFI_LIGHTGRAY | EFI_BACKGROUND_BLACK);
  gST->ConOut->ClearScreen (gST->ConOut);
  UiReserveNoMapMemory ();
  Print (L"Hardware watchdog was %a", ((MmioRead32 (APSS_WDT_ENABLE) & 1) != 0) ? "ON" : "off");
  UiStopWatchdog ();
  Print (L", now %a\n", ((MmioRead32 (APSS_WDT_ENABLE) & 1) != 0) ? "ON" : "off");

  Gop = NULL;
  gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL, (VOID **)&Gop);
  HandOver = NULL;
  gBS->CreateEvent (EVT_SIGNAL_EXIT_BOOT_SERVICES, TPL_CALLBACK, UiHandOver, NULL, &HandOver);

  Print (L"\n");
  CoreHideDisabled ();
  TouchPrepare ();
  //
  // Host mode stays on whatever is in the micro-B port: an operating system cannot switch
  // the controller, but it sees the internal hub leave and come back. A program that wants
  // the device mode, such as fastboot.efi, gets it from the USB driver.
  //
  UsbMenuMode (Tf2UsbHost);
  Print (L"\nStarting the file...\n");
  UiDropKeys ();
  UiPlainEnter (TRUE);
  LoaderTrace (TRUE, Gop);
  EfiBootManagerBoot (Option);
  LoaderTrace (FALSE, Gop);
  UiPlainEnter (FALSE);
  if (HandOver != NULL) {
    gBS->CloseEvent (HandOver);
  }

  //
  // Only reached when the file could not start or returned.
  //
  UsbMenuMode (Tf2UsbAuto);
  Print (L"\nThe file returned: %r\nPress a key to go back to the menu.\n", Option->Status);
  UiDropKeys ();
  while (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key) == EFI_NOT_READY) {
    gBS->Stall (20000);
  }

  EfiBootManagerFreeLoadOption (Option);
  gST->ConOut->SetMode (gST->ConOut, (UINTN)Mode);
  gST->ConOut->EnableCursor (gST->ConOut, FALSE);
}

/**
  Let the user pick an .efi file from any file system and start it.
**/
STATIC
VOID
UiBootFromFile (
  VOID
  )
{
  EFI_STATUS                    Status;
  EFI_INPUT_KEY                 Key;
  EFI_BOOT_MANAGER_LOAD_OPTION  Option;

  mChosenFile = NULL;
  Status      = ChooseFile (NULL, L".efi", UiFileChosen, NULL);
  if (EFI_ERROR (Status)) {
    CreatePopUp (
      EFI_LIGHTGRAY | EFI_BACKGROUND_BLUE,
      &Key,
      L"",
      L"No readable file system found.",
      L"Press a key to go back.",
      L"",
      NULL
      );
    return;
  }

  if (mChosenFile == NULL) {
    return;
  }

  Status = EfiBootManagerInitializeLoadOption (
             &Option,
             0,
             LoadOptionTypeBoot,
             LOAD_OPTION_ACTIVE,
             L"File",
             mChosenFile,
             NULL,
             0
             );
  FreePool (mChosenFile);
  if (EFI_ERROR (Status)) {
    return;
  }

  UiStart (&Option);
}

//
// fastboot.efi, which tools/make_abl.py puts next to this program.
//
STATIC CONST EFI_GUID  mFastbootFile = {
  0x0f9a1c52, 0x6f0e, 0x4c7b, { 0x9d, 0x5e, 0x3b, 0x1f, 0x6a, 0x2c, 0x8d, 0x41 }
};

/**
  Start the built in fastboot.efi: the PC sends the .efi file to start.
**/
STATIC
VOID
UiFastboot (
  VOID
  )
{
  EFI_STATUS                         Status;
  EFI_INPUT_KEY                      Key;
  EFI_LOADED_IMAGE_PROTOCOL          *Image;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH  Node;
  EFI_DEVICE_PATH_PROTOCOL           *Path;
  EFI_BOOT_MANAGER_LOAD_OPTION       Option;

  Status = gBS->HandleProtocol (gImageHandle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image);
  if (!EFI_ERROR (Status)) {
    EfiInitializeFwVolDevicepathNode (&Node, &mFastbootFile);
    Path   = AppendDevicePathNode (DevicePathFromHandle (Image->DeviceHandle), (EFI_DEVICE_PATH_PROTOCOL *)&Node);
    Status = (Path == NULL) ? EFI_NOT_FOUND :
             EfiBootManagerInitializeLoadOption (&Option, 0, LoadOptionTypeBoot, LOAD_OPTION_ACTIVE, L"Fastboot", Path, NULL, 0);
    if (Path != NULL) {
      FreePool (Path);
    }
  }

  if (EFI_ERROR (Status)) {
    CreatePopUp (EFI_LIGHTGRAY | EFI_BACKGROUND_BLUE, &Key, L"", L"Fastboot cannot start.", L"Press a key to go back.", L"", NULL);
    return;
  }

  UiStart (&Option);
}

/**
  This function processes the results of changes in configuration.


  @param HiiHandle       Points to the hii handle for this formset.
  @param Action          Specifies the type of action taken by the browser.
  @param QuestionId      A unique value which is sent to the original exporting driver
                         so that it can identify the type of data to expect.
  @param Type            The type of value for the question.
  @param Value           A pointer to the data being sent to the original exporting driver.
  @param ActionRequest   On return, points to the action requested by the callback function.
  @param Status          Return the handle status.

  @retval  TRUE          The callback successfully handled the action.
  @retval  FALSE         The callback not supported in this handler.

**/
BOOLEAN
UiSupportLibCallbackHandler (
  IN  EFI_HII_HANDLE              HiiHandle,
  IN  EFI_BROWSER_ACTION          Action,
  IN  EFI_QUESTION_ID             QuestionId,
  IN  UINT8                       Type,
  IN  EFI_IFR_TYPE_VALUE          *Value,
  OUT EFI_BROWSER_ACTION_REQUEST  *ActionRequest,
  OUT EFI_STATUS                  *Status
  )
{
  if ((QuestionId != FRONT_PAGE_KEY_CONTINUE) &&
      (QuestionId != FRONT_PAGE_KEY_RESET) &&
      (QuestionId != FRONT_PAGE_KEY_LANGUAGE) &&
      (QuestionId != FRONT_PAGE_KEY_FILE) &&
      (QuestionId != FRONT_PAGE_KEY_FASTBOOT) &&
      (QuestionId != FRONT_PAGE_KEY_USB) &&
      (QuestionId != FRONT_PAGE_KEY_KEYTEST))
  {
    return FALSE;
  }

  if (Action == EFI_BROWSER_ACTION_RETRIEVE) {
    if (QuestionId == FRONT_PAGE_KEY_LANGUAGE) {
      Value->u8 = gCurrentLanguageIndex;
      *Status   = EFI_SUCCESS;
    } else {
      *Status = EFI_UNSUPPORTED;
    }

    return TRUE;
  }

  if (Action != EFI_BROWSER_ACTION_CHANGED) {
    //
    // Do nothing for other UEFI Action. Only do call back when data is changed.
    //
    *Status = EFI_UNSUPPORTED;
    return TRUE;
  }

  if (Action == EFI_BROWSER_ACTION_CHANGED) {
    if ((Value == NULL) || (ActionRequest == NULL)) {
      *Status = EFI_INVALID_PARAMETER;
      return TRUE;
    }

    *Status = EFI_SUCCESS;
    switch (QuestionId) {
      case FRONT_PAGE_KEY_CONTINUE:
        //
        // This is the continue - clear the screen and return an error to get out of FrontPage loop
        //
        *ActionRequest = EFI_BROWSER_ACTION_REQUEST_EXIT;
        break;

      case FRONT_PAGE_KEY_LANGUAGE:
        *Status = LanguageChangeHandler (Value);
        break;

      case FRONT_PAGE_KEY_RESET:
        //
        // Reset
        //
        gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
        *Status = EFI_UNSUPPORTED;
        break;

      case FRONT_PAGE_KEY_FILE:
        UiBootFromFile ();
        break;

      case FRONT_PAGE_KEY_USB:
        UsbMenuShow ();
        break;

      case FRONT_PAGE_KEY_KEYTEST:
        KeyTestShow ();
        break;

      case FRONT_PAGE_KEY_FASTBOOT:
        UiFastboot ();
        break;

      default:
        break;
    }
  }

  return TRUE;
}

/**
  Create Select language menu in the front page with oneof opcode.

  @param[in]    HiiHandle           The hii handle for the Uiapp driver.
  @param[in]    StartOpCodeHandle   The opcode handle to save the new opcode.

**/
VOID
UiCreateLanguageMenu (
  IN EFI_HII_HANDLE  HiiHandle,
  IN VOID            *StartOpCodeHandle
  )
{
  CHAR8                    *LangCode;
  CHAR8                    *Lang;
  UINTN                    LangSize;
  CHAR8                    *CurrentLang;
  UINTN                    OptionCount;
  CHAR16                   *StringBuffer;
  VOID                     *OptionsOpCodeHandle;
  UINTN                    StringSize;
  EFI_STATUS               Status;
  EFI_HII_STRING_PROTOCOL  *HiiString;

  Lang         = NULL;
  StringBuffer = NULL;

  //
  // Init OpCode Handle and Allocate space for creation of UpdateData Buffer
  //
  OptionsOpCodeHandle = HiiAllocateOpCodeHandle ();
  ASSERT (OptionsOpCodeHandle != NULL);

  GetEfiGlobalVariable2 (L"PlatformLang", (VOID **)&CurrentLang, NULL);

  //
  // Get Support language list from variable.
  //
  GetEfiGlobalVariable2 (L"PlatformLangCodes", (VOID **)&gLanguageString, NULL);
  if (gLanguageString == NULL) {
    gLanguageString = AllocateCopyPool (
                        AsciiStrSize ((CHAR8 *)PcdGetPtr (PcdUefiVariableDefaultPlatformLangCodes)),
                        (CHAR8 *)PcdGetPtr (PcdUefiVariableDefaultPlatformLangCodes)
                        );
    ASSERT (gLanguageString != NULL);
  }

  if (gLanguageToken == NULL) {
    //
    // Count the language list number.
    //
    LangCode = gLanguageString;
    Lang     = AllocatePool (AsciiStrSize (gLanguageString));
    ASSERT (Lang != NULL);

    OptionCount = 0;
    while (*LangCode != 0) {
      GetNextLanguage (&LangCode, Lang);
      OptionCount++;
    }

    //
    // Allocate extra 1 as the end tag.
    //
    gLanguageToken = AllocateZeroPool ((OptionCount + 1) * sizeof (EFI_STRING_ID));
    ASSERT (gLanguageToken != NULL);

    HiiString = gHiiString;

    LangCode    = gLanguageString;
    OptionCount = 0;
    while (*LangCode != 0) {
      GetNextLanguage (&LangCode, Lang);

      StringSize = 0;
      Status     = HiiString->GetString (HiiString, Lang, HiiHandle, PRINTABLE_LANGUAGE_NAME_STRING_ID, StringBuffer, &StringSize, NULL);
      if (Status == EFI_BUFFER_TOO_SMALL) {
        StringBuffer = AllocateZeroPool (StringSize);
        ASSERT (StringBuffer != NULL);
        Status = HiiString->GetString (HiiString, Lang, HiiHandle, PRINTABLE_LANGUAGE_NAME_STRING_ID, StringBuffer, &StringSize, NULL);
        ASSERT_EFI_ERROR (Status);
      }

      if (EFI_ERROR (Status)) {
        LangSize     = AsciiStrSize (Lang);
        StringBuffer = AllocatePool (LangSize * sizeof (CHAR16));
        ASSERT (StringBuffer != NULL);
        AsciiStrToUnicodeStrS (Lang, StringBuffer, LangSize);
      }

      ASSERT (StringBuffer != NULL);
      gLanguageToken[OptionCount] = HiiSetString (HiiHandle, 0, StringBuffer, NULL);
      FreePool (StringBuffer);

      OptionCount++;
    }
  }

  ASSERT (gLanguageToken != NULL);
  LangCode    = gLanguageString;
  OptionCount = 0;
  if (Lang == NULL) {
    Lang = AllocatePool (AsciiStrSize (gLanguageString));
    ASSERT (Lang != NULL);
  }

  while (*LangCode != 0) {
    GetNextLanguage (&LangCode, Lang);

    if ((CurrentLang != NULL) && (AsciiStrCmp (Lang, CurrentLang) == 0)) {
      HiiCreateOneOfOptionOpCode (
        OptionsOpCodeHandle,
        gLanguageToken[OptionCount],
        EFI_IFR_OPTION_DEFAULT,
        EFI_IFR_NUMERIC_SIZE_1,
        (UINT8)OptionCount
        );
      gCurrentLanguageIndex = (UINT8)OptionCount;
    } else {
      HiiCreateOneOfOptionOpCode (
        OptionsOpCodeHandle,
        gLanguageToken[OptionCount],
        0,
        EFI_IFR_NUMERIC_SIZE_1,
        (UINT8)OptionCount
        );
    }

    OptionCount++;
  }

  if (CurrentLang != NULL) {
    FreePool (CurrentLang);
  }

  FreePool (Lang);

  HiiCreateOneOfOpCode (
    StartOpCodeHandle,
    FRONT_PAGE_KEY_LANGUAGE,
    0,
    0,
    STRING_TOKEN (STR_LANGUAGE_SELECT),
    STRING_TOKEN (STR_LANGUAGE_SELECT_HELP),
    EFI_IFR_FLAG_CALLBACK,
    EFI_IFR_NUMERIC_SIZE_1,
    OptionsOpCodeHandle,
    NULL
    );
}

/**
  Create continue menu in the front page.

  @param[in]    HiiHandle           The hii handle for the Uiapp driver.
  @param[in]    StartOpCodeHandle   The opcode handle to save the new opcode.

**/
VOID
UiCreateContinueMenu (
  IN EFI_HII_HANDLE  HiiHandle,
  IN VOID            *StartOpCodeHandle
  )
{
  HiiCreateActionOpCode (
    StartOpCodeHandle,
    FRONT_PAGE_KEY_FILE,
    STRING_TOKEN (STR_BOOT_FILE_PROMPT),
    STRING_TOKEN (STR_BOOT_FILE_HELP),
    EFI_IFR_FLAG_CALLBACK,
    0
    );
  HiiCreateActionOpCode (
    StartOpCodeHandle,
    FRONT_PAGE_KEY_FASTBOOT,
    STRING_TOKEN (STR_FASTBOOT_PROMPT),
    STRING_TOKEN (STR_FASTBOOT_HELP),
    EFI_IFR_FLAG_CALLBACK,
    0
    );
  HiiCreateActionOpCode (
    StartOpCodeHandle,
    FRONT_PAGE_KEY_USB,
    STRING_TOKEN (STR_USB_PROMPT),
    STRING_TOKEN (STR_USB_HELP),
    EFI_IFR_FLAG_CALLBACK,
    0
    );
  HiiCreateActionOpCode (
    StartOpCodeHandle,
    FRONT_PAGE_KEY_KEYTEST,
    STRING_TOKEN (STR_KEYTEST_PROMPT),
    STRING_TOKEN (STR_KEYTEST_HELP),
    EFI_IFR_FLAG_CALLBACK,
    0
    );
  HiiCreateActionOpCode (
    StartOpCodeHandle,
    FRONT_PAGE_KEY_CONTINUE,
    STRING_TOKEN (STR_CONTINUE_PROMPT),
    STRING_TOKEN (STR_CONTINUE_PROMPT),
    EFI_IFR_FLAG_CALLBACK,
    0
    );
}

/**
  Create empty line menu in the front page.

  @param    HiiHandle           The hii handle for the Uiapp driver.
  @param    StartOpCodeHandle   The opcode handle to save the new opcode.

**/
VOID
UiCreateEmptyLine (
  IN EFI_HII_HANDLE  HiiHandle,
  IN VOID            *StartOpCodeHandle
  )
{
  HiiCreateSubTitleOpCode (StartOpCodeHandle, STRING_TOKEN (STR_NULL_STRING), 0, 0, 0);
}

/**
  Create Reset menu in the front page.

  @param[in]    HiiHandle           The hii handle for the Uiapp driver.
  @param[in]    StartOpCodeHandle   The opcode handle to save the new opcode.

**/
VOID
UiCreateResetMenu (
  IN EFI_HII_HANDLE  HiiHandle,
  IN VOID            *StartOpCodeHandle
  )
{
  HiiCreateActionOpCode (
    StartOpCodeHandle,
    FRONT_PAGE_KEY_RESET,
    STRING_TOKEN (STR_RESET_STRING),
    STRING_TOKEN (STR_RESET_STRING),
    EFI_IFR_FLAG_CALLBACK,
    0
    );
}

/**
  Extract device path for given HII handle and class guid.

  @param Handle          The HII handle.

  @retval  NULL          Fail to get the device path string.
  @return  PathString    Get the device path string.

**/
CHAR16 *
ExtractDevicePathFromHiiHandle (
  IN      EFI_HII_HANDLE  Handle
  )
{
  EFI_STATUS  Status;
  EFI_HANDLE  DriverHandle;

  ASSERT (Handle != NULL);

  if (Handle == NULL) {
    return NULL;
  }

  Status = gHiiDatabase->GetPackageListHandle (gHiiDatabase, Handle, &DriverHandle);
  if (EFI_ERROR (Status)) {
    return NULL;
  }

  return ConvertDevicePathToText (DevicePathFromHandle (DriverHandle), FALSE, FALSE);
}

/**
  Check whether this driver need to be shown in the front page.

  @param    HiiHandle           The hii handle for the driver.
  @param    Guid                The special guid for the driver which is the target.
  @param    PromptId            Return the prompt string id.
  @param    HelpId              Return the help string id.
  @param    FormsetGuid         Return the formset guid info.

  @retval   EFI_SUCCESS         Search the driver success

**/
BOOLEAN
RequiredDriver (
  IN  EFI_HII_HANDLE  HiiHandle,
  IN  EFI_GUID        *Guid,
  OUT EFI_STRING_ID   *PromptId,
  OUT EFI_STRING_ID   *HelpId,
  OUT VOID            *FormsetGuid
  )
{
  EFI_STATUS        Status;
  UINT8             ClassGuidNum;
  EFI_GUID          *ClassGuid;
  EFI_IFR_FORM_SET  *Buffer;
  UINTN             BufferSize;
  UINT8             *Ptr;
  UINTN             TempSize;
  BOOLEAN           RetVal;

  Status = HiiGetFormSetFromHiiHandle (HiiHandle, &Buffer, &BufferSize);
  if (EFI_ERROR (Status)) {
    return FALSE;
  }

  RetVal   = FALSE;
  TempSize = 0;
  Ptr      = (UINT8 *)Buffer;
  while (TempSize < BufferSize) {
    TempSize += ((EFI_IFR_OP_HEADER *)Ptr)->Length;

    if (((EFI_IFR_OP_HEADER *)Ptr)->Length <= OFFSET_OF (EFI_IFR_FORM_SET, Flags)) {
      Ptr += ((EFI_IFR_OP_HEADER *)Ptr)->Length;
      continue;
    }

    ClassGuidNum = (UINT8)(((EFI_IFR_FORM_SET *)Ptr)->Flags & 0x3);
    ClassGuid    = (EFI_GUID *)(VOID *)(Ptr + sizeof (EFI_IFR_FORM_SET));
    while (ClassGuidNum-- > 0) {
      if (!CompareGuid (Guid, ClassGuid)) {
        ClassGuid++;
        continue;
      }

      *PromptId = ((EFI_IFR_FORM_SET *)Ptr)->FormSetTitle;
      *HelpId   = ((EFI_IFR_FORM_SET *)Ptr)->Help;
      CopyMem (FormsetGuid, &((EFI_IFR_FORM_SET *)Ptr)->Guid, sizeof (EFI_GUID));
      RetVal = TRUE;
    }
  }

  FreePool (Buffer);

  return RetVal;
}

/**
  Search the drivers in the system which need to show in the front page
  and insert the menu to the front page.

  @param    HiiHandle           The hii handle for the Uiapp driver.
  @param    ClassGuid           The class guid for the driver which is the target.
  @param    SpecialHandlerFn    The pointer to the special handler function, if any.
  @param    StartOpCodeHandle   The opcode handle to save the new opcode.

  @retval   EFI_SUCCESS         Search the driver success

**/
EFI_STATUS
UiListThirdPartyDrivers (
  IN EFI_HII_HANDLE          HiiHandle,
  IN EFI_GUID                *ClassGuid,
  IN DRIVER_SPECIAL_HANDLER  SpecialHandlerFn,
  IN VOID                    *StartOpCodeHandle
  )
{
  UINTN                   Index;
  EFI_STRING              String;
  EFI_STRING_ID           Token;
  EFI_STRING_ID           TokenHelp;
  EFI_HII_HANDLE          *HiiHandles;
  CHAR16                  *DevicePathStr;
  UINTN                   Count;
  UINTN                   CurrentSize;
  UI_HII_DRIVER_INSTANCE  *DriverListPtr;
  EFI_STRING              NewName;
  BOOLEAN                 EmptyLineAfter;

  if (gHiiDriverList != NULL) {
    FreePool (gHiiDriverList);
  }

  HiiHandles = HiiGetHiiHandles (NULL);
  ASSERT (HiiHandles != NULL);

  gHiiDriverList = AllocateZeroPool (UI_HII_DRIVER_LIST_SIZE * sizeof (UI_HII_DRIVER_INSTANCE));
  ASSERT (gHiiDriverList != NULL);
  DriverListPtr = gHiiDriverList;
  CurrentSize   = UI_HII_DRIVER_LIST_SIZE;

  for (Index = 0, Count = 0; HiiHandles[Index] != NULL; Index++) {
    if (!RequiredDriver (HiiHandles[Index], ClassGuid, &Token, &TokenHelp, &gHiiDriverList[Count].FormSetGuid)) {
      continue;
    }

    String = HiiGetString (HiiHandles[Index], Token, NULL);
    if (String == NULL) {
      String = HiiGetString (gStringPackHandle, STRING_TOKEN (STR_MISSING_STRING), NULL);
      ASSERT (String != NULL);
    } else if (SpecialHandlerFn != NULL) {
      //
      // Check whether need to rename the driver name.
      //
      EmptyLineAfter = FALSE;
      if (SpecialHandlerFn (String, &NewName, &EmptyLineAfter)) {
        FreePool (String);
        String                              = NewName;
        DriverListPtr[Count].EmptyLineAfter = EmptyLineAfter;
      }
    }

    DriverListPtr[Count].PromptId = HiiSetString (HiiHandle, 0, String, NULL);
    FreePool (String);

    String = HiiGetString (HiiHandles[Index], TokenHelp, NULL);
    if (String == NULL) {
      String = HiiGetString (gStringPackHandle, STRING_TOKEN (STR_MISSING_STRING), NULL);
      ASSERT (String != NULL);
    }

    DriverListPtr[Count].HelpId = HiiSetString (HiiHandle, 0, String, NULL);
    FreePool (String);

    DevicePathStr = ExtractDevicePathFromHiiHandle (HiiHandles[Index]);
    if (DevicePathStr != NULL) {
      DriverListPtr[Count].DevicePathId = HiiSetString (HiiHandle, 0, DevicePathStr, NULL);
      FreePool (DevicePathStr);
    } else {
      DriverListPtr[Count].DevicePathId = 0;
    }

    Count++;
    if (Count >= CurrentSize) {
      DriverListPtr = ReallocatePool (
                        CurrentSize * sizeof (UI_HII_DRIVER_INSTANCE),
                        (Count + UI_HII_DRIVER_LIST_SIZE)
                        * sizeof (UI_HII_DRIVER_INSTANCE),
                        gHiiDriverList
                        );
      ASSERT (DriverListPtr != NULL);
      gHiiDriverList = DriverListPtr;
      CurrentSize   += UI_HII_DRIVER_LIST_SIZE;
    }
  }

  FreePool (HiiHandles);

  Index = 0;
  while (gHiiDriverList[Index].PromptId != 0) {
    HiiCreateGotoExOpCode (
      StartOpCodeHandle,
      0,
      gHiiDriverList[Index].PromptId,
      gHiiDriverList[Index].HelpId,
      0,
      (EFI_QUESTION_ID)(Index + FRONT_PAGE_KEY_DRIVER),
      0,
      &gHiiDriverList[Index].FormSetGuid,
      gHiiDriverList[Index].DevicePathId
      );

    if (gHiiDriverList[Index].EmptyLineAfter) {
      UiCreateEmptyLine (HiiHandle, StartOpCodeHandle);
    }

    Index++;
  }

  return EFI_SUCCESS;
}
