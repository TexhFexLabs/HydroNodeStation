# Configuration reference (firmware 2.0, PCB 1.1)

Firmware 2.0 targets hardware revision 2 (PCB 1.1). Boards of revision 1 stay on firmware 1.6.x: the pin map differs (charger CE, RF switch supply, switched rails, INA226) and 2.0 does not run on them.

For fault recovery, migration and hardware test requirements see [RELIABILITY.md](RELIABILITY.md).

## Credentials

Put production credentials in `stm32_node/LoRaWAN/App/se-identity-local.h`, which is ignored by Git. Use the same four `LORAWAN_DEVICE_EUI`, `LORAWAN_JOIN_EUI`, `LORAWAN_APP_KEY`, and `LORAWAN_GEN_APP_KEY` macro names as in `se-identity.h`. Do not edit the tracked default header or use skip-worktree to hide production keys. Byte lists use comma-separated hexadecimal tokens without `0x`, as in the default header. An all-zero DevEUI selects the silicon-derived ID; a nonzero one is respected.

## Build flags

`Core/Inc/sys_conf.h`:

| Flag | Release | Meaning |
|---|---|---|
| `APP_LOG_ENABLED` | 0 | Trace over USART1 (H1, PB6/PB7). The Debug preset sets 1. |
| `DEBUGGER_ENABLED` | 0 | Keeps SWD alive in STOP2. Never routes probe lines onto board pins. |
| `LOW_POWER_DISABLE` | 0 | 0 enables STOP2. |
| `SCD41_ENABLED` | 1 | 0 excludes all CO2 work; port 3 is then never sent. |
| `PULSE_COUNTERS_ENABLED` | 0 | 1 counts contacts on PA4 and PA5 (see below). 0 keeps the pins analog and sends `0xFFFF` in both counter fields. |

Both CMake presets (Release, Debug) target the STM32WLE5 on PCB 1.1. `stm32_node.ioc` is frozen and must not be regenerated, see `stm32_node/CLAUDE.md`.

## Pins (PCB 1.1)

| Net | Pin | Use |
|---|---|---|
| `EN5V` | PA9 | 5 V rail (SPS30). On from boot, stays on; the SPS30 sleeps over I2C. |
| `EN3V3SW` | PA8 | Switchable 3.3 V rail. Off; nothing on this station uses it. |
| `CHG_CE` | PA2 | BQ25185 CE. Analog = charging (R7 pulls low), push-pull high for the 500 ms pulse every 2 h. |
| `RF_SW_VDD` / `RF_SW_CTRL` | PB12 / PC13 | RF switch supply and select, see RELIABILITY.md. PB0 (VDD_TCXO) is never driven. |
| `SOLAR_ADC` | PB2 (ADC_IN4) | Panel voltage through 150 k / 100 k, factor 2.5. |
| `MAX17048_ALRT` | PA0 | Analog, not used (gauge runs in hibernate). |
| `CNT1` / `CNT2` | PA4 / PA5 | Contact counters, only with `PULSE_COUNTERS_ENABLED`. |
| `DIP3_DEBUG` / `DIP4_INSTALL` | PB4 / PB8 | Read once at boot, active low. |
| `LED1` / `LED_DIAG` | PB5 / PB3 | Low-active, visible only with DIP 1 / DIP 2 closed. |
| `DBG_UART` | PB6 / PB7 | USART1 on H1, only while the debug profile or a trace writes. |

I2C2 on PA11 (SDA) / PA12 (SCL) carries SHT45 0x44, BMP390 0x77, LTR390 0x53, SCD41 0x62, SPS30 0x69, MAX17048 0x36 and INA226 0x40. The Qwiic connector CN2 (always powered from VCC) is on the same bus; firmware 2.0 has no driver for it, see [ADDING_SENSORS.md](ADDING_SENSORS.md). Unused pins are analog.

## Timing and energy

| Setting | Default | Location |
|---|---|---|
| Uplink interval | 180 s, downlink `10 HH LL` or `14` sets 30 to 3600 s and applies at once | `LoRaWAN/App/lora_app.h` |
| TX power | EIRP from the stack (EU868 16 dBm) minus `BOARD_ANTENNA_GAIN_DB` (2) = conducted power | `LoRaWAN/Target/radio_board_if.h` |
| Fault frames (fPort 99) | urgent with the next uplink, the rest at most hourly, counters daily | `Core/Inc/fault_report.h` |
| Settings report (fPort 6) | after every join, after every `10`/`14`, otherwise daily | `Core/Inc/device_settings.h` |
| SCD41 first / useful shot | 12 / 6 s before the uplink | `lora_app.h` |
| SPS30 start | 16.5 s before the uplink | `lora_app.h` |
| Solar sample (INA226 + ADC + charge rate) | every 8 s in NORMAL and SAVE (`SOLAR_SAMPLE_WATCHDOG_TICKS` × 8 s) | `Core/Inc/solar.h` |
| MAX17048 | hibernate, measures every 45 s on its own | `max17048.c` |
| Link check | 24 h after the join, then daily; rejoin after 3 unanswered days | `Core/Inc/link_check.h` |
| Charger CE pulse | 500 ms every 2 h | `lora_app.c` |
| Maximum STOP2 sleep | 8 s for the independent watchdog | `Core/Inc/runtime_health.h` |

### Power modes

The measurement plan follows the battery: the voltage thresholds and, since firmware 2.2.1, the charge from the fuel gauge (two tiers in whole percent). All have defaults in `Core/Inc/power_policy.h` (starting values to validate against the installed cell and its protection circuit) and can be changed by downlink `14`. The table shows the defaults. Every step down needs two valid readings in a row; SAVE from the voltage ends at Save + 150 mV, a charge tier at its level + 5 %. The station runs the stricter of what the voltage and the charge ask for. RECOVERY and Standby depend on the voltage only, so a failing gauge never keeps the station in a mode (after three unreadable charges in a row the tier is dropped).

| Mode | Enter | Leave | Interval | CO2 | PM | UV | Radio |
|---|---|---|---|---|---|---|---|
| NORMAL | | | 180 s | every 5th round | every 10th round | yes | yes |
| SAVE | below Save (3500 mV), charge at or below 25 %, or voltage unknown (3 invalid readings over 3 minutes) | Save + 150 (3650 mV) and charge at 30 % or more | 2 × interval | every 10th round (hourly) | no | yes | yes |
| MINIMAL | charge at or below 10 % | charge at 15 % or more (then SAVE until 30 %) | interval, at least 900 s | no | no | no | yes |
| RECOVERY | below Recovery (3300 mV); also a boot without a valid reading | Resume (3600 mV) stable for 60 s | none | no | no | no | off |
| Standby | in RECOVERY, 2 valid readings in a row below Standby (3200 mV) | wake-up every 60 min, boot at Resume (3600 mV) or more | none | no | no | off |

Thresholds that keep a healthy cell off the air fall back on their own (firmware 2.2.2): 3 days in RECOVERY/Standby with every valid reading at or above the factory Resume (3600 mV) while the station runs other thresholds restore the factory thresholds (saved in flash, interval and charge tiers unchanged), report `0x0547` and the settings report after the join. The hourly Standby wake-up counts in an RTC backup register (DR9), so the count needs no flash and survives Standby; a valid reading below 3600 mV clears it.

The station checks new thresholds against the same rules as the backend: every value 2800 to 4100 mV (the backend's LiPo range per cell; up to firmware 2.2.1 the station took 4200 mV), Standby at least 50 mV below Recovery, Recovery at least 50 mV below Save, Resume at least 100 mV above Recovery and at most 400 mV above Save. Charge tiers: each 0 (off) or 5 to 80 %, with both on the minimal tier at least 5 % below the save tier.

Why 25 % and 10 %: the cell holds about 1050 mAh (December 2026, from charge against solar current), NORMAL takes about 50 mAh a day and the SPS30 about 40 % of it. At 25 % about 260 mAh are left, which keeps temperature, humidity, pressure and hourly CO2 running for about ten grey days; at 10 % the rest keeps the weather values for about four more days before the voltage takes over. Readings while the SPS30 fan runs never count (it pulls a cold cell 150 to 280 mV down).

The battery is checked every 60 s. An invalid reading never leads into RECOVERY or Standby: a missing measurement is no undervoltage (firmware 2.2.2; up to 2.2.1 three invalid readings meant RECOVERY, so a 20-second bus disturbance across the readings at T−16.5, −12, −6 s and T took the station off the network, and a dead gauge silenced it for as long as it was dead). Three or more invalid readings spanning at least 3 minutes open `0x0323` and switch to the SAVE plan: the station keeps sending with the battery field missing, without PM and without flash writes (those need a valid reading of 3300 mV or more, so downlink `14` answers 3 and a rejoin waits for the gauge). The first valid reading closes `0x0323`. Mode changes are reported on fPort 99 (`0x0320`/`0x8320` SAVE, `0x0322`/`0x8322` MINIMAL, `0x0321`/`0x8321` RECOVERY). RECOVERY entry and exit leave together once the radio is back.

Standby turns off everything except VCC, the RTC with its LSE and the fuel gauge. The INA226 is shut down, the RF switch is off, and the EN pins float so the 1 MΩ pull-downs switch off the 5 V and 3V3SWITCHABLE rails. Waking up is a reset: the boot sees `PWR_FLAG_SB`, reads only the MAX17048, and goes back to Standby below Resume. Standby keeps Resume in the RTC backup register DR8, so these hourly checks never read flash. The full boot afterwards reports `0x0540` with reason 8.

**Option byte IWDG_STDBY.** The independent watchdog must be frozen in Standby, otherwise it resets the MCU after a few seconds. Clear `IWDG_STDBY` once when setting up a board, with STM32CubeProgrammer (Option bytes, User configuration, uncheck IWDG_STDBY) or `STM32_Programmer_CLI -c port=SWD -ob IWDG_STDBY=0`. The firmware checks `FLASH->OPTR` at every boot. Without the setting the station never enters Standby, stays in RECOVERY, and reports `0x0544` at every boot.

## DIP switches

| DIP | Function |
|---|---|
| 1 | Connects LED1 (PB5). Open: LED1 stays dark whatever the firmware does. |
| 2 | Connects LED_DIAG (PB3). |
| 3 | Debug profile: no LoRaWAN, all sensors (with INA226 V/I/P, solar ADC, SOC, charge rate, board temperature and counters) read in a loop and printed over USART1 on H1, 115200 baud. Wins over DIP 4. |
| 4 | Installation mode: after the first join, 30 min of 60-second uplinks on port 2 (the modem keeps the duty cycle), a link check after every 3rd accepted uplink, at most 10 per run. Normal operation afterwards until the next boot. |

DIP 3 and 4 are read once at boot with a short internal pull-up (closed = low); the pins are analog afterwards, so a closed switch draws no current.

## LEDs

| Phase | LED1 (DIP 1) | LED_DIAG (DIP 2) |
|---|---|---|
| Boot until the first uplink | short flash per join attempt, double flash on join, one flash for the first uplink; dark at the latest 30 min after boot | |
| Installation mode | 50 ms flash per accepted uplink; link check answer: one flash per gateway (max. 5), no answer: one long flash (1 s) | |
| Fault | | reason, pause, failing step (see RELIABILITY.md); reason 6 (LSE) and 8 (before Standby) as well |

Outside these patterns both pins are analog.

## Contact counters

With `PULSE_COUNTERS_ENABLED=1`, PA4 (counter 1, rain gauge, 50 ms lockout) and PA5 (counter 2, anemometer, 2 ms lockout) count falling edges through EXTI without internal pull-ups. LPTIM2 would count without waking up, but it does not run in Stop 2, so both channels use EXTI. The board's RC filter (1 MΩ / 1 nF) is meant for contacts up to about 50 Hz; fast signals are not supported. Counts are reported per block (see below) and saturate at `0xFFFE`.

## Downlinks (fPort 2)

| Payload | Action |
|---|---|
| `10 HH LL` | Set the interval in seconds, 30 to 3600. Stored in flash, then the next round is scheduled from now. The settings revision stays. |
| `14 RR II II SS SS CC CC BB BB UU UU` | Set interval and battery thresholds at once (firmware 2.1, 12 bytes, see below). |
| `11` | SPS30 fan cleaning, only in NORMAL with a valid battery reading |
| `12` | Status report: open problems, version and option byte on fPort 99 (`0x0545`), then the settings report on fPort 6 (firmware 2.1.1; up to 2.1.0 a diagnostic on fPort 5) |
| `FF` | Restart. Stores reason 7 first; the acknowledgement is the `0x0540` entry with reason 7 after the boot. |

Every non-empty downlink on fPort 2 is acknowledged on fPort 99 as code `0x06CC` (CC = command byte) with the result in the detail. Empty downlinks and other ports are ignored without an acknowledgement. The acknowledgement leaves with the next fPort 99 frame, not at once.

| Result | Meaning |
|---|---|
| 0 | executed (`10`: the new interval is in effect; `14`: the new values are in effect) |
| 1 | length or parameter invalid |
| 2 | refused because of battery or power mode |
| 3 | could not be saved (`10`/`14`: nothing changes) |
| 4 | unknown command |
| 5 | the modem did not accept the fPort 5 reply (`12`, up to 2.1.0) |
| 6 | execution failed (`11`: SPS30 did not respond or cleaning did not start; `12`: no room in the fault queue, try again later) |

### Settings (`14`, firmware 2.1, charge tiers 2.2.1)

| Off | Field | Type |
|---|---|---|
| 0 | `0x14` | u8 |
| 1 | Revision, 1 to 255 (0 is reserved for factory values) | u8 |
| 2 | Interval, 30 to 3600 s | u16 |
| 4 | Save mV | u16 |
| 6 | Recovery mV | u16 |
| 8 | Standby mV | u16 |
| 10 | Resume mV | u16 |
| 12 | Save below charge %, 0 off (14-byte form, firmware 2.2.1) | u8 |
| 13 | Minimal below charge %, 0 off (14-byte form, firmware 2.2.1) | u8 |

The station takes 12 or 14 bytes. The 12-byte form keeps the charge tiers it runs, so an older backend never resets them. `14 07 0258 0D7A 0CB2 0C1C 0DDE 1E 0F` also sets the tiers to 30 % and 15 %.

Example: `14 07 0258 0D7A 0CB2 0C1C 0DDE` sets revision 7, 600 s, Save 3450, Recovery 3250, Standby 3100 and Resume 3550 mV. A wrong length, revision 0 or a value outside the rules answers `0x0614` with result 1 and changes nothing. Otherwise the station stores everything in one flash write, uses the interval from now and the thresholds from the next battery check, and answers result 0 (or 3 when the flash write failed). In every case the settings report on fPort 6 follows, so the backend sees the values in effect. The HydroNode backend sends `14` through its downlink integration (Profile, LoRaWAN).

The values live in the NVM config area next to the 2.0 interval record (one 16-byte record: version, revision, interval, four thresholds, two charge tiers, CRC-16; version 2 since 2.2.1). A station updated from 2.0 starts with the default thresholds and its stored interval; one updated from 2.1 keeps its values and gets the default tiers. A broken record means defaults and `0x0543` with detail 11. A record from 2.2.1 or older with a threshold above 4100 mV is refused the same way on the update to 2.2.2: the station keeps its interval (from the 2.0 record) and starts with the default thresholds and tiers.

## Payloads

All fields are big-endian. Every port has one fixed length. Missing unsigned values are `0xFFFF`, missing signed values `0x8000`. Decoder: [payload-decoder.js](payload-decoder.js).

| fPort | Bytes | Content |
|---|---|---|
| 2 | 30 | Base (10) + block (20) |
| 3 | 32 | Base (10) + CO2 (2) + block (20) |
| 4 | 50 | Base (10) + CO2 (2) + PM (18) + block (20) |
| 5 | 26 | Diagnostics on request, layout in RELIABILITY.md |
| 6 | 20 | Settings report (since firmware 2.1, 18 bytes up to 2.2.0), below |
| 99 | 4 to 32 | Faults, events, command acknowledgements |

All regular ports (2, 3, and 4) carry the 20-byte solar/battery block. Port 4 carries SPS30 PM1/2.5/4/10 and NC0.5..NC10 without typical size (50 bytes <= 51 bytes DR0-DR2 in EU868). A round sends port 4 only when the SPS30 started measuring for it (firmware 2.2.2); when the start was skipped (battery check, mode) or refused, the round goes out on port 3 or 2 like one without PM. Up to 2.2.1 such a round read the idle sensor and sent its CRC-valid zeroes as clean air.

**Base.** Temperature i16 0.01 °C, relative humidity u16 0.01 %, pressure u16 0.1 hPa, battery u16 mV, UV index u16 0.01. CO2 u16 ppm. Port 4 continues with PM1/2.5/4/10 u16 0.1 µg/m³ and NC0.5/1/2.5/4/10 u16 0.1 #/cm³ (9 fields, 18 bytes). Port 4 keeps its CO2 slot as missing when CO2 is disabled.

**Block** (offset from the start of the block):

| Off | Field | Type | Unit | Missing |
|---|---|---|---|---|
| 0 | Solar voltage INA226, mean | u16 | mV | `0xFFFF` |
| 2 | Solar current INA226, mean | u16 | 0.1 mA | `0xFFFF` |
| 4 | Solar power, mean | u16 | mW | `0xFFFF` |
| 6 | Solar energy since the last block | u16 | 0.1 mWh | `0xFFFF` |
| 8 | Sunshine ratio since the last block | u16 | 0.01 % | `0xFFFF` |
| 10 | State of charge | u16 | 0.01 % | `0xFFFF` |
| 12 | Charge rate MAX17048, mean of the 8 s samples (snapshot if none) | i16 | 0.01 %/h | `0x8000` |
| 14 | Board temperature | i16 | 0.01 °C | `0x8000` |
| 16 | Counter 1 (PA4) since the last block | u16 | pulses | `0xFFFF` = off |
| 18 | Counter 2 (PA5) since the last block | u16 | pulses | `0xFFFF` = off |

"Since the last block" means since the last block the modem accepted. Sums saturate at `0xFFFE`. Backend layouts may leave the counters out; surplus bytes are ignored.

**Settings report** (fPort 6, unconfirmed, after every join behind the boot frame, after every `10`/`14` and otherwise daily, never in RECOVERY; one more uplink only when it is due):

| Off | Field | Type |
|---|---|---|
| 0 | Layout version (2 since firmware 2.2.1, 20 bytes; 1 was the first 18) | u8 |
| 1 | Firmware major | u8 |
| 2 | Firmware minor | u8 |
| 3 | Hardware (2 = PCB 1.1) | u8 |
| 4 | Revision (0 = factory values) | u8 |
| 5 | Power mode (0 NORMAL, 1 SAVE, 2 RECOVERY, 4 MINIMAL; 3 is Standby on the backend side) | u8 |
| 6 | Interval s | u16 |
| 8 | Save mV | u16 |
| 10 | Recovery mV | u16 |
| 12 | Standby mV | u16 |
| 14 | Resume mV | u16 |
| 16 | Flags: bit 0 Standby possible (IWDG_STDBY cleared), bit 1 values from the stored record, bit 2 contact counters built in | u16 |
| 18 | Save below charge %, 0 off | u8 |
| 19 | Minimal below charge %, 0 off | u8 |

Example with the factory values on firmware 2.2: `02 02 02 02 00 00 012C 0DAC 0CE4 0C80 0E10 0001 19 0A`.

Firmware 1.x frames (port 2 with 10 bytes, port 3 with 12) still decode without the block, so a station keeping its DevEUI stays readable during the swap. Port 2 grows from 10 to 30 bytes; at SF12 an uplink takes about 1.5 s instead of 1.0 s, so the TTN fair use (30 s uplink airtime per day) gets tight at 180 s on poor links.

## Faults and events (fPort 99)

Unconfirmed uplink, 1 to 8 entries of 4 bytes: code u16 + detail u16. Code bit 15 = resolved (1) or occurred (0), bits 14..8 = category, bits 7..0 = part or event. The table is `stm32_node/Core/Inc/fault_codes.h`; codes are wire format and never renumbered.

| Category | Meaning | Bit 15 | Detail |
|---|---|---|---|
| `0x01` | Part not found at start | yes | 7-bit I2C address, otherwise 0. Resolved: 0 |
| `0x02` | Read errors in operation (3 in a row) | yes | HAL I2C error bits of the last attempt, otherwise 0. Resolved: failed attempts, saturating |
| `0x03` | Supply | yes | battery mV, `0xFFFF` unknown |
| `0x04` | Radio / LoRaWAN | no | see below |
| `0x05` | System | no | see below |
| `0x06` | Command acknowledgement | no | result, see Downlinks |

Parts for `0x01`/`0x02`: `0x01` SHT45, `0x02` BMP390, `0x03` LTR390, `0x04` SCD41, `0x05` SPS30, `0x06` MAX17048, `0x07` INA226, `0x08` solar ADC, `0x09` internal temperature sensor, `0x10` I2C bus (recovery failed).

| Code | Event | Detail |
|---|---|---|
| `0x0320` | SAVE | battery mV |
| `0x0321` | RECOVERY | battery mV |
| `0x0322` | MINIMAL (firmware 2.2.1) | battery mV |
| `0x0323` | Battery voltage unknown: 3 invalid readings over at least 3 minutes (SAVE plan, still on air) | battery mV or `0xFFFF` |
| `0x0430` | Rejoined after the link check | days without an answer |
| `0x0431` | Uplink not sent (TX done "not sent"), once a day | count in that day |
| `0x0432` | Uplink request rejected (not BUSY/NO_TIME), once a day | count in that day |
| `0x0540` | Restart | high byte: reason, low byte: reset flags |
| `0x0541` | Firmware version | major << 8 \| minor, `0x0200` |
| `0x0542` | LSE started in the second attempt | attempts |
| `0x0543` | NVM error | last NVM error code |
| `0x0544` | Option byte IWDG_STDBY not cleared, no Standby | 0 |
| `0x0545` | Status report (command `12`, firmware 2.1.1) | number of open states that follow |
| `0x0546` | DevNonces running out (firmware 2.2.2): sent with every join from nonce `0xF000` on; 0 = used up, the station no longer joins | nonces left |
| `0x0547` | Factory thresholds restored (firmware 2.2.2): the configured thresholds kept the station in RECOVERY/Standby for 3 days with the cell at or above the factory resume (3600 mV) | hours counted |
| `0x054F` | Queue overflow | dropped entries |

Restart reasons (high byte of `0x0540`): 0 none, 1 HAL, 2 CPU, 3 modem, 4 missing progress, 5 NVM, 6 LSE, 7 command `FF`, 8 Standby wake-up. Reset flags (low byte): bit 0 pin, 1 brown-out, 2 software, 3 IWDG, 4 WWDG, 5 low-power, 6 option byte, bit 7 free.

Examples: `0102 0077` = BMP390 not found at start; `0205 0004` = SPS30 read errors (NACK); `8205 0007` = SPS30 reads again after 7 failed attempts; `0540 0001` + `0541 0200` = boot after a pin reset, firmware 2.0; `0545 0001` + `0541 0201` + `0104 0062` + `0612 0000` = status report, firmware 2.1, SCD41 missing.

**Sending.** States (`0x01`-`0x03`) are reported once on entry and once on exit; repeated errors while a state is active add nothing. Events are reported per occurrence, except `0x0431`/`0x0432`: they are counted and reported once a day, only when the count is not 0. After every boot, once after the join, `0x0540` and `0x0541` leave in one frame.

Entries are urgent or normal. Urgent: boot info (`0x0540`-`0x0542`, `0x0544`), status report `0x0545`, DevNonce `0x0546`, factory thresholds `0x0547`, rejoin `0x0430`, part not found (`0x01`), supply (`0x03`) and command acknowledgements (`0x06`). They make a frame due with the next regular uplink. Everything else (read errors, NVM, the daily counters, overflow) waits until an hour has passed since the last fault frame, or rides along with an urgent one. A frame carries up to 8 entries, so a burst costs one uplink.

A part whose read errors open again within 6 h of its last report is flapping: the new open is reported, but "resolved" follows only after 6 h of good reads, and its detail counts every failed read since the open. One open and close per part and 6 h, at most one more open.

A RAM queue holds 16 entries; at most one fPort 99 frame per round, right after the accepted regular uplink. The rest follows in a later round. On overflow the oldest resolved entries go first, then the oldest; `0x054F` reports the loss. Nothing survives a reset except the restart reason (RTC backup DR6/DR7). Each frame costs one extra uplink, and only when something happened.

The HydroNode backend shows every entry in the device console, keeps open states in the monitoring status and can mail them (off by default). Because nothing survives a reset, the boot entry `0x0540` closes all open states; what is still broken is reported again right after it, and a state back within 24 h counts as the same fault (same "since", no second mail).

**Status report (`12`, firmware 2.1.1).** Fault frames are unconfirmed, so a lost frame leaves the backend with a wrong list until the next restart. Downlink `12` repairs it without a restart: the station queues `0x0545` (detail: number of open states), `0x0541`, every open state again with the detail it was opened with, `0x0544` if it applies, and last the acknowledgement `0x0612`. They leave in the fault frame after the uplink that fetched the downlink; with more than 8 entries the rest follows with the next uplink, also when it is only read errors. The report goes out whole or not at all: without room in the 16-entry queue the station queues nothing and answers `0x0612` with result 6. While it waits, later entries cannot push it out of the queue; when nothing else is left to drop, the new entry is the one lost (`0x054F`). The fPort 6 settings report follows with the TXDONE after it. The backend takes `0x0545` as the complete list: it closes every open state and reopens the ones named in the report without a new "since" or mail, like after a restart, but without a restart entry. On the station the report changes nothing: open states stay open and their exit is reported as usual.

RF region is selected by `ACTIVE_REGION` in `lora_app.h`; the compiled region set is in `LoRaWAN/Target/lorawan_conf.h`.
