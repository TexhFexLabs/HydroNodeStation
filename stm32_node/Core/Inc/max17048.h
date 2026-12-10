/**
 ******************************************************************************
 * @file    max17048.h
 * @brief   MAX17048 fuel gauge driver - public API
 *
 * I2C address: 0x36 (7-bit)
 * Exposed measurements: cell voltage, state of charge and charge rate.
 * The gauge runs permanently in hibernate (HIBRT = 0xFFFF); ALRT is unused.
 ******************************************************************************
 */

#ifndef MAX17048_H
#define MAX17048_H

#include <stdint.h>

#define MAX17048_OK           ( 0)
#define MAX17048_ERR_I2C      (-1)
#define MAX17048_ERR_PARAM    (-2)
#define MAX17048_ERR_INIT     (-3)

typedef struct
{
    uint16_t voltage_mv;  /* Cell voltage in millivolts */
} MAX17048_Data_t;

typedef struct
{
    uint16_t soc_x100;    /* State of charge in 0.01 %, MAX17048_SOC_INVALID if unknown */
    int16_t  crate_x100;  /* Charge rate in 0.01 %/h, MAX17048_CRATE_INVALID if unknown */
} MAX17048_Gauge_t;

#define MAX17048_SOC_INVALID   (0xFFFFU)
#define MAX17048_CRATE_INVALID (INT16_MIN)

/* ModelGauge temperature compensation (CONFIG.RCOMP, upper byte). Without a
 * cell-specific model: RCOMP0 0x97 at 20 C, TempCoUp -0.5 and TempCoDown -5.0
 * per C (Maxim defaults). Without it the gauge assumes 20 C and reads a cold
 * cell, whose voltage sags under load, as emptier than it is. */
#define MAX17048_RCOMP0 (0x97)
static inline uint8_t MAX17048_RcompForTemp(int16_t t_x100)
{
    int32_t d = (int32_t)t_x100 - 2000;
    /* In 1/200 steps: -0.5/C above 20 C is -d/200, -5/C below is -10*d/200. */
    int32_t r200 = (int32_t)MAX17048_RCOMP0 * 200 - (d > 0 ? d : 10 * d);
    if (r200 <= 0) return 0U;
    int32_t r = (r200 + 100) / 200;
    return (uint8_t)(r > 255 ? 255 : r);
}

int32_t MAX17048_Init(void);
/* Writes RCOMP when it differs from the gauge's current value. */
int32_t MAX17048_SetRcomp(uint8_t rcomp);
/* SOC and charge rate for the payload block; also clears a pending alert. */
int32_t MAX17048_ReadGauge(MAX17048_Gauge_t *gauge);
int32_t MAX17048_Read(MAX17048_Data_t *data);
/* Charge rate only, for the 8 s sampler; MAX17048_CRATE_INVALID on failure. */
int32_t MAX17048_ReadCrate(int16_t *crate_x100);

#endif /* MAX17048_H */
