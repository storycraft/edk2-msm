/** @file
  Use of the menu with power (select) and volume down (next). All keys of the display engine come
  through here: it calls WaitForKeyStroke of this library or reads gST->ConIn, and gST is a variable
  of the driver this library is linked into.
**/
#include "CustomizedDisplayLibInternal.h"

STATIC EFI_SYSTEM_TABLE                mSystemTable;
STATIC EFI_SIMPLE_TEXT_INPUT_PROTOCOL  mConIn;
STATIC EFI_SYSTEM_TABLE                *mRealTable;

//
// The list of a "one of" question. The highlighted entry is the one printed in the pick list color.
//
STATIC BOOLEAN  mPickNext;
STATIC BOOLEAN  mListShown;
STATIC UINTN    mRow;
STATIC CHAR16   mText[64];
STATIC UINTN    mOldRow;
STATIC CHAR16   mOldText[64];
STATIC BOOLEAN  mAfterDown;
STATIC BOOLEAN  mGoToTop;

//
// Questions of the display engine that name keys the board does not have.
//
STATIC CONST TWO_KEYS_QUESTION  mQuestions[] = {
  { L"Press ENTER to continue",                    L"Press the power button to continue",                         0,    0    },
  { L"Press 'Y' to confirm, 'N'/'ESC' to ignore.", L"Power = confirm, volume down = cancel",                      L'y', L'n' },
  { L"Press 'Y' to save, 'N' to discard",          L"Power = save, volume down = discard",                        L'y', L'n' },
  { L"Press D(d) to discard changes for this form, Press G(g) to go to this form",
    L"Power = go to this form, volume down = discard its changes", L'g', L'd' },
  { L"Press D(d) to discard changes for this form, Press C(c) to check the error",
    L"Power = check the error, volume down = discard the changes", L'c', L'd' }
};

/**
  Look for a question in the table.
**/
CONST TWO_KEYS_QUESTION *
TwoKeysQuestion (
  IN CONST CHAR16  *String
  )
{
  UINTN  Index;

  for (Index = 0; Index < ARRAY_SIZE (mQuestions); Index++) {
    if (StrCmp (String, mQuestions[Index].Engine) == 0) {
      return &mQuestions[Index];
    }
  }

  return NULL;
}

/**
  The next string is the highlighted entry of a list.
**/
VOID
TwoKeysPickList (
  VOID
  )
{
  mPickNext = TRUE;
}

/**
  A string is printed.
**/
VOID
TwoKeysPrint (
  IN UINTN         Row,
  IN CONST CHAR16  *String
  )
{
  if (mPickNext) {
    mPickNext  = FALSE;
    mListShown = TRUE;
    mRow       = Row;
    StrnCpyS (mText, ARRAY_SIZE (mText), String, ARRAY_SIZE (mText) - 1);
  }
}

/**
  Before a key is read. In a list, volume down on the last entry goes to the first one: there is no
  key to go up, so the display engine gets "up" until the highlight does not move any more.

  @retval TRUE   Key is set, do not wait for one.
**/
BOOLEAN
TwoKeysBefore (
  OUT EFI_INPUT_KEY  *Key
  )
{
  BOOLEAN  Moved;

  if (!mListShown) {
    mAfterDown = FALSE;
    mGoToTop   = FALSE;
    return FALSE;
  }

  Moved = (BOOLEAN)((mRow != mOldRow) || (StrCmp (mText, mOldText) != 0));
  if (mAfterDown) {
    mGoToTop   = !Moved;
    mAfterDown = FALSE;
  } else if (!Moved) {
    mGoToTop = FALSE;
  }

  mOldRow = mRow;
  StrCpyS (mOldText, ARRAY_SIZE (mOldText), mText);
  if (mGoToTop) {
    mListShown       = FALSE;
    Key->ScanCode    = SCAN_UP;
    Key->UnicodeChar = CHAR_NULL;
    return TRUE;
  }

  return FALSE;
}

/**
  After a key was read.
**/
VOID
TwoKeysAfter (
  IN OUT EFI_INPUT_KEY  *Key
  )
{
  if (mListShown) {
    mAfterDown = (BOOLEAN)(Key->ScanCode == SCAN_DOWN);
  } else if ((Key->ScanCode == SCAN_DOWN) && gST->ConOut->Mode->CursorVisible) {
    //
    // The cursor is only visible while a text is typed. Volume down leaves that.
    //
    Key->ScanCode = SCAN_ESC;
  }

  mListShown = FALSE;
}

/**
  The power key of a Qualcomm board has only the scan code "suspend". It selects like Enter.
**/
STATIC
EFI_STATUS
EFIAPI
ReadPowerKey (
  IN  EFI_SIMPLE_TEXT_INPUT_PROTOCOL  *This,
  OUT EFI_INPUT_KEY                   *Key
  )
{
  EFI_STATUS  Status;

  Status = mRealTable->ConIn->ReadKeyStroke (mRealTable->ConIn, Key);
  if (!EFI_ERROR (Status) && (Key->ScanCode == SCAN_SUSPEND)) {
    Key->ScanCode    = SCAN_NULL;
    Key->UnicodeChar = CHAR_CARRIAGE_RETURN;
  }

  return Status;
}

/**
  Take over the consoles of the system table. PlatformBootManagerLib replaces ConOut by the console
  with the full screen after this driver has started, so this has to be done for every page.
**/
VOID
TwoKeysUpdate (
  VOID
  )
{
  CopyMem (&mSystemTable, mRealTable, sizeof (mSystemTable));
  if (mSystemTable.ConIn != NULL) {
    CopyMem (&mConIn, mSystemTable.ConIn, sizeof (mConIn));
    mConIn.ReadKeyStroke = ReadPowerKey;
    mSystemTable.ConIn   = &mConIn;
  }
}

VOID
TwoKeysStart (
  VOID
  )
{
  mRealTable = gST;
  gST        = &mSystemTable;
  TwoKeysUpdate ();
}

VOID
TwoKeysStop (
  VOID
  )
{
  gST = mRealTable;
}
