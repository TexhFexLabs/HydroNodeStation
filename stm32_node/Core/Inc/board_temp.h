#ifndef BOARD_TEMP_H
#define BOARD_TEMP_H
#include <stdint.h>
#include <stdbool.h>
/* Board temperature (MCU die sensor, inside the enclosure next to the cell):
 * outlier filter, fuel gauge temperature input and charge inhibit.
 *
 * The ADC reading jumps now and then to -28 .. -47 C for a single sample
 * (field data, November and December 2026). A reading is accepted when it is
 * within BOARD_TEMP_MIN..MAX and no more than BOARD_TEMP_STEP away from the
 * last accepted one. After BOARD_TEMP_MAX_REJECTS rejected readings in a row
 * the next plausible one becomes the new reference: the board really changed
 * (first reading after a long Standby, a moved station). */
#define BOARD_TEMP_MIN_X100     (-4000)
#define BOARD_TEMP_MAX_X100     (8500)
#define BOARD_TEMP_STEP_X100    (1000)
#define BOARD_TEMP_MAX_REJECTS  3U

/* No charging below 0 C, again from 3 C: a LiPo plates lithium when charged
 * cold, and the BQ25185 TS pin carries a fixed resistor (no NTC). */
#define CHARGE_INHIBIT_BELOW_X100  (0)
#define CHARGE_RELEASE_FROM_X100   (300)

typedef struct {
    int16_t last_x100;
    uint8_t rejects;
    bool valid;
} board_temp_t;

void BoardTemp_Init(board_temp_t *t);
/* True when the reading is accepted (and becomes last_x100). */
bool BoardTemp_Accept(board_temp_t *t, int16_t x100);
/* Charge inhibit with hysteresis. Without a trusted temperature the state
 * does not change; a station that never had one charges as before. */
bool BoardTemp_ChargeInhibit(bool inhibited, const board_temp_t *t);
#endif
