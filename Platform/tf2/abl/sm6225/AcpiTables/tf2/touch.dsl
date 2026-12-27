//
// I2C controller of the touch bus: QUPv3 serial engine 2, GPIO 6 and 7
//
Device (I2C3)
{
	Name (_HID, "QCOM0220")
	Name (_CID, "QCOMFFEA")  // qci2c_i.sys, part of Windows since build 26300 at the latest
	Alias (\_SB.PSUB, _SUB)
	Name (_UID, 3)
	// Block and engine. Without it qci2c_i.sys deletes an empty handle: WDF_VIOLATION
	Name (_STR, Unicode ("QUP_0_SE_2"))
	Name (_DEP, Package (0x01)
	{
		\_SB.GIO0
	})
	Name (_CCA, 0)

	// Pins 6 and 7
	OperationRegion (PINS, SystemMemory, 0x00506000, 0x1004)
	Field (PINS, DWordAcc, NoLock, Preserve)
	{
		SDAC, 32,
		Offset (0x1000),
		SCLC, 32
	}
	// Clocks: two of the bus (1F004, 1F008), engine 2 (1F3A4) and its source
	OperationRegion (GCCB, SystemMemory, 0x0141F004, 0x08)
	Field (GCCB, DWordAcc, NoLock, Preserve)
	{
		BUS0, 32,
		BUS1, 32
	}
	OperationRegion (GCCE, SystemMemory, 0x0141F3A4, 0x0C)
	Field (GCCE, DWordAcc, NoLock, Preserve)
	{
		ENGC, 32,
		SRCU, 32,
		SRCC, 32
	}
	OperationRegion (GCCV, SystemMemory, 0x0147900C, 0x04)
	Field (GCCV, DWordAcc, NoLock, Preserve)
	{
		VOTE, 32
	}
	OperationRegion (QUPC, SystemMemory, 0x04AC0118, 0x04)
	Field (QUPC, DWordAcc, NoLock, Preserve)
	{
		QCFG, 32
	}
	OperationRegion (ENGR, SystemMemory, 0x04A88000, 0x1000)
	Field (ENGR, DWordAcc, NoLock, Preserve)
	{
		Offset (0x644),
		SIEN, 32,
		Offset (0x810),
		RXWM, 32,
		RFRW, 32,
		Offset (0xE28),
		RXHW, 32
	}

	// The I2C driver of Windows leaves pins and clocks to a power driver, which does not exist for
	// this chip. It counts on 19.2 MHz. TrustZone loads the I2C firmware of the engine at boot.
	Method (_INI, 0, Serialized)
	{
		// Function 1, 2 mA, no pull, as in Android
		Store (0x04, SDAC)
		Store (0x04, SCLC)

		Store (Zero, SRCC)
		Or (SRCU, One, SRCU)
		// QUP bus (6, 7) and core clocks (8, 9), engine 2 (12)
		Or (VOTE, 0x13C0, VOTE)
		Store (100, Local0)
		While (LAnd (And (Or (Or (BUS0, BUS1), ENGC), 0x80000000), LGreater (Local0, Zero)))
		{
			Stall (10)
			Decrement (Local0)
		}
		If (LEqual (Local0, Zero))
		{
			// Without clocks an access to the engine could stop the bus
			Return
		}

		// What the stock driver sets once and qci2c_i.sys does not
		Store (One, QCFG)
		And (Add (ShiftRight (RXHW, 16), 0x3E), 0x3F, Local1)
		Store (Local1, RFRW)
		And (Add (Local1, 0x3F), 0x3F, RXWM)
		Store (0x03001E37, SIEN)
	}

	Method (_CRS, 0x0, NotSerialized) {
		Name (RBUF, ResourceTemplate ()
		{
			Memory32Fixed (ReadWrite, 0x04A88000, 0x00004000)
			Interrupt(ResourceConsumer, Level, ActiveHigh, Exclusive, , , ) {361}
		})
		Return (RBUF)
	}
}

//
// Touch controller ILITEK ILI2130: HID over I2C, descriptor at register 1
//
Device (TSC1)
{
	Name (_HID, "ILTK0001")
	Name (_CID, "PNP0C50")
	Name (_UID, 1)
	Name (_DEP, Package (0x02)
	{
		\_SB.GIO0,
		\_SB.I2C3
	})

	OperationRegion (PINI, SystemMemory, 0x00550000, 0x04)
	Field (PINI, DWordAcc, NoLock, Preserve)
	{
		INTC, 32
	}
	OperationRegion (PINR, SystemMemory, 0x00556000, 0x08)
	Field (PINR, DWordAcc, NoLock, Preserve)
	{
		RSTC, 32,
		RSTO, 32
	}

	// Reset. Its supply L9 is on since boot.
	Method (_INI, 0, Serialized)
	{
		Store (0x0003, INTC)	// input, pull up
		Store (0x0002, RSTO)
		Store (0x02C3, RSTC)	// output, pull up, 8 mA
		Sleep (10)
		Store (Zero, RSTO)
		Sleep (20)
		Store (0x0002, RSTO)
		Sleep (300)
	}
	Method (_CRS, 0x0, NotSerialized) {
		Name (RBUF, ResourceTemplate ()
		{
			I2cSerialBusV2 (0x0041, ControllerInitiated, 400000, AddressingMode7Bit, "\\_SB.I2C3", 0, ResourceConsumer, , Exclusive, )
			GpioInt (Level, ActiveLow, Exclusive, PullUp, 0, "\\_SB.GIO0", 0, ResourceConsumer, , ) {80}
		})
		Return (RBUF)
	}
	Method (_DSM, 0x4, NotSerialized) {
		If (LEqual (Arg0, ToUUID ("3cdff6f7-4267-4555-ad05-b30a3d8938de")))
		{
			// Function 0: which functions exist
			If (LEqual (Arg2, Zero))
			{
				If (LEqual (Arg1, One))
				{
					Return (Buffer (One) {0x03})
				}
				Return (Buffer (One) {0x00})
			}
			// Function 1: register of the HID descriptor
			If (LEqual (Arg2, One))
			{
				Return (One)
			}
		}
		Return (Buffer (One) {0x00})
	}
}
