# tf2 (QCM4325, 800x1280).
#
# The board runs its stock drivers from the XBL. Only the menu, ACPI, ext4 and USB host modules of
# this build are used: tools/make_abl.py puts them into the ABL image next to the stock ABL.

[Defines]
  VENDOR_NAME                    = tf2
  PLATFORM_NAME                  = tf2-abl
  PLATFORM_GUID                  = 4b7f3c0e-52d1-4c55-8a7e-0d3e6b1f9c24
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/$(PLATFORM_NAME)
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Platform/tf2/abl/sm6225/tf2-abl.fdf
  DEVICE_DXE_FV_COMPONENTS       = Platform/tf2/abl/sm6225/tf2-abl.fdf.inc

  # Slot a is not usable on this board
  AB_SLOTS_SUPPORT               = FALSE

!include Platform/Qualcomm/sm6225/sm6225.dsc

[PcdsFixedAtBuild.common]
  gQcomTokenSpaceGuid.PcdMipiFrameBufferWidth|800
  gQcomTokenSpaceGuid.PcdMipiFrameBufferHeight|1280

  # Simple Init
  gSimpleInitTokenSpaceGuid.PcdGuiDefaultDPI|268

  gRenegadePkgTokenSpaceGuid.PcdDeviceVendor|"tf2"
  gRenegadePkgTokenSpaceGuid.PcdDeviceProduct|"tf2"
  gRenegadePkgTokenSpaceGuid.PcdDeviceCodeName|"tf2"

  # Our UiApp, see its INF file: 7B0E94D2-3A6F-4C18-9E57-C20D81F5A36B
  gEfiMdeModulePkgTokenSpaceGuid.PcdBootManagerMenuFile|{ 0xd2, 0x94, 0x0e, 0x7b, 0x6f, 0x3a, 0x18, 0x4c, 0x9e, 0x57, 0xc2, 0x0d, 0x81, 0xf5, 0xa3, 0x6b }

  # Seconds to press volume down for the menu
  gEfiMdePkgTokenSpaceGuid.PcdPlatformBootTimeOut|5

# Produce the highest video mode in Shell and UiApp
[PcdsDynamicDefault.common]
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|0
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|0

[LibraryClasses.common]
!if $(TARGET) == RELEASE
  # No debug messages: FrameBufferSerialPortLib would draw them over the splash screen and the menu.
  # The error screen for the stock drivers (XblLog.c) draws its text itself and stays.
  DebugLib|MdePkg/Library/BaseDebugLibNull/BaseDebugLibNull.inf
!endif
  PlatformBootManagerLib|Platform/tf2/abl/sm6225/Library/PlatformBootManagerLib/PlatformBootManagerLib.inf
  BaseUcs2Utf8Lib|RedfishPkg/Library/BaseUcs2Utf8Lib/BaseUcs2Utf8Lib.inf

# The type of a module counts more than "common", and QcomCommonDsc.inc sets it for some types.
[LibraryClasses.common, LibraryClasses.common.DXE_DRIVER, LibraryClasses.common.UEFI_DRIVER, LibraryClasses.common.UEFI_APPLICATION, LibraryClasses.common.DXE_RUNTIME_DRIVER]
  # Copies of the edk2 libraries, changed for the stock XBL core and for a menu with two keys
  UefiBootManagerLib|Platform/tf2/abl/sm6225/Library/UefiBootManagerLib/UefiBootManagerLib.inf
  CustomizedDisplayLib|Platform/tf2/abl/sm6225/Library/CustomizedDisplayLib/CustomizedDisplayLib.inf
  UefiHiiServicesLib|Platform/tf2/abl/sm6225/Library/UefiHiiServicesLib/UefiHiiServicesLib.inf

[Components.common]
  # Read-only ext4 driver: copy of Features/Ext4Pkg that can read the partitions of Android
  Platform/tf2/abl/sm6225/Drivers/Ext4Dxe/Ext4Dxe.inf

  # Own HII database for the menu, see UefiHiiServicesLib. It runs next to the stock one, which
  # does not notice it.
  MdeModulePkg/Universal/HiiDatabaseDxe/HiiDatabaseDxe.inf {
    <Defines>
      FILE_GUID = 8e2b61c4-07da-4f35-b19c-5a40d3f7e682
    <LibraryClasses>
      PcdLib|MdePkg/Library/DxePcdLib/DxePcdLib.inf
      NULL|Platform/tf2/abl/sm6225/Library/PrivateHiiDatabaseLib/PrivateHiiDatabaseLib.inf
    <PcdsFeatureFlag>
      gEfiMdeModulePkgTokenSpaceGuid.PcdHiiOsRuntimeSupport|FALSE
  }

  # Form browser: "Go back" on every page, see MenuFormLib
  MdeModulePkg/Universal/SetupBrowserDxe/SetupBrowserDxe.inf {
    <LibraryClasses>
      PcdLib|MdePkg/Library/DxePcdLib/DxePcdLib.inf
      NULL|Platform/tf2/abl/sm6225/Library/MenuFormLib/MenuFormLib.inf
  }

  # Boot menu with Android, file, Fastboot, USB and Windows support for this board
  Platform/tf2/abl/sm6225/Application/UiApp/UiApp.inf {
    <LibraryClasses>
      NULL|MdeModulePkg/Library/DeviceManagerUiLib/DeviceManagerUiLib.inf
      NULL|MdeModulePkg/Library/BootManagerUiLib/BootManagerUiLib.inf
      NULL|MdeModulePkg/Library/BootMaintenanceManagerUiLib/BootMaintenanceManagerUiLib.inf
      PcdLib|MdePkg/Library/DxePcdLib/DxePcdLib.inf
  }

  # Runtime services for Windows and Linux
  Platform/tf2/abl/sm6225/Drivers/OsRuntimeDxe/OsRuntimeDxe.inf

  # Device tree of the board for Linux
  Platform/tf2/abl/sm6225/Drivers/DeviceTreeDxe/DeviceTreeDxe.inf

  # USB host mode: the controller, and the drivers that the stock firmware does not have
  Platform/tf2/abl/sm6225/Drivers/UsbHostDxe/UsbHostDxe.inf
  Platform/tf2/abl/sm6225/Drivers/UsbHostDxe/UsbHostTestDxe.inf
  MdeModulePkg/Bus/Pci/XhciDxe/XhciDxe.inf

  # First program of the ABL image: loads the modules above, starts the menu
  Platform/tf2/abl/sm6225/Application/AblEntry/AblEntry.inf

