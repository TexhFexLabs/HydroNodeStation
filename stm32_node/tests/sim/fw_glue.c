/* Firmware side of the simulation.
 *
 * LoRaWAN/App/lora_app.c is compiled unchanged by including it here (run_sim.py
 * copies it byte for byte into the build directory, so its "Commissioning.h"
 * resolves to the stand-in and the local key header is never read); the
 * accessors below only read its static state for the checks. The board's
 * main() (Core/Src/main.c) cannot run on a host (clock tree, LSE start), so
 * its order of calls is repeated in sim_firmware_main(). */
#include "lora_app.c"
#include "app_lorawan.h"
#include "sim_world.h"
#include "power_rail.h"

void sim_after_iteration(void);
void sim_fw_ready(void);

int sim_fw_mode(void) { return (int)power_policy.mode; }
uint32_t sim_fw_interval(void)
{
    if (Installing()) return INSTALL_INTERVAL_S;
    return PowerPolicy_Interval(power_policy.mode, tx_dutycycle_s);
}
uint16_t sim_fw_revision(void) { return settings.revision; }
uint16_t sim_fw_interval_setting(void) { return settings.interval_s; }
power_thresholds_t sim_fw_thresholds(void) { return settings.th; }
power_soc_t sim_fw_soc_tiers(void) { return settings.soc; }
bool sim_fw_joined(void)
{
    smtc_modem_status_mask_t m = 0;
    return modem_started && smtc_modem_get_status(STACK_ID, &m) == SMTC_MODEM_RC_OK && (m & SMTC_MODEM_STATUS_JOINED);
}

/* Core/Src/sys_app.c SystemApp_Init without trace and LPM driver setup. */
void SystemApp_Init(void)
{
    UTIL_TIMER_Init();
    Runtime_Init();
}

void sim_firmware_main(bool install)
{
    Runtime_EarlyInit();
    Standby_CheckWake();
    /* main.c: the reset floated EN5V, PowerRail_Init() drives it high again. */
    PowerRail_Init();
    MX_I2C2_Init();
    MX_LoRaWAN_Init();
    PulseCounter_Init();
    if (install) LoRaWAN_EnableInstallMode();
    sim_fw_ready();
    for (;;)
    {
        MX_LoRaWAN_Process();
        Runtime_Process();
        sim_after_iteration();
    }
}

bool sim_fw_installing(void) { return Installing(); }

/* Core/Src/main.c */
void Error_Handler(void) { Runtime_Fault(RUNTIME_FAULT_HAL); }
