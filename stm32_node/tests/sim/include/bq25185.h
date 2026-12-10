#ifndef SIM_BQ25185_H
#define SIM_BQ25185_H
#include "sim_hal.h"
#define BQ25185_CE_RESET_PULSE_MS 500U
void BQ25185_ChargeDisable(void);
void BQ25185_ChargeEnable(void);
#endif
