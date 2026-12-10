/* Simulation stand-in for Core/Inc/power_rail.h: the same API without
 * main.h/HAL. Implemented in sim_hw.c (rail state in the world model). */
#ifndef __POWER_RAIL_H__
#define __POWER_RAIL_H__
#include <stdbool.h>

typedef enum { POWER_RAIL_3V3SW, POWER_RAIL_5V } power_rail_t;

#define POWER_RAIL_SETTLE_MS     5U
#define POWER_RAIL_SPS30_BOOT_MS 100U

void PowerRail_Init(void);
void PowerRail_3V3Sw_Activate(void);
void PowerRail_3V3Sw_Deactivate(void);
void PowerRail_5V_Activate(void);
void PowerRail_5V_Deactivate(void);
bool PowerRail_IsOn(power_rail_t rail);

#endif
