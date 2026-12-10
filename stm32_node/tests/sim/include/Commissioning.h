/* Stand-in: the simulation never sees real keys (se-identity-local.h). */
#ifndef SIM_COMMISSIONING_H
#define SIM_COMMISSIONING_H
#define FORMAT_KEY(...) { __VA_ARGS__ }
#define FORMAT32_KEY(...) { __VA_ARGS__ }
#define LORAWAN_DEVICE_EUI 0x70,0xB3,0xD5,0x7E,0xD0,0x00,0x00,0x01
#define LORAWAN_JOIN_EUI 0,0,0,0,0,0,0,0
#define LORAWAN_APP_KEY 0
#define LORAWAN_GEN_APP_KEY 0
#define LORAWAN_VERSION_MAIN 1
#define LORAWAN_VERSION_SUB1 0
#define LORAWAN_VERSION_SUB2 4
#endif
