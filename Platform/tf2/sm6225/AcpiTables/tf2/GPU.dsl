//
// Adreno 610 for the Windows driver TopazGpuW (topaz-woa). Same device as in the DSDT of topaz-woa:
// registers from the stock device tree, interrupt SPI 177 = GSIV 209.
//
DefinitionBlock ("", "SSDT", 2, "QCOMM ", "TF2GPU  ", 0x00000001)
{
    Scope (\_SB)
    {
        // The boot menu sets this to Zero in memory to start Windows without the GPU driver
        Name (GPUE, One)

        Device (GPU0)
        {
            Name (_HID, "TPZG0610")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x05900000, 0x00090000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 209 }
            })
            Method (_STA, 0, NotSerialized)
            {
                If (GPUE)
                {
                    Return (0x0F)
                }
                Return (Zero)
            }
        }
    }
}
