#include "board_temp.h"
#include "max17048.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    board_temp_t t;
    BoardTemp_Init(&t);
    assert(!t.valid);
    /* First plausible reading is the reference, out-of-range never. */
    assert(!BoardTemp_Accept(&t, -4709));
    assert(!t.valid);
    assert(BoardTemp_Accept(&t, -32));
    /* Field outliers next to -0.3 C: -47.09 (out of range), -28.06 (jump). */
    assert(!BoardTemp_Accept(&t, -4709));
    assert(!BoardTemp_Accept(&t, -2806));
    assert(t.last_x100 == -32);
    assert(BoardTemp_Accept(&t, 97));
    assert(t.rejects == 0U);
    /* A real change wins after three rejected readings in a row. */
    assert(!BoardTemp_Accept(&t, 2500));
    assert(!BoardTemp_Accept(&t, 2510));
    assert(!BoardTemp_Accept(&t, 2520));
    assert(BoardTemp_Accept(&t, 2530) && t.last_x100 == 2530);
    /* Charge inhibit: below 0 C on, from 3 C off, unchanged in between. */
    board_temp_t c = {0};
    assert(!BoardTemp_ChargeInhibit(false, &c));       /* no temperature yet */
    assert(BoardTemp_ChargeInhibit(true, &c));
    c = (board_temp_t){.last_x100 = -1, .valid = true};
    assert(BoardTemp_ChargeInhibit(false, &c));
    c.last_x100 = 0;    assert(!BoardTemp_ChargeInhibit(false, &c));
    c.last_x100 = 299;  assert(BoardTemp_ChargeInhibit(true, &c));
    c.last_x100 = 300;  assert(!BoardTemp_ChargeInhibit(true, &c));
    /* MAX17048 RCOMP: 0x97 at 20 C, -0.5/C above, -5/C below, clamped. */
    assert(MAX17048_RcompForTemp(2000) == 0x97);
    assert(MAX17048_RcompForTemp(3000) == 146);
    assert(MAX17048_RcompForTemp(1000) == 201);
    assert(MAX17048_RcompForTemp(0) == 251);
    assert(MAX17048_RcompForTemp(-500) == 255);
    assert(MAX17048_RcompForTemp(-4000) == 255);
    assert(MAX17048_RcompForTemp(8500) == 119);
    assert(MAX17048_RcompForTemp(1990) == 152);         /* rounded, not truncated */
    puts("Board temperature: outlier filter, re-reference after 3 rejects, charge inhibit 0/3 C and MAX17048 RCOMP passed");
}
