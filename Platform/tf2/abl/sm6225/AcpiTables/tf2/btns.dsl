//
// Volume down. GPIO 15 is not connected, KEYS (keys.dsl) moves its pull resistor. One interrupt for
// each press: with ActiveBoth Windows only counts edges, and a lost one would leave the key held down.
// The driver hangs when there is an Interrupt () in _CRS, only GpioInt () works.
//
Device (BTNS)
{
    Name (_HID, "ACPI0011" /* Generic Buttons Device */)  // _HID: Hardware ID
    Alias (PSUB, _SUB)
    Name (_UID, Zero)  // _UID: Unique ID
    Name (_DEP, Package (0x01)  // _DEP: Dependencies
    {
        \_SB.GIO0
    })
    Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
    {
        GpioInt (Edge, ActiveHigh, Exclusive, PullDown, 0x0000,
            "\\_SB.GIO0", 0x00, ResourceConsumer, ,
            )
            {   // Pin list
                0x000F
            }
    })

    Name (_DSD, Package (0x02)  // _DSD: Device-Specific Data
    {
        ToUUID ("fa6bd625-9ce8-470d-a2c7-b3ca36c4282e") /* Generic Buttons Device */, 
        Package (0x02)
        {
            Package (0x05) // Portable Device Control 
            {
                Zero, 
                One, 
                Zero, 
                One, 
                0x0D
            }, 

            Package (0x05) // Vol Down
            {
                One, 
                Zero, 
                One, 
                0x0C, 
                0xEA
            }
        }
    })
}
