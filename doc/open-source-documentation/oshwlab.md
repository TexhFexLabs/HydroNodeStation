<!--
Source of the OSHWLab project page: https://oshwlab.com/knollfelix004/project_fegzdygg
Published 2026-12-11. Everything below the line is pasted into "Project Details" in Markdown mode.
Images are hosted by OSHWLab (image.easyeda.com); OSHWLab does not display external image links.

Page fields:
  Project name:  HydroNode Station: Open Solar LoRaWAN Station for Any Sensor and Any Place
  Summary:       Open source solar LoRaWAN station. No mains, no Wi-Fi, no SIM. Weather and air quality built in, open inputs for any sensor and any use case.
  Tags (max 3):  Spark 2026, LoRa/LoRaWAN, Environmental Monitoring
  Licence:       CERN-OHL-S-2.0
  Attachments:   hydroNodeStation_outdoor_screen.3mf, hydroNodeStation_outdoor_box.3mf, demo video (MP4, under 50 MB)
-->

# HydroNode Station: Open Solar LoRaWAN Station for Any Sensor and Any Place

---

[![Watch the film: HydroNode Station](https://image.easyeda.com/oshwhub/pullImage/363edd122a35455184e56530f9976cff.jpg)](https://youtu.be/3RZahAhvEDU)

**Watch the 2 minute film on [YouTube](https://youtu.be/3RZahAhvEDU)**, or the [Short](https://youtube.com/shorts/yhw5JQL7X1M) and the [post on X](https://x.com/TexhFex/status/2131448936724377758).

I wanted to know what the air on my street is really like. The nearest official station was kilometres away, and every DIY station I found needed a socket, Wi-Fi or a SIM card. So I designed one that needs none of them.

HydroNode Station runs on a 570 mW solar panel and a single LiPo cell. Every three minutes it sends its readings over LoRaWAN, which reaches kilometres with very little energy. Out of the box it measures temperature, humidity, pressure, CO2, fine dust and UV. What I am most proud of, though, is how open the board is in every direction, so you can turn it into the station *your* place needs: a soil probe on a field, a level sensor on a river, an air quality node outside a school.

Revision 2 has been outdoors since October 2026, through rain and frost, and you can watch it live right now, no account needed:

**Live data from this station: https://hydronode.tech/stations/public/0f1df7db-473a-45fd-a4a0-1dfb69802d19**

![HydroNode Station on the balcony: 3D-printed Stevenson screen and the board enclosure with antenna](https://image.easyeda.com/oshwhub/pullImage/87d1f06168f84f9aaf1c6b2385e60f3a.jpg)

| | |
|---|---|
| **Status** | Revision 2 (PCB 1.1, firmware 2.2.0), outdoors since October 2026, live data |
| **Power** | 570 mW solar panel, 1200 mAh LiPo, no mains |
| **Radio** | LoRaWAN Class A, EU868. Works with Helium, The Things Network and ChirpStack |
| **Board** | 4 layers, 70 x 50 mm, STM32WLE5 with MCU and LoRa radio on one chip |
| **Design and fabrication** | 100 percent EasyEDA Pro, assembled by JLCPCB (117 parts, one side) |
| **Open inputs** | Qwiic/I2C, 1-Wire, two pulse counters, spare GPIO, switchable 3.3 V |
| **Cost** | About 200 EUR for 5 assembled boards, sensors from under 30 USD |
| **Licences** | Hardware CERN-OHL-S v2, firmware MIT, docs CC BY-SA 4.0 |
| **Firmware and guides** | https://github.com/TexhFexLabs/HydroNodeStation |

---

## Why power and connectivity are the real problem

Air quality is a public health issue, and our weather is getting more extreme. Yet the data most of us would actually need, the data for *this* street, *this* field, *this* stretch of river, mostly does not exist. Official stations are expensive, need mains power and stand at a handful of places per city.

Good sensors are cheap today. What keeps a station away from the places with the biggest data gaps is the cable it needs and the network it depends on. A station that needs a socket can only stand where there already is one.

So the goal was never "a weather station". The goal was a station that can stand anywhere, runs for months without anyone touching it, and that anyone can rebuild at a cost that fits their budget. Weather and air quality is simply the first thing I built with it.

---

## One board, many places

![Any sensor, any use case: Qwiic/I2C, 1-Wire, two pulse counters, spare GPIO. Fields, forests, rivers, greenhouses, rooftops, city streets](https://image.easyeda.com/oshwhub/pullImage/d49286ee3b7d4642aa261ecd3b7b3e2e.jpg)

The six sensors in the reference build are a starting point. PCB 1.1 has room for more, and LoRaWAN carries the data from places where there is no Wi-Fi at all.

| Input | Where on the board | Good for | Status |
|---|---|---|---|
| Qwiic / I2C | Connector CN2, plus the sensor bus on P1 | Almost any modern sensor: soil moisture, distance, VOC, light, gas | Hardware ready. Every place for your driver is marked `ADD YOUR SENSOR` in the source, with a step by step guide |
| 2 pulse counters | Terminal P4 | Rain gauge, anemometer, water or gas meter | In the firmware, off by default |
| 1-Wire | Terminal P4 | DS18B20 probes for soil and water temperature | Hardware ready, driver still to write |
| Spare GPIO | Terminal P4 | A float switch, a door contact, a relay | Hardware ready |
| Switchable 3.3 V | Terminal P4 | Sensors that have to be cut off completely between readings | Works today, one function call |

I want to be honest about that last column. The hardware is there for all of it, and the firmware is built so that adding a sensor is a clear, documented job rather than a rewrite. But not every driver exists yet. That is exactly where I would love help from people who want to use the board for something I have not thought of.

Here is what I have in mind.

### Fields and greenhouses

A capacitive soil moisture sensor on the Qwiic port, a DS18B20 in the ground on 1-Wire and a tipping bucket rain gauge on a pulse counter. That turns the station into a small field node that tells you when to water and warns you about frost at night. In a greenhouse the built-in sensors already cover temperature, humidity and CO2, which is most of what growers care about. Fields rarely have a socket, and they almost never have Wi-Fi. That is the situation this board was designed for.

### Rivers and flood warning

A distance sensor above the water (ultrasonic or radar, both exist with I2C) measures the water level, and a probe on 1-Wire measures water temperature. With the three minute interval, or shorter through a downlink when the level starts rising, a small creek gets an early warning system that costs a fraction of a professional gauge. The station keeps working when the power fails, which is exactly when you need it.

### Streets, schools and city climate

This is the reference build as it stands: CO2, PM1 to PM10, temperature, humidity and UV. Mounted on a street lamp, a balcony or a school fence, it shows how traffic, heat and air quality change from one block to the next. Ten stations across a neighbourhood tell you more than one official station for the whole city. Because the data is public on the dashboard, a school class can work with its own measurements.

### Forests and research

Long term measurements in places without infrastructure: humidity and temperature for forest fire risk, microclimate studies, citizen science. The board reports its own health (battery, solar harvest, faults and restarts) so you know whether a gap in the data is the weather or the station. Every channel, every packet format and the decoder are documented, so a research group can take the data into their own pipeline.

Have another idea for it? Tell me in the comments. I read all of them, and good ideas end up on the roadmap.

---

## What the reference build measures

![The assembled PCB 1.1, top side](https://image.easyeda.com/oshwhub/pullImage/6ff827f30cd5481893bbe2fca21c3b78.jpg)

| Quantity | Sensor | Notes |
|---|---|---|
| CO2 | Sensirion **SCD41** | Photoacoustic NDIR, plus or minus 40 ppm, single shot |
| Fine dust | Sensirion **SPS30** | PM1.0, PM2.5, PM4, PM10 and particle counts |
| Temperature and humidity | Sensirion **SHT45** | Plus or minus 0.1 °C and 1.0 % RH |
| Pressure | Bosch **BMP390** | Plus or minus 0.5 hPa |
| UV index and light | Lite-On **LTR390** | Needs a UV-transmitting window, see the enclosure section |
| Battery | Maxim **MAX17048** | Fuel gauge with charge rate, on the board |
| Solar input | TI **INA226** | Voltage, current, power, harvested energy and sunshine share, on the board |
| Board temperature | STM32 internal | Sent with every uplink |

The sensor set changed during development, and I kept the reasons in the documentation. The BME280 became an SHT45 plus a BMP390, because that combination is more accurate and uses less power at about the same price. The analog VEML6075 became an LTR390 with native I2C. A noise channel was tested and dropped to keep the power budget honest. If you rebuild this, you get the second iteration of those decisions, not my first guess.

![The public dashboard of the station on hydronode.tech](https://image.easyeda.com/oshwhub/pullImage/674cef1317774694bd9e0748de24f298.jpg)

---

## The hardware

![PCB 1.1 installed in the printed enclosure, with the antenna pigtail and the cable to the sensor head](https://image.easyeda.com/oshwhub/pullImage/6dd0ec799a3246d3a381735bc43b13cc.jpg)

Everything was designed from scratch in EasyEDA Pro, in the browser, and ordered from JLCPCB straight out of the editor.

![The 3D view of PCB 1.1 in EasyEDA Pro](https://image.easyeda.com/oshwhub/pullImage/a84bb433329a41709c0a6a2e15200769.jpg)

### A bare STM32WLE5 instead of a radio module

Most open LoRaWAN nodes use a ready made radio module. That is the easy way, but you give up control over the RF front end, board space and money for the module. This board carries the bare **STM32WLE5CCU6**, which has the microcontroller and the LoRa radio on one die, and builds the RF chain itself: a **BALFHB-WL-02D3** balun and a **BGS12SN6** switch give matched transmit and receive paths at 868 MHz. The traces are 50 ohm controlled impedance, and a dense via fence ties the RF section to the ground layer.

The RF layout took more time than everything else on the board together. It is also where most of the reusable value sits. If you fork this, you get an RF section that has been iterated and measured, not copied from a datasheet sketch. When I started, I could not find an open STM32WLE5 reference design with a sensor set like this, and closing that gap is the main thing I wanted to give back.

### Stackup and connectors

Four layers: signals and supply on top and bottom, a continuous ground plane on inner 1, a second signal layer on inner 2. Short return paths keep noise away from I2C and the control lines.

- **U9**, 4-pin screw terminal: solar panel and battery. A JST PH socket in parallel and a slide switch to cut the cell.
- **P1**, 6-pin terminal: I2C, 3.3 V, 5 V and the panel lead to the sensor head.
- **P4**, 6-pin terminal: two pulse counters, 1-Wire, spare GPIO and the switchable 3.3 V rail.
- **CN2**, Qwiic: one more I2C sensor, or a whole chain of them.
- A 4-way DIP switch for LEDs, debug profile and installation mode, SWD and UART headers, and test pads on every rail and on I2C. A board you cannot probe is a board you cannot debug.
- The antenna connects through U.FL and a pigtail to an SMA bulkhead on the box.

![PCB 1.1 layout in EasyEDA Pro](https://image.easyeda.com/oshwhub/pullImage/06e1db5a47094f67b25d424416ef94fd.jpg)

### Power path

```
Solar panel --> INA226 --> BQ25185 --> 1S LiPo --> TPS63900 #1 --> 3.3 V, always on
6.91 V          (meter)    (charger)   1200 mAh                     MCU, radio, sensors
570 mW                                 2.5-4.2 V   TPS63900 #2 --> 5 V for the SPS30
                                                   TPS63900 #3 --> 3.3 V switchable, for your sensors
```

Three **TPS63900** buck-boost converters instead of LDOs. They hold 3.3 V over the whole battery curve with under half a microamp of quiescent current. Sensor accuracy and transmit power stay the same whether the cell is full or nearly empty, and the battery is used down to its last useful volt. The **BQ25185** charges from the panel and keeps the system running while it does. The **MAX17048** reports the real state of charge with every packet, and the **INA226** measures the panel every 8 seconds, so you can see the energy budget of a station from your desk.

The deployed station uses an AnySolar SOLAR CELL G3 THIN (6.91 V open circuit, 570 mW) with a 1200 mAh cell. Please do not go smaller on the panel. Several grey days in a row will drain a small system.

![Full schematic of PCB 1.1](https://image.easyeda.com/oshwhub/pullImage/2366cea1ccad463fb33c75bc39ca51ed.jpg)

![Fresh boards from JLCPCB, still in the bubble wrap](https://image.easyeda.com/oshwhub/pullImage/afaba3a1a98742948899a52e0610b121.jpg)

---

## The firmware

The firmware runs a fixed three minute cycle, adjustable from 30 to 3600 seconds over the air. Fixed means predictable: predictable energy per cycle, predictable battery life, predictable data.

```
STOP2 sleep --> SPS30 wakes (T-16.5 s) --> SCD41 settling shot (T-12 s)
     ^                                              |
     |                                  SCD41 real shot (T-6 s)
     |                                              v
     +-- radio off, sensors asleep <-- LoRaWAN uplink <-- read all, pack
```

The two interesting sensors are slow. Instead of keeping the MCU awake while they measure, the firmware schedules them backwards from the transmit slot and sleeps through their measurement time. The SCD41 runs two power-cycled single shots, and only the second one is sent, because the first reading after power-up is measurably wrong. CO2 is measured every fifth uplink and fine dust every tenth, so the expensive sensors do not run every cycle.

### Change it without climbing up to it

An unattended station is only maintainable if you can change it over the air. Downlinks on fPort 2:

| Command | What it does |
|---|---|
| `10 HH LL` | Set the send interval, 30 to 3600 s, stored in flash |
| `11` | Run an SPS30 fan cleaning cycle |
| `12` | Status report: open problems and firmware version on fPort 99, settings on fPort 6 |
| `14 ...` | Set the interval and all four battery thresholds in one command |
| `FF` | Restart |

Every command is acknowledged on fPort 99, and so are faults, missing sensors, rejoins and every restart with its reason. The backend sees what the station sees.

### Built to survive on its own

- **Battery policy with hysteresis.** Below 3500 mV the interval doubles. Below 3300 mV radio and sensors pause until the voltage recovers. Two readings below 3200 mV put the station into Standby with an hourly check. All four thresholds can be changed by downlink.
- **Recovery everywhere.** Watchdog and progress recovery, a daily link check with rejoin, and two CRC-protected flash snapshots, so a station does not brick itself in the field.
- **A real bug, caught by a test.** The uplink alarm overflowed after 49.71 days, which is 2^32 milliseconds. A node built before the fix would have stopped sending after seven weeks without any error. The regression test that found it ships in the repository, together with host tests that run without any hardware.
- **Compact binary payload**, because every byte on air costs energy. The decoder is published.

### Where the data goes

```
Network server --HTTPS webhook--> HydroNode API --> validation --> database
Helium, TTN or ChirpStack                                            |
                                              public dashboard, iOS and Android apps
```

The network server posts every uplink to a plain HTTPS webhook. You can use the free HydroNode backend (up to 20 sensors per account, public dashboard, alerts, apps), or point the webhook at your own server. The decoder is open, so nothing is locked to my infrastructure.

---

## Measured power, including the part I have not solved

These numbers come from a PPK2 on the revision 1 board, not from datasheet arithmetic. A matched measurement on revision 2 is still to come.

| Source | Interval | Charge per event | Per day | mC per day |
|---|---|---|---|---|
| Baseline, 1.1 mA | | | | 95,040 |
| LoRa uplink, +0.7 mA for 10 s | 3 min | 7 mC | 480 | 3,360 |
| SCD41 | 15 min | 77 mC | 96 | 7,392 |
| SPS30, 55 mA for 30 s | 30 min | 1,617 mC | 48 | 77,616 |
| **Total** | | | | **183,408** |

That is 50.9 mAh per day, or about **24 days on a 1200 mAh cell with no sun at all**.

**The open problem.** The baseline is 1.1 mA. If you add up the sleep currents of every part on the board, you get about 5.7 microamps. That is a factor of roughly 200. My suspects are SCD41 IR source leakage, the BQ25185 quiescent current and leakage paths on the PCB. I have not proven the root cause yet.

I am publishing this instead of rounding it away, because anyone rebuilding the board deserves the real number before ordering parts. And if you have chased leakage on an STM32WL before, you can now actually help. The issue is open on GitHub.

---

## The enclosure

![The ring of the Stevenson screen on the 3D printer](https://image.easyeda.com/oshwhub/pullImage/7824b38263ff4d6d8b91955b79a179d2.jpg)

The sensors sit in a 3D-printed Stevenson screen, designed in Fusion 360 and printed in light grey ASA. The stacked louvres block direct sun and rain while the air moves freely. Without them the housing heats up in the sun and temperature and humidity are simply wrong. ASA, not PLA, because PLA turns brittle outdoors within a season. The board lives in a separate printed box with a cable gland, connected to the screen by one 6-core cable. Both `.3mf` files are attached to this project and print on any normal FDM printer.

![CAD render of the Stevenson screen](https://image.easyeda.com/oshwhub/pullImage/983eb1d921564e92889288b196fa07a5.jpg)

![Printed louvre of the Stevenson screen](https://image.easyeda.com/oshwhub/pullImage/d30ff9575cf04c059c2fc40be96f0117.jpg)

**One detail to budget for: the UV window.** The LTR390 has to see UV through the lid, but normal glass and PETG block most of it and give you a value that is wrong rather than missing. My station uses about 2 mm of polystyrene with a correction factor of 17/13 in the firmware. That works, but polystyrene is not UV stable. UV-transmitting acrylic (PMMA UVT) is the better choice, and quartz or borosilicate is better still for about 50 EUR.

---

## What went wrong on the way

Open hardware is only really useful if the mistakes are published too. Otherwise everyone makes them again.

1. **The TPS63900 section on revision 1 had a wiring error.** I found the root cause together with an experienced power electronics engineer. Until revision 2 arrived, the first station ran on the same chip on a breakout board plugged into the headers. Revision 2 has the corrected layout in the same board outline.
2. **The BQ25185 charger CE pin was not connected to the MCU.** The charger has a 6 hour safety timer. If the firmware cannot reset it, charging just stops after six hours. On a solar node that is fatal, and it would have taken weeks of strange field data to find. Revision 2 routes CE to PA2, and the firmware pulses it every two hours.
3. **The 1.1 mA baseline** is still open, see above.

One more note for winter: the BQ25185 TS pin uses a fixed 10 kOhm resistor in this design, so the charger does not measure battery temperature. For cold sites, add a suitable NTC and check the undervoltage path of your cell.

---

## Build your own

No desktop EDA is needed. Everything happens in the browser.

1. **Open this project in EasyEDA Pro** and fork it with the button at the top of the page.
2. **Order the PCB from JLCPCB** straight from the editor. Four layers, standard process. About 200 EUR for 5 assembled boards including shipping, 2 to 3 weeks.
3. **Turn on SMT assembly.** The STM32WLE5, the balun and the RF switch are fine pitch. Hand soldering them is where most rebuilds fail.
4. **Order the sensors you need.** The BOM on this page has LCSC part numbers. Empty sensor positions cost nothing and break nothing.
5. **Get the rest:** solar panel, 1S LiPo, 868 MHz antenna with U.FL pigtail, 6-core cable, cable gland, UV window, an ST-Link and a USB to UART adapter.
6. **Print the enclosure** from the attached `.3mf` files, in light ASA.
7. **Flash the firmware.** The Device EUI comes from the STM32 unique ID and is printed on the debug UART at boot. You only register it and set your own Join EUI and App Key.
8. **Join Helium, TTN or ChirpStack** and point the HTTP webhook at the HydroNode backend or your own.

The full guide, including toolchain, flashing, configuration and how to add a sensor, is in the [GitHub repository](https://github.com/TexhFexLabs/HydroNodeStation).

| Build | Sensors | Sensor cost |
|---|---|---|
| **Minimal** | Temperature, humidity, pressure (SHT30 as a cheaper substitute) | under 30 USD |
| **Air quality** | Plus LTR390 UV and SCD41 CO2 | around 70 USD |
| **Full** | Everything including the SPS30 | 120 to 150 USD |

---

## Sustainability

- **No grid energy in operation.** Sun in, battery as buffer.
- **Energy as a design rule.** The single chip radio, the buck-boost converters, the scheduled wake-ups and the sleeping sensors all exist to keep the panel small. A smaller panel means less material.
- **LoRaWAN instead of cellular.** No SIM, no carrier load, a tiny amount of energy per byte.
- **Made to last.** UV resistant ASA instead of PLA, so the printed parts survive years outside instead of one summer.
- **Repairable.** Sensors on headers, test points on every rail, no glue, no potting. A dead sensor is a 10 USD part, not a board in the bin.
- **Only what you need.** You populate only the sensors your use case needs.
- **And the purpose itself is environmental:** local air and climate data where decisions are made and where it is missing today.

---

## Open source

| Part | Licence |
|---|---|
| Schematic, PCB, enclosure | [CERN-OHL-S v2](https://cern-ohl.web.cern.ch/) |
| Firmware (my code) | [MIT](https://opensource.org/license/mit) |
| Documentation and media | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) |

Third party parts keep their own licences: ST HAL under BSD-3-Clause, Arm CMSIS under Apache-2.0, Semtech LoRa Basics Modem under BSD-3-Clause.

I chose CERN-OHL-S on purpose. Anyone may build, sell and change the board, but improvements to the hardware come back to the community under the same terms. MIT on the firmware means you can reuse any part of it in your own project without friction.

**On this page:** the full EasyEDA Pro schematic and 4-layer PCB (forkable, with Gerbers and pick and place from the editor), the BOM with LCSC numbers, both `.3mf` models and this documentation.

**On GitHub:** the firmware with a CMake build, the payload decoder, host tests that run without hardware, the build guide, the guide for adding sensors, and the configuration and reliability references: https://github.com/TexhFexLabs/HydroNodeStation

---

## What is next, and where you can help

- **The 1.1 mA baseline.** The most valuable open task. Suspects known, root cause not proven.
- **Drivers for the open inputs.** 1-Wire first, then a soil moisture and a water level example for the Qwiic port.
- **A full winter.** Energy balance logging through the whole season is running. I will not claim year round autonomy before the measurements show it.
- **A better UV window** that is cheap and lasts.
- **CO2 calibration.** A guided forced recalibration with pressure compensation from the BMP390, because automatic self-calibration does not work in power-down single shot mode.
- **More than one station.** The real point of the project is a dense network of them, not a single node on my balcony.

If one of these is your thing, open an issue on GitHub or leave a comment here.

---

## Thank you

![The JLCPCB box with the revision 2 boards](https://image.easyeda.com/oshwhub/pullImage/9a7514dbc23840c0b84b5417fb266916.jpg)

This station exists as real hardware because of three things working together. I designed the complete 4-layer board, RF section included, in EasyEDA Pro in the browser, without a single desktop EDA licence. JLCPCB built and assembled it, and a big thank you goes to them for making the boards and supporting this project. And OSHWLab is where I can share all of it, so anyone can fork it and build their own.

For a student or a hobbyist, that path from schematic to a working station on the balcony is what makes open hardware possible at all.

**Build one, put it somewhere that has no data yet, and tell me what you measured.**

Live data: https://hydronode.tech/stations/public/0f1df7db-473a-45fd-a4a0-1dfb69802d19
