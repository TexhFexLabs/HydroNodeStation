#ifndef SIM_UTILITIES_CONF_H
#define SIM_UTILITIES_CONF_H
#include "sim_hal.h"
#include "utilities_def.h"
#define UTILS_INIT_CRITICAL_SECTION()
#define UTILS_ENTER_CRITICAL_SECTION() uint32_t primask_bit = __get_PRIMASK(); __disable_irq()
#define UTILS_EXIT_CRITICAL_SECTION() __set_PRIMASK(primask_bit)
#endif
