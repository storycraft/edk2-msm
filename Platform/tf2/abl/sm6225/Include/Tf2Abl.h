/** @file
  What the start program in the ABL image (Application/AblEntry) tells the rest of our firmware.
  UefiBootManagerLib (BmMisc.c) has its own copy of the GUID and the structure.
**/
#ifndef TF2_ABL_H_
#define TF2_ABL_H_

#define TF2_ABL_PROTOCOL_GUID \
  { 0x2f7d0c61, 0x8e35, 0x4b9a, { 0xa4, 0x1b, 0x63, 0xd2, 0x5e, 0x07, 0x9c, 0x18 } }

//
// Our own HiiDatabase, also in tf2-abl.dsc and tf2-abl.fdf.
//
#define TF2_HII_DATABASE_FILE_GUID \
  { 0x8e2b61c4, 0x07da, 0x4f35, { 0xb1, 0x9c, 0x5a, 0x40, 0xd3, 0xf7, 0xe6, 0x82 } }

typedef struct {
  BOOLEAN    MenuXbl;   ///< The XBL has a boot menu of its own (v3 to v46), which started us.
} TF2_ABL_PROTOCOL;

#endif
