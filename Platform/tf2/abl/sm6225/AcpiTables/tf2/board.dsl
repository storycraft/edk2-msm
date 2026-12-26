//
// Parts on the board without an ACPI ID of their own, from the stock device tree and its overlay 0. PRP0001 is the ACPI
// ID for "see the device tree name in _DSD". GPIO numbers are those of the TLMM (GIO0).
//

// Camera control interface: two I2C buses, the second one (GPIO 29 and 30) has the first GPIO expander
Device (CCI0)
{
	Name (_HID, "PRP0001")
	Name (_UID, 10)
	Name (_CCA, 0)
	Name (_CRS, ResourceTemplate ()
	{
		Memory32Fixed (ReadWrite, 0x05C1B000, 0x00001000)
		Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive, , , ) {238}
	})
	Name (_DSD, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"compatible", Package () {"qcom,cci-v1.2", "qcom,cci"}}
		}
	})
	Device (BUS1)
	{
		Name (_ADR, 1)
	}
}

// I2C bus made of two GPIOs: 83 data, 84 clock
Device (I2CG)
{
	Name (_HID, "PRP0001")
	Name (_UID, 11)
	Name (_DEP, Package (0x01)
	{
		\_SB.GIO0
	})
	Name (_CRS, ResourceTemplate ()
	{
		GpioIo (Exclusive, PullUp, 0, 0, IoRestrictionNone, "\\_SB.GIO0", 0, ResourceConsumer, , ) {83}
		GpioIo (Exclusive, PullUp, 0, 0, IoRestrictionNone, "\\_SB.GIO0", 0, ResourceConsumer, , ) {84}
	})
	Name (_DSD, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"compatible", "i2c-gpio"},
			Package () {"sda-gpios", Package () {\_SB.I2CG, 0, 0, 0}},
			Package () {"scl-gpios", Package () {\_SB.I2CG, 1, 0, 0}},
			Package () {"i2c-gpio,delay-us", 20}
		}
	})
}

// GPIO expander 1 (Awinic AW95016, 16 pins) on the camera bus
Device (GEX1)
{
	Name (_HID, "PRP0001")
	Name (_UID, 21)
	Name (_DEP, Package (0x02)
	{
		\_SB.GIO0,
		\_SB.CCI0.BUS1
	})
	Name (_CRS, ResourceTemplate ()
	{
		I2cSerialBusV2 (0x0020, ControllerInitiated, 100000, AddressingMode7Bit, "\\_SB.CCI0.BUS1", 0, ResourceConsumer, , Exclusive, )
		GpioInt (Level, ActiveLow, Exclusive, PullDefault, 0, "\\_SB.GIO0", 0, ResourceConsumer, , ) {66}
		GpioIo (Exclusive, PullDefault, 0, 0, IoRestrictionOutputOnly, "\\_SB.GIO0", 0, ResourceConsumer, , ) {49}
	})
	Name (_DSD, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"compatible", "awinic,aw95016_ex1"},
			Package () {"label", "aw95016_ex1"},
			Package () {"reset-gpio", Package () {\_SB.GEX1, 1, 0, 0}},
			Package () {"irq-gpio", Package () {\_SB.GEX1, 0, 0, 0}}
		}
	})
}

// GPIO expander 2 on the I2C bus of the touch controller
Device (GEX2)
{
	Name (_HID, "PRP0001")
	Name (_UID, 22)
	Name (_DEP, Package (0x02)
	{
		\_SB.GIO0,
		\_SB.I2C3
	})
	Name (_CRS, ResourceTemplate ()
	{
		I2cSerialBusV2 (0x0020, ControllerInitiated, 400000, AddressingMode7Bit, "\\_SB.I2C3", 0, ResourceConsumer, , Exclusive, )
		GpioInt (Level, ActiveLow, Exclusive, PullDefault, 0, "\\_SB.GIO0", 0, ResourceConsumer, , ) {93}
		GpioIo (Exclusive, PullDefault, 0, 0, IoRestrictionOutputOnly, "\\_SB.GIO0", 0, ResourceConsumer, , ) {68}
	})
	Name (_DSD, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"compatible", "awinic,aw95016"},
			Package () {"label", "aw95016_ex2"},
			Package () {"reset-gpio", Package () {\_SB.GEX2, 1, 0, 0}},
			Package () {"irq-gpio", Package () {\_SB.GEX2, 0, 0, 0}}
		}
	})
}

// GPIO expander 3 on the GPIO bus: pins for the cameras
Device (GEX3)
{
	Name (_HID, "PRP0001")
	Name (_UID, 23)
	Name (_DEP, Package (0x02)
	{
		\_SB.GIO0,
		\_SB.I2CG
	})
	Name (_CRS, ResourceTemplate ()
	{
		I2cSerialBusV2 (0x0020, ControllerInitiated, 25000, AddressingMode7Bit, "\\_SB.I2CG", 0, ResourceConsumer, , Exclusive, )
		GpioInt (Level, ActiveLow, Exclusive, PullDefault, 0, "\\_SB.GIO0", 0, ResourceConsumer, , ) {67}
		GpioIo (Exclusive, PullDefault, 0, 0, IoRestrictionOutputOnly, "\\_SB.GIO0", 0, ResourceConsumer, , ) {60}
	})
	Name (_DSD, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"compatible", "awinic,aw95016"},
			Package () {"label", "aw95016_ex3"},
			Package () {"reset-gpio", Package () {\_SB.GEX3, 1, 0, 0}},
			Package () {"irq-gpio", Package () {\_SB.GEX3, 0, 0, 0}}
		}
	})
}

// Status LEDs
Device (LEDS)
{
	Name (_HID, "PRP0001")
	Name (_UID, 30)
	Name (_DEP, Package (0x01)
	{
		\_SB.GIO0
	})
	Name (_CRS, ResourceTemplate ()
	{
		GpioIo (Exclusive, PullDefault, 0, 0, IoRestrictionOutputOnly, "\\_SB.GIO0", 0, ResourceConsumer, , ) {31}
		GpioIo (Exclusive, PullDefault, 0, 0, IoRestrictionOutputOnly, "\\_SB.GIO0", 0, ResourceConsumer, , ) {71}
		GpioIo (Exclusive, PullDefault, 0, 0, IoRestrictionOutputOnly, "\\_SB.GIO0", 0, ResourceConsumer, , ) {50}
		GpioIo (Exclusive, PullDefault, 0, 0, IoRestrictionOutputOnly, "\\_SB.GIO0", 0, ResourceConsumer, , ) {106}
	})
	Name (_DSD, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"compatible", "gpio-leds"}
		},
		ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
		Package ()
		{
			Package () {"led-red", "LED0"},
			Package () {"led-green", "LED1"},
			Package () {"led-yellow", "LED2"},
			Package () {"led-camera", "LED3"}
		}
	})
	Name (LED0, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"gpios", Package () {\_SB.LEDS, 0, 0, 0}},
			Package () {"label", "red"},
			Package () {"default-state", "off"},
			Package () {"retain-state-suspended", 1}
		}
	})
	Name (LED1, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"gpios", Package () {\_SB.LEDS, 1, 0, 0}},
			Package () {"label", "green"},
			Package () {"default-state", "on"},
			Package () {"retain-state-suspended", 1}
		}
	})
	Name (LED2, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"gpios", Package () {\_SB.LEDS, 2, 0, 0}},
			Package () {"label", "yellow"},
			Package () {"default-state", "off"},
			Package () {"retain-state-suspended", 1}
		}
	})
	Name (LED3, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"gpios", Package () {\_SB.LEDS, 3, 0, 0}},
			Package () {"label", "camera"},
			Package () {"default-state", "off"},
			Package () {"retain-state-suspended", 1}
		}
	})
}

// Signals of the secure processor, low = active: tamper alarm and buzzer request
Device (SPSG)
{
	Name (_HID, "PRP0001")
	Name (_UID, 31)
	Name (_DEP, Package (0x01)
	{
		\_SB.GIO0
	})
	Name (_CRS, ResourceTemplate ()
	{
		GpioInt (Edge, ActiveBoth, ExclusiveAndWake, PullDefault, 1500, "\\_SB.GIO0", 0, ResourceConsumer, , ) {0}
		GpioInt (Edge, ActiveBoth, ExclusiveAndWake, PullDefault, 1500, "\\_SB.GIO0", 0, ResourceConsumer, , ) {4}
	})
	Name (_DSD, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"compatible", "gpio-keys"}
		},
		ToUUID ("dbb8e3e6-5886-4ba6-8795-1319f52a966b"),
		Package ()
		{
			Package () {"sp_alarm", "KEY0"},
			Package () {"sp_buzz", "KEY1"}
		}
	})
	Name (KEY0, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"gpios", Package () {\_SB.SPSG, 0, 0, 1}},
			Package () {"label", "sp_alarm_ap"},
			Package () {"linux,input-type", 1},
			Package () {"linux,code", 249},
			Package () {"debounce-interval", 15},
			Package () {"wakeup-source", 1}
		}
	})
	Name (KEY1, Package ()
	{
		ToUUID ("daffd814-6eba-4d8c-8a91-bc9bbf4aa301"),
		Package ()
		{
			Package () {"gpios", Package () {\_SB.SPSG, 1, 0, 1}},
			Package () {"label", "sp_buzz_ap"},
			Package () {"linux,input-type", 1},
			Package () {"linux,code", 250},
			Package () {"debounce-interval", 15},
			Package () {"wakeup-source", 1}
		}
	})
}
