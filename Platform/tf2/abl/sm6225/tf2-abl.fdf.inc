// per-device BSP DXEs
INF Platform/EFI_Binaries/Drivers/sm6225/ButtonsDxe/ButtonsDxe.inf

// ACPI Tables
FILE FREEFORM = 7E374E25-8E01-4FEE-87F2-390C23C606CD {
  SECTION RAW = Platform/tf2/abl/sm6225/AcpiTables/tf2/DSDT.aml
  SECTION RAW = Platform/tf2/abl/sm6225/AcpiTables/tf2/MADT.aml
  SECTION RAW = Platform/tf2/abl/sm6225/AcpiTables/tf2/FADT.aml
  SECTION RAW = Platform/tf2/abl/sm6225/AcpiTables/tf2/GPU.aml
  SECTION RAW = Silicon/Qualcomm/sm6225/AcpiTables/GTDT.aml
  SECTION UI = "AcpiTables"
}

// Device tree for Linux, see DeviceTreeDxe
FILE FREEFORM = 3C9E57D1-84B6-4E0A-A17F-62D805BC934E {
  SECTION RAW = Platform/tf2/abl/sm6225/DeviceTree/tf2.dtb
  SECTION UI = "DeviceTree"
}
