/** @file
  The HII database of the ABL image, installed next to the stock one by Tf2HiiDatabase
  (Library/PrivateHiiDatabaseLib) and used by our modules (Library/UefiHiiServicesLib).
**/
#ifndef TF2_HII_H_
#define TF2_HII_H_

#include <Protocol/HiiConfigRouting.h>
#include <Protocol/HiiDatabase.h>
#include <Protocol/HiiImage.h>
#include <Protocol/HiiString.h>

#define PRIVATE_HII_PROTOCOL_GUID \
  { 0x64d1f3b8, 0x90ce, 0x4a27, { 0x8d, 0x53, 0x1e, 0xb7, 0x26, 0x0a, 0xf9, 0x4c } }

typedef struct {
  EFI_HII_STRING_PROTOCOL            *HiiString;
  EFI_HII_DATABASE_PROTOCOL          *HiiDatabase;
  EFI_HII_CONFIG_ROUTING_PROTOCOL    *ConfigRouting;
  EFI_HII_IMAGE_PROTOCOL             *HiiImage;
} PRIVATE_HII_PROTOCOL;

#endif
