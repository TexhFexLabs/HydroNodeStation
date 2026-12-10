# Long-term operation (firmware 1.6 and 2.0)

Firmware 2.0 runs on PCB 1.1 and keeps every mechanism of 1.6 below. What 2.0 adds for the new board is in [Firmware 2.0 (PCB 1.1)](#firmware-20-pcb-11) at the end.

The reproducible outage is in the STM32 LoRaWAN port: `SysTimeToMs(SysTimeGet()) / 1000` produces seconds from a wrapping 32-bit millisecond value. After 49.710 days, an alarm spanning the wrap has a deadline larger than the largest value this clock can ever return. No further periodic uplink occurs, even with a full battery. This defect matches the reported symptom; the historical field failures were not captured with a debugger.

## Implemented changes

| Area | Behavior in 1.6 |
|---|---|
| Time | All 44 affected middleware expressions use monotonic MCU seconds. The RTC epoch read accounts for a pending underflow interrupt and a wrap during the read. HAL_GetTick returns milliseconds; a temporary SysTick provides bounded startup timeouts. |
| Recovery | Independent IWDG starts before peripheral initialization. STOP2 sleeps are capped at 8 seconds; only thread-mode progress feeds the watchdog. Missing measurement cycles have a separate deadline (interval + 600 seconds); queued TX has a 900-second limit. Faults reset the MCU and preserve a reason in RTC backup registers. |
| Sensor scheduling | Sensor timer callbacks set flags only. The main loop serializes I2C work; the SCD41 driver no longer deinitializes the bus underneath other sensors. Late premeasurement events are discarded. Short device command delays remain bounded main-loop waits. |
| SPS30 | Stop waits 20 ms before Sleep; command errors propagate; initialization handles a sensor still measuring after a MCU-only reset. Failed shutdown attempts trigger recovery. PM is only read and sent when the sensor started measuring for that round (2.2.2): an idle SPS30 answers with CRC-valid zeroes. A true sensor power cycle still requires suitable hardware. |
| Battery | Checks precede heavy work. NORMAL, SAVE and RECOVERY have hysteresis. Missing battery measurements never enable the PM load or flash writes, and never take the station off the air. Radio/sensor initialization is deferred at a low-voltage boot. |
| Joining | Standard modem join backoff is enabled. Unsuccessful attempts run in windows of at most five minutes or four JoinRequests, followed by 5/10/20/40/60-minute, 2/4/6-hour pauses (firmware 2.2.2; before, every window restarted LBM's 1/100 join duty cycle and a station without gateway sent about 230 JoinRequests a day). The first join after a boot, after RECOVERY and after a link-check rejoin starts at once. There is no periodic reboot merely because the gateway is absent. |
| Flash | Two CRC-protected snapshots with sequence and final commit marker. Only the inactive page is erased. Legacy context/config is migrated without erasing the old pages. Unchanged data is not rewritten. DevNonces are reserved in blocks (see below); a failed reservation write stops the join. |
| Data | Missing sensor values use explicit sentinels. The supplied decoder handles negative temperatures, missing data and malformed frames. Port 4 retains its CO2 slot even when SCD41 is disabled. |
| Credentials | `se-identity-local.h` supplies ignored local credentials. Tracked header contains defaults and no hidden skip-worktree changes. Debug logs print DevEUI, never keys. |
| Energy | Normal cadence is unchanged. Production UART/DWT reinitialization and activity LED are disabled. SPS30 sleep sequencing is corrected. No measured percentage saving is claimed. |

## Battery policy

Defaults are conservative starting values for a 1S LiPo, configurable in `Core/Inc/power_policy.h`. Validate against the actual cell and load behavior.

- Normal: default 180-second uplinks, CO2 every fifth and PM every tenth uplink.
- Below 3500 mV on two valid readings in a row, or a gauge charge at or below 25 % twice in a row: SAVE doubles the interval and drops PM. Return to NORMAL at 3650 mV and 30 %.
- Gauge charge at or below 10 % twice in a row: MINIMAL, temperature, humidity, pressure and the solar/gauge block every 15 minutes (or the longer base interval), no CO2, PM or UV. Leaves at 15 %. Both charge tiers are settings (downlink `14`, 0 = off).
- Below 3300 mV on two valid readings in a row: RECOVERY cancels sensor timers and radio activity. Check the battery every 60 seconds; wake briefly every at most 8 seconds for watchdog supervision.
- Unreadable voltage (firmware 2.2.2): three or more failed reads over at least three minutes switch to the SAVE plan and open `0x0323`; the station keeps sending (battery field missing, no PM, no flash writes) so the backend learns about the gauge (`0x0106`/`0x0206`). Up to 2.2.1 three failed reads meant RECOVERY: a 20-second bus disturbance across one round's readings left the network, and a dead gauge kept the station silent with the fault unreported.
- Recovery exit: at least 3600 mV on checks spanning 60 seconds. Below this threshold or on a failed reading, restart the stability interval. Sensor setup and join then resume automatically.
- A boot with insufficient/unknown voltage starts in RECOVERY. A healthy boot does not need the recovery delay.
- Thresholds are limited to 2800-4100 mV like the backend's LiPo rules (2.2.2; 4200 mV let a valid downlink hold a cell that rests below 4.2 V in RECOVERY for good). As a safety net, 3 days in RECOVERY/Standby at or above the factory resume restore the factory thresholds and report `0x0547`, see [CONFIGURATION.md](CONFIGURATION.md#power-modes).
- Readings while the SPS30 fan runs (pre-measurement, fan cleaning, plus a margin) are logged but feed neither the policy nor the payload: at 0 °C the fan pulls the cell 150 to 280 mV down, which in December 2026 sent the station into SAVE for one round 13 times in ten days. The payload carries the last idle reading in that window. Gauge charge-rate samples wait three more minutes after the fan stops.
- The MAX17048 gets the board temperature as RCOMP (0x97 at 20 °C, −0.5/°C above, −5/°C below; Maxim defaults, no cell-specific model) with every battery check.
- The +5 V rail (SPS30 only) goes off in RECOVERY and whenever the SPS30 does not stop after a measurement or fan cleaning; it comes back before the next SPS30 start. A sleeping SPS30 has its I2C interface off and NACKs Stop and Sleep (datasheet 6.3.6): before 2.2.2 the RECOVERY shutdown therefore failed in the normal case and kept the station out of Standby (found by the long-run simulation, `stm32_node/tests/sim`). An SPS30 that drops off the bus with its fan running (about 85 mA) now costs one round instead of the battery.
- Board temperature (MCU die sensor) is filtered: outside −40..85 °C or a jump of more than 10 °C is dropped and sent as missing; after three dropped readings in a row the next plausible one is the new reference.

The firmware cannot physically disconnect the permanently supplied sensors or protect an unprotected cell below MCU operating voltage. In the supplied schematic, BQ25185 TS/MR uses a fixed 10-kOhm resistor, so it does not measure battery temperature. An appropriate battery NTC and verified hardware undervoltage/restart path remain necessary for outdoor winter operation. The charger CE pulse remains independent every two hours. As a stopgap for the missing NTC the firmware holds CE high (charging off) while the filtered board temperature is below 0 °C and releases it from 3 °C; it only acts on a trusted temperature, so a board without one charges as before. The board temperature is the enclosure, not the cell: a real NTC on the cell is still required. The physical regulator workaround was not identified as the reported outage cause.

## Persistence and flashing

**DevNonce (firmware 2.2.2).** LBM stores its LoRaWAN context, the 16-bit DevNonce included, after every JoinRequest; each store erased a snapshot page. Without a gateway that was about 230 erases a day and the 10k-cycle endurance after roughly three months, and the DevNonce wrapped from `0xFFFF` to 1 after about nine months, which a LoRaWAN 1.0.4 network rejects for good. The application now intercepts that store (`StoreContext`, `devnonce_guard.c`): flash keeps a DevNonce 32 above the last one used and is only written when LBM reaches it, so every nonce sent is at or below the value in flash. After a restart, also right after a JoinRequest and with the power gone mid-write, LBM continues above the reserved value; no nonce is sent twice, at the cost of up to 32 unused ones per restart. Before every join window the station checks that the next nonce is covered and writes a new block if not. A failed block write stops the join (the window ends at the next JOINFAIL, retries after 1, 2, 4 … 60 minutes, each try costs one erase); an unreadable store keeps the old fallback (join with what LBM has, reported as `0x0543`). From nonce `0xF000` every join reports `0x0546` with the nonces left; at `0xFFFF` the station stops joining instead of wrapping and needs a new DevEUI or a reset of the nonce on the network server. With the join windows above a station without gateway uses about 16 nonces and fewer than 100 erases per page and year (simulation `no-gateway`).

Application code is limited to 248 KiB. `0x0803E000` and `0x0803E800` store new snapshots. `0x0803F000` and `0x0803F800` remain the legacy context/config; an unused doubleword at `0x0803F7F8` marks migration. Do not mass-erase these pages during a routine upgrade. Do not downgrade to legacy firmware using stale nonce records; reprovision if a downgrade is required. Boot after an interrupted first migration uses a valid new snapshot or the original context. Once migration is marked, two invalid snapshots cause a fault instead of silently restoring obsolete nonces.

The first page rewrite implementation has been bypassed for application and modem state. `flash_if.c` remains available for legacy interfaces but is no longer used by these persistence callbacks. Read/write callbacks validate context type, offset and size. Flash writes require a valid battery reading at or above the recovery threshold. Reads of interrupted flash records handle ECC errors only while accessing those records; other CPU/NMI faults reset.

A write is reported successful once its snapshot is committed and verified. The migration marker is set afterwards and never decides the result: reporting a committed write as lost would reset the MCU over data that is safe. Because the legacy `flash_if.c` reprogrammed whole pages including their unused tail, the marker doubleword reads erased on an upgraded board but cannot be programmed again; the marker step therefore erases the legacy context page once before retrying. That page is obsolete at this point, since the snapshot being marked already carries the migrated content.

A fault blinks its reason on the diagnostic LED (PB3), then after a pause the failing step, and stores both in `RTC_BKP_DR6`/`DR7` for the next boot and the `0x12` diagnostic. Without this an unattended reset is undiagnosable: trace and debugger are disabled in the production build.

The modem performs OTAA after a restart; this is not full session continuation. Repeated power loss, flash endurance, oscillator failures and supply ramps still require physical fault-injection tests.

## Payload compatibility and diagnostics

Firmware 2.2 sends 30/32/50 bytes on fPort 2/3/4 (all three end in the 20-byte solar and fuel gauge block; 2.0 and 2.1 sent 32/34/32 with a 22-byte block on ports 2 and 3 only) and fault frames on fPort 99, see [CONFIGURATION.md](CONFIGURATION.md). Scaling of the base fields is unchanged. Missing unsigned fields are `0xFFFF`; missing signed fields are `0x8000`. Consumers must decode these as missing, not large numeric readings. Use [payload-decoder.js](payload-decoder.js); it still reads 1.x frames. The HydroNode backend marks such channels with a per-channel missing value and reads fPort 99 without a layout.

Downlink `0x12` on fPort 2 asks for a status report (firmware 2.1.1): open problems, firmware version and option byte again on fPort 99 (`0x0545`, see [CONFIGURATION.md](CONFIGURATION.md)), then the settings report on fPort 6. Everything goes through the fault queue and the regular extra-uplink slot after TXDONE.

Firmware 2.2.2 books an uplink only when it left. LBM holds one user uplink and `smtc_modem_request_uplink` answers OK also when it replaces a waiting one; at SF12 a 50-byte frame blocks the band for about 250 s, longer than the 180-s round, so up to 2.2.1 the next round silently replaced the waiting frame while the firmware had already committed its contact counts and solar block, dropped its fault entries and cleared the settings report (simulation: 2676 frames a year in the SF12 month). Now the block, the fault entries (`Fault_FrameAccepted`) and the settings report count as sent at TXDONE with status "sent"; "not sent" keeps them for the next frame, and samples that arrive while a frame waits stay for the next block. No request is made while a frame waits: such a round is skipped, its counts go with the next block. An extra frame (fPort 99, fPort 6) is requested only when the band will be free again well before the next round (`smtc_modem_get_duty_cycle_status`), at the latest after three deferrals.

Up to 2.1.0, `0x12` requested a 26-byte diagnostic on fPort 5 straight from the downlink handler. LBM keeps one pending user uplink and `smtc_modem_request_uplink` returns OK even when it replaces it, so the fault frame queued at the following TXDONE overwrote the diagnostic: the acknowledgement said "executed", the frame never left. The decoder still reads port 5 for stations on 2.1.0 and older.

## Validation

Run from the repository root:

```
python3 stm32_node/tests/run_tests.py
node stm32_node/tests/test_decoder.js
cmake -S stm32_node -B stm32_node/build/Release -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE=cmake/gcc-arm-none-eabi.cmake
cmake --build stm32_node/build/Release
```

Host tests compile the actual health module, power policy, NVM store, SPS30/SCD41 drivers, extracted modem alarm setter/supervisor function and extracted RTC epoch reader. They cover five simulated years / 876,000 alarms, 208 interrupted-write scenarios, CRC fallback, migration, invalid battery reads, hysteresis, SPS30 command timing and RTC interrupt ordering. These tests do not emulate an entire STM32 or RF network.

Resets are confined to conditions nothing else can recover from: CPU faults, the HAL error handler, a broken modem event queue, a transmission stuck for 15 minutes, five consecutive non-busy uplink rejections, a lost alarm timer, and the progress deadline. Modem panics, context read/write failures and an unreadable store are counted and reported, not reset: their conditions either resolve on their own or persist in flash, where a reset only loops. The stack's own panic sites are reachable in normal operation - the no-downlink threshold trips after 2400 uplinks, roughly five days at the default duty cycle.

Before field deployment, verify watchdog recovery, STOP2 current, RTC rollover, missing/shorted sensors, no-gateway behavior, voltage ramps with load spikes, actual flash power cuts and decoder compatibility on the board. Run a soak test beyond the former 50-day failure point. Firmware was built and host-tested, not flashed remotely.

## Energy claims

The study's roughly 1.1-mA baseline alone represents 26.4 mAh/day. Finding its physical cause can save more than small arithmetic optimizations. Its 77-mC CO2 entry is for one shot; this firmware intentionally takes two shots per useful reading. Its SPS30 event duration also differs from the current premeasurement schedule. Reintegrate current traces for the same firmware, battery-side voltage, radio conditions and measurement cadence before claiming a percentage saving. A doubled interval means 50% fewer periodic uplinks, not 50% less total power.

Hardware sources: [BQ25185 datasheet](https://www.ti.com/lit/ds/symlink/bq25185.pdf), repository `hardware/datasheets/sps30_datasheet.pdf` (Table 8, Sleep only in Idle), `hardware/datasheets/scd4x_low_power_appnote.pdf` (discard first single shot after power-down). Original study and schematic exports are retained as historical project documents.

Local verification on 2026-09-06: Release 88,144 B ROM, Debug 168,936 B ROM, CO2-disabled Release 87,000 B ROM. All three link successfully within the reserved flash limit. Remaining three compiler warnings are existing middleware variables unused when tracing is disabled.

## Firmware 2.0 (PCB 1.1)

| Area | Behavior in 2.0 |
|---|---|
| LSE | Started by the application, not by `HAL_RCC_OscConfig`: drive MEDIUMHIGH, 2 s for LSERDY, then LSE off, drive HIGH and a second attempt. A running LSE after a system reset is left alone. If the second attempt fails too, reason 6 goes to DR6, the code blinks on LED_DIAG and the MCU restarts after 60 s; a later cold start can succeed. There is no LSI fallback: the RTC times the LoRaWAN receive windows. A start that needed the second attempt is reported as `0x0542`. |
| Radio clock and PA | 32 MHz crystal X1, no TCXO (PB0 is never driven). Only RFO_HP is wired; `paSelect` follows the TX configuration instead of a fixed RFO_LP. The stack asks for EIRP; the PA gets that minus `BOARD_ANTENNA_GAIN_DB` (default 2 dB), so a 2 dBi antenna stays at 16 dBm EIRP. Change the define with the antenna. |
| RF switch | PB12 supplies the BGS12SN6 only while the radio works. The modem's TCXO hooks drive it: before every TX or RX task CTRL low, PB12 high, 1 ms settle; after every radio sleep CTRL low, PB12 low. The modem gets a 2 ms startup delay, so TX and both receive windows start early by that much and RX1/RX2 do not move. Receiving uses CTRL low (RF1), sending CTRL high (RF2); CTRL only changes while the switch is supplied. The radio planner sleeps between TX and RX1; the next task switches the supply on again. |
| ADR and link check | After every join the ADR profile is network controlled. 24 h after the join and then daily a LinkCheckReq leaves as its own MAC uplink after a regular TX done. Three unanswered days in a row: the station leaves the network, stops its timers and joins again with the normal backoff; the rejoin is reported as `0x0430` with the days. Every rejoin uses a DevNonce. Link checks in installation mode do not count as silent days. |
| Supply rails | 5 V is on from boot (after 5 ms for the regulator and 100 ms for the SPS30), also when the boot starts in RECOVERY. 3V3SWITCHABLE stays off. Levels are set before the pin mode changes. |
| Standby | A second stage below RECOVERY for deep discharge, see [CONFIGURATION.md](CONFIGURATION.md#power-modes). It needs the option byte IWDG_STDBY cleared; without it the station stays in RECOVERY and reports `0x0544`. The hourly checks in Standby do not count as boots; the boot that joins again reports `0x0540` with reason 8. |
| Fault reports | Missing parts, read errors, supply states, rejoins, rejected uplinks, NVM errors and every restart reach the backend on fPort 99 instead of only blinking on a board nobody watches. Urgent entries leave with the next uplink, the rest at most hourly; flapping parts are damped for 6 h and radio counters come once a day, so a bad sensor or poor coverage does not eat the airtime. |
| Diagnostics | Trace and the debug profile write over USART1 on H1 (PB6/PB7) only while they print. Probe lines are gone; a radio monitor output on a board pin breaks the build. |

Hardware verification of 2.0 (RF timing, levels, currents, LSE cold start, Standby wake-up) is tracked in the field acceptance test and still open.

