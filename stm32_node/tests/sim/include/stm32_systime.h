#ifndef SIM_STM32_SYSTIME_H
#define SIM_STM32_SYSTIME_H
#include <stdint.h>
typedef struct { uint32_t Seconds; int16_t SubSeconds; } SysTime_t;
SysTime_t SysTimeGetMcuTime(void);
#endif
