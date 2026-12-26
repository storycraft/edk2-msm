/** @file
  Takes the CPU cores that are disabled in the chip out of the ACPI table, because
  Windows stops when it cannot start one of them.
**/
#include <Uefi.h>
#include <Guid/Acpi.h>
#include <IndustryStandard/Acpi.h>
#include <Protocol/EFIChipInfo.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#include "BoardCores.h"

//
// Cores 0x100 and 0x101: they do not start on this board (PSCI error -6).
//
#define BOARD_DISABLED_CORES  0x30

/**
  Read which cores are disabled in the chip. TrustZone uses the same list and refuses
  to start these cores with PSCI error -6.

  The board's driver has no GetDefectiveCPUs, its interface ends before that. Part 0
  is the CPU: one bit for each core, 4 for each cluster.
**/
STATIC
EFI_STATUS
CoreDisabledMask (
  OUT UINT32  *Mask
  )
{
  EFI_CHIPINFO_PROTOCOL  *ChipInfo;
  EFI_STATUS             Status;

  *Mask  = 0;
  Status = gBS->LocateProtocol (&gEfiChipInfoProtocolGuid, NULL, (VOID **)&ChipInfo);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (ChipInfo->Revision < 0x10002) {
    return EFI_UNSUPPORTED;
  }

  return ChipInfo->GetDefectivePart (ChipInfo, EFICHIPINFO_PART_UNKNOWN, Mask);
}

STATIC
EFI_ACPI_DESCRIPTION_HEADER *
BoardFindAcpiTable (
  IN UINT32  Signature,
  IN UINT64  OemTableId  OPTIONAL
  )
{
  EFI_ACPI_6_0_ROOT_SYSTEM_DESCRIPTION_POINTER  *Rsdp;
  EFI_ACPI_DESCRIPTION_HEADER                   *Xsdt;
  EFI_ACPI_DESCRIPTION_HEADER                   *Table;
  UINTN                                         Offset;

  if (EFI_ERROR (EfiGetSystemConfigurationTable (&gEfiAcpi20TableGuid, (VOID **)&Rsdp)) || (Rsdp->XsdtAddress == 0)) {
    return NULL;
  }

  Xsdt = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)Rsdp->XsdtAddress;
  for (Offset = sizeof (*Xsdt); Offset + sizeof (UINT64) <= Xsdt->Length; Offset += sizeof (UINT64)) {
    Table = (EFI_ACPI_DESCRIPTION_HEADER *)(UINTN)ReadUnaligned64 ((UINT64 *)((UINT8 *)Xsdt + Offset));
    if ((Table != NULL) && (Table->Signature == Signature) &&
        ((OemTableId == 0) || (ReadUnaligned64 ((UINT64 *)&Table->OemTableId) == OemTableId)))
    {
      return Table;
    }
  }

  return NULL;
}

EFI_STATUS
BoardHideGpu (
  VOID
  )
{
  EFI_ACPI_DESCRIPTION_HEADER  *Ssdt;
  UINT8                        *Aml;
  UINTN                        Offset;

  Ssdt = BoardFindAcpiTable (
           EFI_ACPI_6_0_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE,
           SIGNATURE_64 ('T', 'F', '2', 'G', 'P', 'U', ' ', ' ')
           );
  if (Ssdt == NULL) {
    return EFI_NOT_FOUND;
  }

  //
  // Name (GPUE, One) is 08 'GPUE' 01
  //
  Aml = (UINT8 *)Ssdt;
  for (Offset = sizeof (*Ssdt); Offset + 6 <= Ssdt->Length; Offset++) {
    if ((Aml[Offset] == 0x08) && (CompareMem (&Aml[Offset + 1], "GPUE", 4) == 0) && (Aml[Offset + 5] == 0x01)) {
      Aml[Offset + 5] = 0x00;
      Ssdt->Checksum  = 0;
      Ssdt->Checksum  = CalculateCheckSum8 (Aml, Ssdt->Length);
      return EFI_SUCCESS;
    }
  }

  return EFI_NOT_FOUND;
}

VOID
CoreHideDisabled (
  VOID
  )
{
  EFI_ACPI_DESCRIPTION_HEADER  *Madt;
  EFI_ACPI_6_0_GIC_STRUCTURE   *Gic;
  EFI_STATUS                   Status;
  UINT32                       Mask;
  UINT32                       Hide;
  UINTN                        Offset;
  UINTN                        Next;
  UINTN                        Core;
  UINT64                       Self;

  Status = CoreDisabledMask (&Mask);
  Print (L"Disabled in the chip: %02x (%r)\n", Mask, Status);
  Hide = Mask | BOARD_DISABLED_CORES;
  Madt = BoardFindAcpiTable (EFI_ACPI_6_0_MULTIPLE_APIC_DESCRIPTION_TABLE_SIGNATURE, 0);
  if (Madt == NULL) {
    Print (L"CPU cores: no ACPI table\n");
    return;
  }

  __asm__ volatile ("mrs %0, mpidr_el1" : "=r" (Self));
  Self  &= 0xFF00FFFFFFULL;
  Offset = sizeof (EFI_ACPI_6_0_MULTIPLE_APIC_DESCRIPTION_TABLE_HEADER);
  Print (L"CPU cores for Windows:");
  while (Offset + 2 <= Madt->Length) {
    Gic  = (EFI_ACPI_6_0_GIC_STRUCTURE *)((UINT8 *)Madt + Offset);
    Next = Offset + Gic->Length;
    if ((Gic->Length < 2) || (Next > Madt->Length)) {
      break;
    }

    if ((Gic->Type == EFI_ACPI_6_0_GIC) && (Gic->Length >= OFFSET_OF (EFI_ACPI_6_0_GIC_STRUCTURE, MPIDR) + sizeof (UINT64))) {
      Core = (UINTN)(((Gic->MPIDR >> 8) & 0xFF) * 4 + (Gic->MPIDR & 0xFF));
      if ((Core < 32) && ((Hide & (1U << Core)) != 0) && (Gic->MPIDR != Self)) {
        //
        // Windows does not look at the enabled flag everywhere: remove the entry.
        //
        CopyMem (Gic, (UINT8 *)Madt + Next, Madt->Length - Next);
        Madt->Length -= (UINT32)(Next - Offset);
        continue;
      }

      Print (L" %lx", Gic->MPIDR);
    }

    Offset = Next;
  }

  Madt->Checksum = 0;
  Madt->Checksum = CalculateCheckSum8 ((UINT8 *)Madt, Madt->Length);
  Print (L"\n");
}
