/** @file
  Linked into the SetupBrowserDxe of edk2, this changes every page of the menu after the browser made
  it and before the display engine shows it. The board only has a power key and volume down:
  - "Go back" at the end of every page except the front page, instead of the Esc key
  - no "new file" and "new folder", nobody could type a name
  - help texts that name keys the board has
  - the question for a restart, which edk2 only takes Enter for

  The browser gets the display engine from LocateProtocol. gBS is a variable of the browser, so it can
  get our FormDisplay without a change in the browser or in the display engine. It is the same with
  the question for a restart: the pages ask IsResetRequired of the browser first.
**/
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/HiiLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/DisplayProtocol.h>
#include <Protocol/FormBrowserEx2.h>

#define GO_BACK  L"<- Go back"

STATIC CONST CHAR16  *mHidden[] = { L"***NEW FILE***", L"***NEW FOLDER***" };

STATIC CONST struct {
  CONST CHAR16    *Start;
  CONST CHAR16    *Text;
} mTexts[] = {
  { L"Use the <",         L"Use the volume down button to choose a boot option and the power button to select it." },
  { L"Press ESC to exit", L" " }
};

STATIC EFI_BOOT_SERVICES                   mBootServices;
STATIC EFI_LOCATE_PROTOCOL                 mLocateProtocol;
STATIC EFI_INSTALL_PROTOCOL_INTERFACE      mInstallProtocol;
STATIC IS_RESET_REQUIRED                   mIsResetRequired;
STATIC EDKII_FORM_DISPLAY_ENGINE_PROTOCOL  *mEngine;
STATIC EDKII_FORM_DISPLAY_ENGINE_PROTOCOL  mOurEngine;
STATIC FORM_DISPLAY_ENGINE_STATEMENT       mBack;
STATIC EFI_IFR_ACTION                      mBackOpCode;

//
// The strings of "Go back" in the string package of a page.
//
typedef struct {
  LIST_ENTRY        Link;
  EFI_HII_HANDLE    Handle;
  EFI_STRING_ID     Prompt;
  EFI_STRING_ID     Help;
} BACK_STRINGS;

STATIC LIST_ENTRY  mBackStrings = INITIALIZE_LIST_HEAD_VARIABLE (mBackStrings);

/**
  Tell whether a string of a page starts with a text, or is that text.
**/
STATIC
BOOLEAN
IsText (
  IN EFI_HII_HANDLE  Handle,
  IN EFI_STRING_ID   Id,
  IN CONST CHAR16    *Text,
  IN BOOLEAN         Whole
  )
{
  EFI_STRING  String;
  BOOLEAN     Same;

  if ((Id == 0) || ((String = HiiGetString (Handle, Id, NULL)) == NULL)) {
    return FALSE;
  }

  Same = (BOOLEAN)(StrnCmp (String, Text, StrLen (Text)) == 0 && (!Whole || (StrLen (String) == StrLen (Text))));
  FreePool (String);
  return Same;
}

/**
  Make the "Go back" entry for a page.
**/
STATIC
BOOLEAN
MakeBack (
  IN EFI_HII_HANDLE  Handle
  )
{
  LIST_ENTRY    *Link;
  BACK_STRINGS  *Strings;

  Strings = NULL;
  for (Link = mBackStrings.ForwardLink; Link != &mBackStrings; Link = Link->ForwardLink) {
    if (((BACK_STRINGS *)Link)->Handle == Handle) {
      Strings = (BACK_STRINGS *)Link;
      break;
    }
  }

  if (Strings == NULL) {
    Strings = AllocateZeroPool (sizeof (*Strings));
    if (Strings == NULL) {
      return FALSE;
    }

    Strings->Handle = Handle;
    InsertTailList (&mBackStrings, &Strings->Link);
  }

  //
  // A page can be removed, and another one gets its handle.
  //
  if (!IsText (Handle, Strings->Prompt, GO_BACK, TRUE)) {
    Strings->Prompt = HiiSetString (Handle, 0, GO_BACK, NULL);
    Strings->Help   = HiiSetString (Handle, 0, L" ", NULL);
  }

  if (Strings->Prompt == 0) {
    return FALSE;
  }

  ZeroMem (&mBackOpCode, sizeof (mBackOpCode));
  mBackOpCode.Header.OpCode          = EFI_IFR_ACTION_OP;
  mBackOpCode.Header.Length          = sizeof (mBackOpCode);
  mBackOpCode.Question.Header.Prompt = Strings->Prompt;
  mBackOpCode.Question.Header.Help   = Strings->Help;

  ZeroMem (&mBack, sizeof (mBack));
  mBack.Signature = FORM_DISPLAY_ENGINE_STATEMENT_SIGNATURE;
  mBack.Version   = FORM_DISPLAY_ENGINE_STATEMENT_VERSION_1;
  mBack.OpCode    = &mBackOpCode.Header;
  InitializeListHead (&mBack.NestStatementList);
  InitializeListHead (&mBack.OptionListHead);
  return TRUE;
}

/**
  Change a page, show it, and give it back to the browser the way it was.
**/
STATIC
EFI_STATUS
EFIAPI
MenuFormDisplay (
  IN  FORM_DISPLAY_ENGINE_FORM  *FormData,
  OUT USER_INPUT                *UserInput
  )
{
  EFI_STATUS                     Status;
  LIST_ENTRY                     *Link;
  LIST_ENTRY                     *Next[ARRAY_SIZE (mHidden) + 1];
  LIST_ENTRY                     *Hidden[ARRAY_SIZE (mHidden) + 1];
  FORM_DISPLAY_ENGINE_STATEMENT  *Statement;
  EFI_STRING_ID                  Prompt;
  UINTN                          Count;
  UINTN                          Index;
  BOOLEAN                        Back;
  BOOLEAN                        Hide;
  BOOLEAN                        Gap;

  if (FormData->BrowserStatus != BROWSER_SUCCESS) {
    return mEngine->FormDisplay (FormData, UserInput);     // a message, not a page
  }

  Count = 0;
  Gap   = FALSE;
  Link  = GetFirstNode (&FormData->StatementListHead);
  while (!IsNull (&FormData->StatementListHead, Link)) {
    Statement = FORM_DISPLAY_ENGINE_STATEMENT_FROM_LINK (Link);
    Link      = GetNextNode (&FormData->StatementListHead, Link);
    if (Statement->OpCode->Length < sizeof (EFI_IFR_OP_HEADER) + sizeof (EFI_IFR_STATEMENT_HEADER)) {
      continue;
    }

    Prompt = ((EFI_IFR_STATEMENT_HEADER *)(Statement->OpCode + 1))->Prompt;
    for (Index = 0; Index < ARRAY_SIZE (mTexts); Index++) {
      if ((Statement->OpCode->OpCode == EFI_IFR_SUBTITLE_OP) && IsText (FormData->HiiHandle, Prompt, mTexts[Index].Start, FALSE) &&
          !IsText (FormData->HiiHandle, Prompt, mTexts[Index].Text, TRUE))
      {
        HiiSetString (FormData->HiiHandle, Prompt, (EFI_STRING)mTexts[Index].Text, NULL);
      }
    }

    //
    // Also the empty line after them.
    //
    Hide = (BOOLEAN)(Gap && (Statement->OpCode->OpCode == EFI_IFR_TEXT_OP));
    Gap  = FALSE;
    for (Index = 0; Index < ARRAY_SIZE (mHidden); Index++) {
      if (IsText (FormData->HiiHandle, Prompt, mHidden[Index], TRUE)) {
        Hide = TRUE;
        Gap  = TRUE;
      }
    }

    if (Hide && (Count < ARRAY_SIZE (Hidden))) {
      Hidden[Count] = &Statement->DisplayLink;
      Next[Count]   = RemoveEntryList (&Statement->DisplayLink);
      Count++;
    }
  }

  Back = (BOOLEAN)(((FormData->Attribute & HII_DISPLAY_MODAL) == 0) &&
                   !CompareGuid (&FormData->FormSetGuid, (EFI_GUID *)PcdGetPtr (PcdFrontPageFormSetGuid)) &&
                   MakeBack (FormData->HiiHandle));
  if (Back) {
    InsertTailList (&FormData->StatementListHead, &mBack.DisplayLink);
  }

  Status = mEngine->FormDisplay (FormData, UserInput);

  if (Back) {
    RemoveEntryList (&mBack.DisplayLink);
    if (UserInput->SelectedStatement == &mBack) {
      //
      // The browser does not know this entry. To it, the page was left with Esc.
      //
      UserInput->SelectedStatement = NULL;
      if (UserInput->Action == 0) {
        UserInput->Action = BROWSER_ACTION_FORM_EXIT;
      }
    }
  }

  //
  // In reverse order: the entry after a hidden one can be hidden as well.
  //
  while (Count > 0) {
    Count--;
    InsertTailList (Next[Count], Hidden[Count]);
  }

  return Status;
}

STATIC
EFI_STATUS
EFIAPI
LocateOurEngine (
  IN  EFI_GUID  *Protocol,
  IN  VOID      *Registration  OPTIONAL,
  OUT VOID      **Interface
  )
{
  EFI_STATUS  Status;

  Status = mLocateProtocol (Protocol, Registration, Interface);
  if (!EFI_ERROR (Status) && CompareGuid (Protocol, &gEdkiiFormDisplayEngineProtocolGuid)) {
    mEngine = *Interface;
    CopyMem (&mOurEngine, mEngine, sizeof (mOurEngine));
    mOurEngine.FormDisplay = MenuFormDisplay;
    *Interface             = &mOurEngine;
  }

  return Status;
}

/**
  Every caller asks for the restart itself when this returns TRUE. Ask here, with the power key.
**/
STATIC
BOOLEAN
EFIAPI
AskForReset (
  VOID
  )
{
  EFI_INPUT_KEY  Key;

  if (!mIsResetRequired ()) {
    return FALSE;
  }

  do {
    CreatePopUp (EFI_LIGHTGRAY | EFI_BACKGROUND_BLUE, &Key, L"Configuration changed. Reset to apply it now.", L"Press power to reset", NULL);
  } while ((Key.UnicodeChar != CHAR_CARRIAGE_RETURN) && (Key.ScanCode != SCAN_SUSPEND));

  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
  return TRUE;
}

STATIC
EFI_STATUS
EFIAPI
InstallBrowser (
  IN OUT EFI_HANDLE          *Handle,
  IN     EFI_GUID            *Protocol,
  IN     EFI_INTERFACE_TYPE  Type,
  IN     VOID                *Interface
  )
{
  EDKII_FORM_BROWSER_EXTENSION2_PROTOCOL  *Browser;

  if (CompareGuid (Protocol, &gEdkiiFormBrowserEx2ProtocolGuid)) {
    Browser                  = Interface;
    mIsResetRequired         = Browser->IsResetRequired;
    Browser->IsResetRequired = AskForReset;
  }

  return mInstallProtocol (Handle, Protocol, Type, Interface);
}

EFI_STATUS
EFIAPI
MenuFormLibConstructor (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  CopyMem (&mBootServices, gBS, sizeof (mBootServices));
  mLocateProtocol              = gBS->LocateProtocol;
  mBootServices.LocateProtocol = LocateOurEngine;
  mInstallProtocol             = gBS->InstallProtocolInterface;
  mBootServices.InstallProtocolInterface = InstallBrowser;
  gBS                          = &mBootServices;
  return EFI_SUCCESS;
}
