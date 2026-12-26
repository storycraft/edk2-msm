Name (QUFN, Zero)
        Name (DPP0, Buffer (One)
        {
            0x00                                             // .
        })
        Name (DPP1, Buffer (One)
        {
            0x00                                             // .
        })
        Name (MPP0, Buffer (One)
        {
            0x00                                             // .
        })
        Name (MPP1, Buffer (One)
        {
            0x00                                             // .
        })
        Name (HPDB, Zero)
        Name (HPDS, Buffer (One)
        {
            0x00                                             // .
        })
        Name (PINA, Zero)
        Name (DPPN, 0x0D)
        Name (CCST, Buffer (One)
        {
            0x02                                             // .
        })
        Name (PORT, Buffer (One)
        {
            0x02                                             // .
        })
        Name (HIRQ, Buffer (One)
        {
            0x00                                             // .
        })
        Name (HSFL, Buffer (One)
        {
            0x00                                             // .
        })
        Name (USBC, Buffer (One)
        {
            0x0B                                             // .
        })
        Name (MUXC, Buffer (One)
        {
            0x00                                             // .
        })
        //
        // USB controller (Synopsys, USB 2.0) as a plain host. The boot menu sets the host mode
        // and the clocks before Windows starts. Registers of a controller without power or
        // clock must not be read: the board would reset.
        //
        Device (XHC0)
        {
            Name (_HID, "PNP0D15")  // _HID: Hardware ID
            Name (_UID, Zero)  // _UID: Unique ID
            Name (_CCA, Zero)  // _CCA: Cache Coherency Attribute
            OperationRegion (UPWR, SystemMemory, 0x0141A004, 0x10)
            Field (UPWR, DWordAcc, NoLock, Preserve)
            {
                    ,   31,
                PWON,   1,      // power on
                Offset (0x0C),
                    ,   31,
                CLOF,   1       // clock off
            }

            OperationRegion (UCTL, SystemMemory, 0x04E0C110, 0x04)
            Field (UCTL, DWordAcc, NoLock, Preserve)
            {
                    ,   12,
                ROLE,   2       // 1: host, 2: device
            }

            Method (_STA, 0, NotSerialized)  // _STA: Status
            {
                If (((PWON == One) && (CLOF == Zero)))
                {
                    If ((ROLE == One))
                    {
                        Return (0x0F)
                    }
                }

                Return (Zero)
            }

            Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
            {
                Memory32Fixed (ReadWrite,
                    0x04E00000,         // Address Base
                    0x00010000,         // Address Length
                    )
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, ,, )
                {
                    0x0000011F,
                }
            })
        }
