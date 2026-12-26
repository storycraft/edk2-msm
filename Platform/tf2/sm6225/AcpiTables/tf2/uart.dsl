//
// UARTs of the QUPv3 block, from the stock device tree. QCOM0236 is the UART of the SDM845, the same block and the
// same generation of IDs as the I2C and GPIO controllers in touch.dsl and qcgpio.dsl.
//
// SE0, GPIO 2 and 3: secure processor MH1903 (card reader), 115200 8N1. ttyHS2 in Android
Device (UAR0)
{
	Name (_HID, "QCOM0236")
	Alias (\_SB.PSUB, _SUB)
	Name (_UID, 0)
	Name (_CCA, 0)
	Method (_CRS, 0x0, NotSerialized) {
		Name (RBUF, ResourceTemplate ()
		{
			Memory32Fixed (ReadWrite, 0x04A80000, 0x00004000)
			Interrupt(ResourceConsumer, Level, ActiveHigh, Exclusive, , , ) {359}
		})
		Return (RBUF)
	}
}

// SE1, GPIO 69 and 70
Device (UAR1)
{
	Name (_HID, "QCOM0236")
	Alias (\_SB.PSUB, _SUB)
	Name (_UID, 1)
	Name (_CCA, 0)
	Method (_CRS, 0x0, NotSerialized) {
		Name (RBUF, ResourceTemplate ()
		{
			Memory32Fixed (ReadWrite, 0x04A84000, 0x00004000)
			Interrupt(ResourceConsumer, Level, ActiveHigh, Exclusive, , , ) {360}
		})
		Return (RBUF)
	}
}

// SE3, GPIO 8 to 11 with flow control: Bluetooth of the WCN3990 in the device tree. Wakes with GPIO 11 (RX)
Device (UAR3)
{
	Name (_HID, "QCOM0236")
	Alias (\_SB.PSUB, _SUB)
	Name (_UID, 3)
	Name (_DEP, Package (0x01)
	{
		\_SB.GIO0
	})
	Name (_CCA, 0)
	Method (_CRS, 0x0, NotSerialized) {
		Name (RBUF, ResourceTemplate ()
		{
			Memory32Fixed (ReadWrite, 0x04A8C000, 0x00004000)
			Interrupt(ResourceConsumer, Level, ActiveHigh, Exclusive, , , ) {362}
			GpioInt (Edge, ActiveLow, Exclusive, PullDown, 0, "\\_SB.GIO0", 0, ResourceConsumer, , ) {11}
		})
		Return (RBUF)
	}
}

// SE4, GPIO 12 and 13: debug console
Device (UAR4)
{
	Name (_HID, "QCOM0236")
	Alias (\_SB.PSUB, _SUB)
	Name (_UID, 4)
	Name (_CCA, 0)
	Method (_CRS, 0x0, NotSerialized) {
		Name (RBUF, ResourceTemplate ()
		{
			Memory32Fixed (ReadWrite, 0x04A90000, 0x00004000)
			Interrupt(ResourceConsumer, Level, ActiveHigh, Exclusive, , , ) {363}
		})
		Return (RBUF)
	}
}

// SE5, GPIO 16 and 17
Device (UAR5)
{
	Name (_HID, "QCOM0236")
	Alias (\_SB.PSUB, _SUB)
	Name (_UID, 5)
	Name (_CCA, 0)
	Method (_CRS, 0x0, NotSerialized) {
		Name (RBUF, ResourceTemplate ()
		{
			Memory32Fixed (ReadWrite, 0x04A94000, 0x00004000)
			Interrupt(ResourceConsumer, Level, ActiveHigh, Exclusive, , , ) {364}
		})
		Return (RBUF)
	}
}

