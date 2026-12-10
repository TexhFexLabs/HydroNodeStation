/* Release values of Core/Inc/sys_conf.h, except the contact counters, which
 * the simulation builds in so their counting is exercised for years. */
#ifndef SIM_SYS_CONF_H
#define SIM_SYS_CONF_H
#define APP_LOG_ENABLED 0
#define DEBUGGER_ENABLED 0
#define LOW_POWER_DISABLE 0
#ifndef SCD41_ENABLED
#define SCD41_ENABLED 1
#endif
#ifndef PULSE_COUNTERS_ENABLED
#define PULSE_COUNTERS_ENABLED 1
#endif
#endif
