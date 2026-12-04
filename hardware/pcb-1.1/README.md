# PCB 1.1 (hardware revision 2)

Design and fabrication data for the board that runs firmware 2.x, exported from EasyEDA Pro on 2026-12-04.

<p align="center">
  <a href="https://oshwlab.com/knollfelix004/project_fegzdygg"><img src="https://img.shields.io/badge/OSHWLab-Open%20and%20fork%20the%20design-1677ff?style=for-the-badge" alt="Open the design on OSHWLab" /></a>
</p>

The design lives on [OSHWLab](https://oshwlab.com/knollfelix004/project_fegzdygg), where it opens in EasyEDA Pro in the browser. Fork it there to change the board, or order it from the editor with assembly in one go. The project is an entry in [EasyEDA Spark 2026](https://oshwlab.com/activities/stars2026).

<p align="center">
  <img src="../../doc/assets/pcb_render.jpg" width="49%" alt="3D render of PCB 1.1" />
  <img src="../../doc/assets/pcb_layout.png" width="49%" alt="PCB 1.1 layout, all layers" />
</p>

## Files

| File | Content |
|---|---|
| [`HydroNodeStation.epro2`](HydroNodeStation.epro2) | Complete EasyEDA Pro project (schematic, PCB, 3D), for working offline or archiving. Import it into EasyEDA Pro from the File menu |
| [`schematic.pdf`](schematic.pdf) | Full schematic, one sheet |
| [`pcb-layers.pdf`](pcb-layers.pdf) | Assembly drawing, then every layer: silkscreen, paste and solder mask, top, inner 1 (ground), inner 2, bottom, outline, all layers combined |
| [`gerber.zip`](gerber.zip) | Gerber and drill files for any 4-layer fab |
| [`bom.xlsx`](bom.xlsx), [`bom.csv`](bom.csv) | Bill of materials with LCSC part numbers. The `.xlsx` goes to JLCPCB, the `.csv` reads on GitHub |
| [`cpl.xlsx`](cpl.xlsx), [`cpl.csv`](cpl.csv) | Pick and place positions for the assembly service, all parts on the top side |

## Board facts

| | |
|---|---|
| Size | 70 x 50 mm, 4 layers, M3 mounting holes |
| Stackup | Top signal, inner 1 continuous ground, inner 2 signal, bottom signal |
| Parts | 117 placed parts, all on the top side |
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

**From OSHWLab (easiest).** Open the [project](https://oshwlab.com/knollfelix004/project_fegzdygg), open the PCB in the editor and order through JLCPCB. EasyEDA hands over Gerber, BOM and pick and place in one step.

**From these files.**

1. Upload `gerber.zip` at JLCPCB or any other fab: 4 layers, 1.6 mm, standard process.
2. Enable SMT assembly on the top side and upload `bom.xlsx` and `cpl.xlsx`.
3. Let the fab place at least the STM32WLE5, the balun U11 and the RF switch U13. They are fine-pitch parts, and hand soldering them is where most rebuilds fail.

Licence: [CERN-OHL-S v2](../../LICENSE).
