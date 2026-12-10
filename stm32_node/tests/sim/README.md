# Long-run simulation (local only)

Runs the station firmware for years of virtual time on the Mac and checks how
it behaves: hangs, resets, mode changes, uplink raster, fault reporting, flash
wear, counter and timer overflows. Not part of CI.

```
python3 stm32_node/tests/sim/run_sim.py                      # all scenarios, about 10 s
python3 stm32_node/tests/sim/run_sim.py --scenario radio --years 2 --seed 3
python3 stm32_node/tests/sim/run_sim.py --quick              # 60 virtual days each
SIM_MODELOG=1 ...                                            # list every mode change
SIM_TRACE=2 ...                                              # firmware APP_LOG on stderr
SIM_HANG_DAY=3 ... --scenario normal                         # self-test: one 60 s hang, the IWDG must fire
python3 stm32_node/tests/sim/stack_report.py                 # stack/RAM/flash of the Release build
```

The exit code is 1 when a scenario has findings. A finding is printed as
`PROBLEM: day N: ...`, things worth knowing as `note:`.

## What runs unchanged

`LoRaWAN/App/lora_app.c` (copied byte for byte into the build directory so its
`Commissioning.h` resolves to the stand-in and local keys are never read),
`app_lorawan.c`, `sys_sensors.c`, `runtime_health.c`, `standby.c`,
`power_policy.c`, `device_settings.c`, `fault_report.c`, `link_check.c`,
`solar.c`, `payload.c`, `pulse_counter.c` (counters built in), `board_temp.c`,
`nvm_store.c`, `devnonce_guard.c` and `Utilities/timer/stm32_timer.c`. No firmware file is modified.

`fw_glue.c` repeats the call order of `main()` (the real one needs the clock
tree). Every boot is its own process forked from a parent that never runs
firmware code, so a reset really clears RAM; time, RTC backup registers, flash,
battery, sensors and network live in shared memory.

## Models (`sim_hw.c`, `sim_modem.c`)

| Part | Model |
|---|---|
| Time | 1024 Hz RTC counter, 32 bit, keeps running across resets, first wrap 30 min into the run; MSBticks restart at 0 per boot like `TIMER_IF_GetTime`; `HAL_GetTick` = seconds × 1000 + ms (wraps at 49.7 days of uptime). |
| Timers/STOP2 | Real UTIL timer list on a driver with the RTC alarm semantics; STOP2 sleeps until the next RTC alarm or radio IRQ, ISRs run when PRIMASK clears. A pass without sleep costs 1 ms CPU time. |
| IWDG | Reset when thread mode does not feed it for 31 s (32.8 s nominal, LSI +5 %). Frozen in Standby when the option byte is cleared. |
| Battery | 1050 mAh LiPo, OCV curve, internal resistance 0.7 Ω at 25 °C rising to about 2.5 Ω at 0 °C (85 mA fan load sags 230 mV, field data 150–280), self-discharge, loads per state (1.05 mA base, SPS30 85 mA, SCD41 15 mA, TX 45 mA, RX 6 mA, CPU awake 3.5 mA, Standby 30 µA). Supply collapses below 2.9 V under load, returns at 3.35 V OCV. |
| Gauge | VCELL converted every 45 s (hibernate) with the load at that moment, so a value can be stale by up to 45 s; SOC = true charge ± 2 %; CRATE over 10 min. |
| Solar/charger | Clear-sky irradiance at 48° N, day types from a Markov chain (long grey spells in winter), 5.7 V/100 mA panel, linear charge up to 150 mA with taper above 92 %, CE from the firmware (charging off while it drives CE high). |
| Weather | Seasonal and daily temperature with a random anomaly, enclosure warmer in sun. |
| Sensors | Driver-level stand-ins with injected failures (gone / flaky per scenario). SPS30: Start refused while asleep, Sleep refused while measuring, Read on an idle sensor returns CRC-valid zeroes (as the firmware's own comment states). SCD41: two single shots, a read needs the second one done. |
| Flash | Two snapshot pages + legacy pages, erase to 0xFF, a doubleword can only be programmed when erased, erase counts per page and day, injected program failures and power cuts inside an erase/program (page then reads with ECC errors). `nvm_port.c` itself cannot run on a host (absolute addresses); `sim_hw.c` repeats its logic. |
| Modem (LBM) | One pending user uplink (a new request replaces it), EU868 1 % duty cycle per band, airtime from SF/payload, RX windows, DOWNDATA before TXDONE, user alarm on MCU seconds, LinkCheckReq as own MAC uplink, join with the LBM DevNonce (16 bit, 0xFFFF → 1), DevNonce stored after every JoinRequest in the real `lr1_mac_nvm_context_t` layout and CRC (the application reads it), `lorawan_api_devnonce_get`, `smtc_modem_get_duty_cycle_status` (negative = wait for the band), modem context after every attempt, join duty cycle 1/100, 1/1000, 1/10000 restarting with every leave, next join + 0..5 s. |
| Network | Gateway up/down, server lost the session, BUSY/NO_TIME, TXDONE not sent, rejected requests, data rate per period, scheduled downlinks on fPort 2. Decodes every received frame: values, counters, fault entries, settings report. |

## Checks

IWDG resets, supply collapse, MCU awake > 120 s, restart loops (> 4 per day),
days without a regular uplink although gateway, gauge and battery were fine,
uplink gaps beyond interval + duty cycle, mode flapping (> 6 changes a day),
down-steps with idle voltage and charge well above the threshold, fault states
opened twice / resolved without open (boot and status report taken into
account), command acknowledgements and their result codes, settings report,
DevNonce reuse, join requests per day (> 48) and DevNonce lifetime
without a gateway (< 10 years), pending uplinks replaced in the modem,
flash erases per page and year (> 1000 is a finding), missing
values with a working part, SPS30 read while idle, contact counter totals,
rejoin entry 0x0430 after a 5-day outage, Standby reached and reason 8
reported, 0x0544 without the option byte, RECOVERY entered while only the
gauge failed, days without uplink while only the gauge was gone and the
gauge failure reported, the lockout fallback 0x0547 after at most 4 silent
days.

## Not covered

Real I2C timing and bus lock-ups, HAL timeouts, clock and LSE start, radio
physics (collisions, fading, ADR commands from the network, MAC command queues),
LBM internals beyond the behaviour listed above, the MCU itself (stack, ECC,
brown-out thresholds, current of the real board), wakeups per contact pulse
(pulses inside a sleep run their ISR without a main-loop pass), the backend.
A clean run says the logic holds under these models, not that the board does.
