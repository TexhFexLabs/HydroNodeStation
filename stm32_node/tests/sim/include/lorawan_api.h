#ifndef SIM_LORAWAN_API_H
#define SIM_LORAWAN_API_H
#include <stdint.h>
typedef struct { uint8_t major, minor, patch, revision; } lr1mac_version_t;
lr1mac_version_t lorawan_api_get_spec_version(uint8_t stack_id);
lr1mac_version_t lorawan_api_get_regional_parameters_version(uint8_t stack_id);
uint16_t lorawan_api_devnonce_get(uint8_t stack_id);
#endif
