/** @file
  The xHCI driver of edk2 only knows PCI controllers. This makes the controller of the
  SoC look like one. DMA is not coherent: shared buffers are mapped uncached, the others
  need cache maintenance.
**/
#include "UsbHostDxe.h"

typedef struct {
  EFI_PCI_IO_PROTOCOL_OPERATION    Operation;
  UINT8                            *Host;
  UINT8                            *Bounce;
  UINTN                            Size;
} USB_MAPPING;

STATIC EFI_CPU_ARCH_PROTOCOL  *mCpu;
STATIC CONST UINTN            mLine = 64;

//
// Only whole registers are read: the bus of the controller has 32 bits.
//
STATIC
EFI_STATUS
EFIAPI
UsbMemRead (
  IN     EFI_PCI_IO_PROTOCOL        *This,
  IN     EFI_PCI_IO_PROTOCOL_WIDTH  Width,
  IN     UINT8                      BarIndex,
  IN     UINT64                     Offset,
  IN     UINTN                      Count,
  IN OUT VOID                       *Buffer
  )
{
  UINTN   Size;
  UINT32  Value;
  UINT8   *Out;

  if ((Width > EfiPciIoWidthUint32) || (BarIndex != 0)) {
    return EFI_UNSUPPORTED;
  }

  Size = (UINTN)1 << Width;
  for (Out = Buffer; Count > 0; Count--, Offset += Size, Out += Size) {
    Value = MmioRead32 (USB_BASE + (UINTN)(Offset & ~(UINT64)3)) >> ((Offset & 3) * 8);
    CopyMem (Out, &Value, Size);
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
UsbMemWrite (
  IN     EFI_PCI_IO_PROTOCOL        *This,
  IN     EFI_PCI_IO_PROTOCOL_WIDTH  Width,
  IN     UINT8                      BarIndex,
  IN     UINT64                     Offset,
  IN     UINTN                      Count,
  IN OUT VOID                       *Buffer
  )
{
  UINT32  *In;

  if ((Width != EfiPciIoWidthUint32) || (BarIndex != 0) || ((Offset & 3) != 0)) {
    return EFI_UNSUPPORTED;
  }

  for (In = Buffer; Count > 0; Count--, Offset += 4, In++) {
    MmioWrite32 (USB_BASE + (UINTN)Offset, *In);
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
UsbConfigRead (
  IN     EFI_PCI_IO_PROTOCOL        *This,
  IN     EFI_PCI_IO_PROTOCOL_WIDTH  Width,
  IN     UINT32                     Offset,
  IN     UINTN                      Count,
  IN OUT VOID                       *Buffer
  )
{
  STATIC CONST UINT8  Class[] = { 0x30, 0x03, 0x0C };     // xHCI
  UINTN               Size;

  Size = Count << (Width & 3);
  ZeroMem (Buffer, Size);
  if ((Offset == 9) && (Size == sizeof (Class))) {
    CopyMem (Buffer, Class, Size);
  } else if ((Offset == 0x60) && (Size == 1)) {
    *(UINT8 *)Buffer = 0x30;                              // release number
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
UsbConfigWrite (
  IN     EFI_PCI_IO_PROTOCOL        *This,
  IN     EFI_PCI_IO_PROTOCOL_WIDTH  Width,
  IN     UINT32                     Offset,
  IN     UINTN                      Count,
  IN OUT VOID                       *Buffer
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
UsbAttributes (
  IN  EFI_PCI_IO_PROTOCOL                      *This,
  IN  EFI_PCI_IO_PROTOCOL_ATTRIBUTE_OPERATION  Operation,
  IN  UINT64                                   Attributes,
  OUT UINT64                                   *Result OPTIONAL
  )
{
  if (Result != NULL) {
    *Result = EFI_PCI_DEVICE_ENABLE;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
UsbFlush (
  IN EFI_PCI_IO_PROTOCOL  *This
  )
{
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
UsbAllocate (
  IN  EFI_PCI_IO_PROTOCOL  *This,
  IN  EFI_ALLOCATE_TYPE    Type,
  IN  EFI_MEMORY_TYPE      MemoryType,
  IN  UINTN                Pages,
  OUT VOID                 **HostAddress,
  IN  UINT64               Attributes
  )
{
  EFI_PHYSICAL_ADDRESS  Address;
  EFI_STATUS            Status;

  Address = BASE_4GB - 1;
  Status  = gBS->AllocatePages (AllocateMaxAddress, MemoryType, Pages, &Address);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)Address, EFI_PAGES_TO_SIZE (Pages));
  Status = mCpu->SetMemoryAttributes (mCpu, Address, EFI_PAGES_TO_SIZE (Pages), EFI_MEMORY_WC);
  if (EFI_ERROR (Status)) {
    gBS->FreePages (Address, Pages);
    return Status;
  }

  *HostAddress = (VOID *)(UINTN)Address;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
UsbFree (
  IN EFI_PCI_IO_PROTOCOL  *This,
  IN UINTN                Pages,
  IN VOID                 *HostAddress
  )
{
  MemoryFence ();
  mCpu->SetMemoryAttributes (mCpu, (UINTN)HostAddress, EFI_PAGES_TO_SIZE (Pages), EFI_MEMORY_WB);
  return gBS->FreePages ((UINTN)HostAddress, Pages);
}

STATIC
EFI_STATUS
EFIAPI
UsbMap (
  IN     EFI_PCI_IO_PROTOCOL            *This,
  IN     EFI_PCI_IO_PROTOCOL_OPERATION  Operation,
  IN     VOID                           *HostAddress,
  IN OUT UINTN                          *NumberOfBytes,
  OUT    EFI_PHYSICAL_ADDRESS           *DeviceAddress,
  OUT    VOID                           **Mapping
  )
{
  USB_MAPPING  *Map;

  if (Operation >= EfiPciIoOperationMaximum) {
    return EFI_INVALID_PARAMETER;
  }

  Map = AllocateZeroPool (sizeof (*Map));
  if (Map == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Map->Operation = Operation;
  Map->Host      = HostAddress;
  Map->Size      = *NumberOfBytes;
  *DeviceAddress = (UINTN)HostAddress;
  if (Operation == EfiPciIoOperationBusMasterRead) {
    WriteBackDataCacheRange (HostAddress, Map->Size);
  } else if (Operation == EfiPciIoOperationBusMasterWrite) {
    //
    // Other data in the first or last cache line would be lost: use a buffer of our own.
    //
    if ((((UINTN)HostAddress | Map->Size) & (mLine - 1)) != 0) {
      Map->Bounce = AllocatePages (EFI_SIZE_TO_PAGES (Map->Size));
      if (Map->Bounce == NULL) {
        FreePool (Map);
        return EFI_OUT_OF_RESOURCES;
      }

      *DeviceAddress = (UINTN)Map->Bounce;
    }

    WriteBackInvalidateDataCacheRange ((VOID *)(UINTN)*DeviceAddress, ALIGN_VALUE (Map->Size, mLine));
  }

  *Mapping = Map;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
UsbUnmap (
  IN EFI_PCI_IO_PROTOCOL  *This,
  IN VOID                 *Mapping
  )
{
  USB_MAPPING  *Map;

  Map = Mapping;
  if (Map->Operation == EfiPciIoOperationBusMasterWrite) {
    if (Map->Bounce != NULL) {
      InvalidateDataCacheRange (Map->Bounce, ALIGN_VALUE (Map->Size, mLine));
      CopyMem (Map->Host, Map->Bounce, Map->Size);
      FreePages (Map->Bounce, EFI_SIZE_TO_PAGES (Map->Size));
    } else {
      InvalidateDataCacheRange (Map->Host, Map->Size);
    }
  }

  FreePool (Map);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
UsbLocation (
  IN  EFI_PCI_IO_PROTOCOL  *This,
  OUT UINTN                *Segment,
  OUT UINTN                *Bus,
  OUT UINTN                *Device,
  OUT UINTN                *Function
  )
{
  *Segment  = 0xFF;
  *Bus      = 0;
  *Device   = 0;
  *Function = 0;
  return EFI_SUCCESS;
}

EFI_PCI_IO_PROTOCOL  mUsbPci;

EFI_STATUS
UsbPciInit (
  VOID
  )
{
  mUsbPci.Mem.Read       = UsbMemRead;
  mUsbPci.Mem.Write      = UsbMemWrite;
  mUsbPci.Pci.Read       = UsbConfigRead;
  mUsbPci.Pci.Write      = UsbConfigWrite;
  mUsbPci.Map            = UsbMap;
  mUsbPci.Unmap          = UsbUnmap;
  mUsbPci.AllocateBuffer = UsbAllocate;
  mUsbPci.FreeBuffer     = UsbFree;
  mUsbPci.Flush          = UsbFlush;
  mUsbPci.GetLocation    = UsbLocation;
  mUsbPci.Attributes     = UsbAttributes;
  return gBS->LocateProtocol (&gEfiCpuArchProtocolGuid, NULL, (VOID **)&mCpu);
}
