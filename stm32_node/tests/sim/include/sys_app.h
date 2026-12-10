#ifndef SIM_SYS_APP_H
#define SIM_SYS_APP_H
#include <stdint.h>
#include "sys_conf.h"
#define TS_OFF 0
#define TS_ON 1
#define VLEVEL_OFF 0
#define VLEVEL_L 1
#define VLEVEL_M 2
#define VLEVEL_H 3
void sim_log(int level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
#define APP_LOG(ts, level, ...) do { (void)(ts); sim_log((level), __VA_ARGS__); } while (0)
#define LORAWAN_MAX_BAT 254
void SystemApp_Init(void);
uint8_t GetBatteryLevel(void);
int16_t GetTemperatureLevel(void);
void GetUniqueId(uint8_t *id);
#endif
