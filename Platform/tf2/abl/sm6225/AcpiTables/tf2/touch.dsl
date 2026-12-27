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
