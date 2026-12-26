# tf2 (QCM4325, 800x1280).
#
# The board runs its stock drivers from the XBL. Only the menu, ACPI, ext4 and USB host modules of
# this build are used: tools/make_abl.py puts them into the ABL image next to the stock ABL.
# The XBL image gets only the program EdlPrompt (tools/make_xbl.py).

[Defines]
  VENDOR_NAME                    = tf2
  PLATFORM_NAME                  = tf2
  PLATFORM_GUID                  = 4b7f3c0e-52d1-4c55-8a7e-0d3e6b1f9c24
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/$(PLATFORM_NAME)
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = Platform/tf2/sm6225/tf2.fdf
  DEVICE_DXE_FV_COMPONENTS       = Platform/tf2/sm6225/tf2.fdf.inc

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
  PlatformBootManagerLib|Platform/tf2/sm6225/Library/PlatformBootManagerLib/PlatformBootManagerLib.inf
  BaseUcs2Utf8Lib|RedfishPkg/Library/BaseUcs2Utf8Lib/BaseUcs2Utf8Lib.inf

[Components.common]
  # Read-only ext4 driver
  Features/Ext4Pkg/Ext4Dxe/Ext4Dxe.inf

  # Boot menu with Android, file, Fastboot, USB and Windows support for this board
  Platform/tf2/sm6225/Application/UiApp/UiApp.inf {
    <LibraryClasses>
      NULL|MdeModulePkg/Library/DeviceManagerUiLib/DeviceManagerUiLib.inf
      NULL|MdeModulePkg/Library/BootManagerUiLib/BootManagerUiLib.inf
      NULL|MdeModulePkg/Library/BootMaintenanceManagerUiLib/BootMaintenanceManagerUiLib.inf
      PcdLib|MdePkg/Library/DxePcdLib/DxePcdLib.inf
  }

  # USB host mode: the controller, and the drivers that the stock firmware does not have
  Platform/tf2/sm6225/Drivers/UsbHostDxe/UsbHostDxe.inf
  Platform/tf2/sm6225/Drivers/UsbHostDxe/UsbHostTestDxe.inf
  MdeModulePkg/Bus/Pci/XhciDxe/XhciDxe.inf

  # First program of the ABL image: fixes the stock drivers, loads the modules above, starts the menu
  Platform/tf2/sm6225/Application/AblEntry/AblEntry.inf

  # The EDL prompt of the XBL image (tools/make_xbl.py)
  Platform/tf2/sm6225/Application/EdlPrompt/EdlPrompt.inf
