# LED Controller (ESP32-C3-Mini)

<table>
	<tr>
		<td><img src="Images/top_layer.png" alt="PCB Top" width="420" /></td>
		<td><img src="Images/bottom_layer.png" alt="PCB Bottom" width="420" /></td>
	</tr>
</table>


## Power
- Input: 12 or 24 VDC on J1 connector

> **_NOTE:_** This version can run up to 5A !!


## Connections for Digital LED
- DO (DATA) 
- LED+ = VCC
- LED- = GND

## Connections for Classic LED
- LED+ = VCC
- Dim- = GND

## External Switch (Momentary)

- S1 - Dim down
- S2 - Dim up
- Com - Second connection on the switch (common for both)


## GPIO Config

- IO2: Strapping pin — pulled HIGH via R9 (10 KΩ to 3V3). Selects GPIO-JTAG mode at boot (USB-JTAG/Serial disabled). Must be LOW at power-on to enable the built-in USB-JTAG/USB-Serial debug interface.
- IO4: DATA LED
- IO5: PWM LED
- IO6: Dim Up
- IO7: Dim Down
- TXD0/RXD0: 
- EN: reset/enable
- BOOT: bootloader (IO09)

## Design Notes

### Buck Converter (IC1 — L6983N33QTR)
- **Pin 6 (VBIAS)** and **Pin 7 (FB/VOUT)** are both connected to the 3V3 output net via a small copper area with vias. This is correct and required for the fixed-output variant: VBIAS is internally tied to VOUT through a 10 Ω internal resistor and must be connected externally to the VOUT capacitor; FB/VOUT is the output sense point for the fixed 3.3 V feedback network. Both pins carry only low-level signal currents, so the small pour with vias is adequate.

### GPIO2 Strapping Pin (IO2)
- R9 (10 KΩ) pulls IO2 HIGH to 3V3 at power-on. This selects **GPIO-JTAG** mode on the ESP32-C3, which disables the chip's built-in USB-JTAG/USB-Serial interface. If USB-JTAG debugging is needed in future, remove R9 (or replace with a solder-bridge jumper) so GPIO2 is LOW at boot.




