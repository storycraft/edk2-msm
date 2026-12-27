//
// Power key and volume down. Both are inputs of the power chip (PM6125, block 8), and there is no
// Windows driver for that chip. So the interrupt of the power chip runs _EVT, which clears it and
// reads the keys through the registers of the bus controller:
//   power key:   an ordinary ACPI power button
//   volume down: pulls the unconnected GPIO 15 up, which BTNS (btns.dsl) watches
// _INI switches the interrupt on, and only when channel 141 belongs to block 8.
//
Device (PWRB)
{
    Name (_HID, EisaId ("PNP0C0C") /* Power Button Device */)  // _HID: Hardware ID
    Name (_UID, Zero)  // _UID: Unique ID
}

Device (KEYS)
{
    Name (_HID, "ACPI0013" /* Generic Event Device */)  // _HID: Hardware ID
    Name (_UID, Zero)  // _UID: Unique ID
    Name (_CRS, ResourceTemplate ()  // _CRS: Current Resource Settings
    {
        // Shared: PM01 describes the same line
        Interrupt (ResourceConsumer, Level, ActiveHigh, Shared, ,, )
        {
            0x000000D7,
        }
    })

    // Page of channel 141, to write and for its interrupts
    OperationRegion (CHAN, SystemMemory, 0x026D0000, 0x0200)
    Field (CHAN, DWordAcc, NoLock, Preserve)
    {
        WCMD,   32,
        Offset (0x08),
        WSTA,   32,
        Offset (0x10),
        WDAT,   32,
        Offset (0x100),
        ENAB,   32,
        ISTA,   32,
        ICLR,   32
    }

    // Page of channel 141, to read
    OperationRegion (CHRD, SystemMemory, 0x03E04680, 0x80)
    Field (CHRD, DWordAcc, NoLock, Preserve)
    {
        RCMD,   32,
        Offset (0x08),
        RSTA,   32,
        Offset (0x18),
        RDAT,   32
    }

    // GPIO 15: 1 = pull down, 3 = pull up
    OperationRegion (PIN, SystemMemory, 0x0050F000, 0x04)
    Field (PIN, DWordAcc, NoLock, Preserve)
    {
        PULL,   2
    }

    Method (RD32, 1, Serialized)
    {
        OperationRegion (REGR, SystemMemory, Arg0, 0x04)
        Field (REGR, DWordAcc, NoLock, Preserve)
        {
            VALR,   32
        }

        Local0 = VALR
        Return (Local0)
    }

    Method (WR32, 2, Serialized)
    {
        OperationRegion (REGW, SystemMemory, Arg0, 0x04)
        Field (REGW, DWordAcc, NoLock, Preserve)
        {
            VALW,   32
        }

        VALW = Arg1
    }

    // Does the channel belong to us (owner 0), with its interrupts?
    Method (OURS, 1, NotSerialized)
    {
        If ((RD32 ((0x01C40900 + (Arg0 * 0x04))) & 0x01000000) == Zero)
        {
            Return (Zero)
        }

        Return ((RD32 ((0x01C0A700 + (Arg0 * 0x04))) & 0x0F) == Zero)
    }

    // Write a register of the power chip block, One = done
    Method (PMWR, 2, Serialized)
    {
        WDAT = Arg1
        WCMD = (Arg0 << 0x04)
        Local0 = 0x64
        While (((WSTA & 0x0F) == Zero) && (Local0 > Zero))
        {
            Stall (0x0A)
            Local0--
        }

        Return ((WSTA & 0x0F) == One)
    }

    // Set bits 0 and 1 of such a register, One = done
    Method (PMOR, 1, Serialized)
    {
        RCMD = (0x08000000 | (Arg0 << 0x04))
        Local0 = 0x64
        While (((RSTA & 0x0F) == Zero) && (Local0 > Zero))
        {
            Stall (0x0A)
            Local0--
        }

        If ((RSTA & 0x0F) != One)
        {
            Return (Zero)
        }

        Return (PMWR (Arg0, ((RDAT & 0xFF) | 0x03)))
    }

    Method (_INI, 0, Serialized)  // _INI: Initialize
    {
        If ((((RD32 (0x01C40B34) >> 0x08) & 0x0FFF) != 0x08) || (OURS (0x8D) == Zero))
        {
            Return
        }

        // All our channels share the interrupt line, and _EVT only knows the keys
        Local0 = Zero
        While (Local0 < 0x0200)
        {
            If (OURS (Local0))
            {
                WR32 ((0x01E00100 + (Local0 * 0x00010000)), Zero)
            }

            Local0++
        }

        PULL = One

        // Both edges: type (0x811), high (0x812) and low (0x813)
        If ((PMOR (0x11) == Zero) || (PMOR (0x12) == Zero) || (PMOR (0x13) == Zero))
        {
            Return
        }

        PMWR (0x16, 0xFC)       // off: all but the keys
        PMWR (0x14, 0xFF)       // clear
        ICLR = 0xFF
        If (PMWR (0x15, 0x03))  // on: the keys
        {
            ENAB = One
        }
    }

    Method (_EVT, 1, Serialized)  // _EVT: Event
    {
        Local2 = Zero
        While (Local2 < 0x10)
        {
            Local0 = ISTA
            If (Local0 == Zero)
            {
                Return (Zero)
            }

            // Clear it in the bus controller, then in the power chip (0x814)
            ICLR = Local0
            WDAT = Local0
            WCMD = 0x0140
            Local3 = 0x64
            While (((WSTA & 0x0F) == Zero) && (Local3 > Zero))
            {
                Stall (0x0A)
                Local3--
            }

            // State of the keys (0x810). Bit 0: power, bit 1: volume down
            RCMD = 0x08000100
            Local3 = 0x64
            While (((RSTA & 0x0F) == Zero) && (Local3 > Zero))
            {
                Stall (0x0A)
                Local3--
            }

            Local1 = Zero
            If ((RSTA & 0x0F) == One)
            {
                Local1 = RDAT
            }

            If ((Local0 & Local1 & One) != Zero)
            {
                Notify (PWRB, 0x80) // Status Change
            }

            If ((Local0 & 0x02) != Zero)
            {
                If ((Local1 & 0x02) != Zero)
                {
                    PULL = 0x03
                }
                Else
                {
                    PULL = One
                }
            }

            Local2++
        }

        // It does not go away: switch it off, or it would keep the processor busy
        ENAB = Zero
        Return (Zero)
    }
}
