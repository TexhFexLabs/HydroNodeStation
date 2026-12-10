#ifndef SIM_ADC_IF_H
#define SIM_ADC_IF_H
#include "sim_hal.h"
#define VDD_BAT 4250
#define VDD_MIN 3200
bool SYS_ReadSolarMv(uint16_t *panel_mv);
bool SYS_ReadBoardTemperature(int16_t *temperature_x100);
#endif
