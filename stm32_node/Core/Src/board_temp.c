#include "board_temp.h"

void BoardTemp_Init(board_temp_t *t)
{
    *t = (board_temp_t){0};
}

bool BoardTemp_Accept(board_temp_t *t, int16_t x100)
{
    if (x100 < BOARD_TEMP_MIN_X100 || x100 > BOARD_TEMP_MAX_X100) return false;
    int32_t step = (int32_t)x100 - t->last_x100;
    if (step < 0) step = -step;
    if (t->valid && step > BOARD_TEMP_STEP_X100 && t->rejects < BOARD_TEMP_MAX_REJECTS)
    {
        t->rejects++;
        return false;
    }
    t->last_x100 = x100;
    t->rejects = 0U;
    t->valid = true;
    return true;
}

bool BoardTemp_ChargeInhibit(bool inhibited, const board_temp_t *t)
{
    if (!t->valid) return inhibited;
    if (t->last_x100 < CHARGE_INHIBIT_BELOW_X100) return true;
    if (t->last_x100 >= CHARGE_RELEASE_FROM_X100) return false;
    return inhibited;
}
