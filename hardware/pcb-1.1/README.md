# PCB 1.1 (hardware revision 2)

Fabrication data for the board that runs firmware 2.x. Exported from EasyEDA Pro on 2026-12-04.
The live, forkable project is on [OSHWLab](https://oshwlab.com/knollfelix004/project_fegzdygg).

| File | Content |
|---|---|
| [`schematic.pdf`](schematic.pdf) | Full schematic, one sheet |
| [`pcb-layers.pdf`](pcb-layers.pdf) | Assembly drawing, then every layer: silkscreen, paste and solder mask, top, inner 1 (ground), inner 2, bottom, outline, all layers combined |
| [`gerber.zip`](gerber.zip) | Gerber and drill files for any 4-layer fab |
| [`bom.csv`](bom.csv) | Bill of materials with LCSC part numbers, readable in any viewer |
| [`bom.xlsx`](bom.xlsx) | The same BOM in the format JLCPCB assembly accepts |

<p align="center">
  <img src="../../doc/assets/pcb_render.jpg" width="49%" alt="3D render of PCB 1.1" />
  <img src="../../doc/assets/pcb_layout.png" width="49%" alt="PCB 1.1 layout, all layers" />
</p>

## Board facts

| | |
|---|---|
| Size | 70 x 50 mm, 4 layers, M3 mounting holes |
| Stackup | Top signal, inner 1 continuous ground, inner 2 signal, bottom signal |
| Parts | 120 placed parts, all SMD except connectors, headers and the DIP switch |
| RF | 50 ohm traces at 868 MHz, ground via fence, U.FL connector (JP1) |

## Connectors

| Ref | Type | Pins | Use |
|---|---|---|---|
| U9 | Screw terminal, 4 | GND, SOLAR, BAT+, GND | Solar panel and battery |
| CN1 | JST PH, 2 | BAT+, GND | Battery, parallel to U9 |
| SW3 | Slide switch | | Battery on and off |
| P1 | Screw terminal, 6 | 5V, 3V3, GND, SDA, SCL, SOLAR | Cable to the Stevenson screen |
| P4 | Screw terminal, 6 | PA5, PA4, PA3, PA10, GND, 3V3SW | Contact counters (rain, wind), 1-Wire, spare IO |
| CN2 | JST SH, 4 (Qwiic) | GND, 3V3, SDA, SCL | Extra I2C sensor |
| H7 | Header, 5 | RST, CLK, DIO, GND, GND | SWD for the ST-Link |
| H1 | Header, 5 | GND, VCC, TX, RX, BOOT | USART1 trace and bootloader |
| H2, H3, H9, H10 | Headers | see silkscreen | Test points and spare pins |
| JP1 | U.FL | | 868 MHz antenna, use a U.FL to SMA pigtail |
| U7 | DIP switch, 4 | | 1 and 2 LEDs, 3 debug profile, 4 installation mode |

H7 has no VCC reference pin. An original ST-LINK/V2 then reports "Target voltage 0 V" and does not connect.
Use a clone or wire VCC from H1 or H9 to the VREF pin of the programmer.

## Ordering

1. Upload `gerber.zip` at JLCPCB or any other fab: 4 layers, 1.6 mm, standard process.
2. For assembly, upload `bom.xlsx` together with the pick and place file. The easiest path is ordering straight
   from the OSHWLab project, where EasyEDA generates both files for you.
3. Assemble at least the STM32WLE5, the balun U11 and the RF switch U13 by machine. They are fine pitch parts,
   and hand soldering them is where most reproduction attempts fail.

Licence: [CERN-OHL-S v2](../../LICENSE).
