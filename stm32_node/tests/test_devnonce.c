#include "devnonce_guard.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* lr1_mac_nvm_context_t as LBM writes it (lr1mac_core_context_save). */
static void lbm_ctx(uint8_t c[DEVNONCE_CTX_SIZE], uint16_t nonce, uint8_t region)
{
    memset(c, 0, DEVNONCE_CTX_SIZE);
    c[0] = 1U;                       /* ctx_version */
    memset(c + 4, 0xFF, 6);          /* join_nonce */
    c[11] = region;
    DevNonce_Set(c, nonce);
}

/* LBM's JoinRequest loop against a flash that only holds what Persist writes. */
static uint8_t flash[DEVNONCE_CTX_SIZE];
static bool flash_ok, fail_writes;
static unsigned writes;

static bool store(uint16_t used)
{
    uint8_t next[DEVNONCE_CTX_SIZE], out[DEVNONCE_CTX_SIZE];
    lbm_ctx(next, used, 1U);
    if (!DevNonce_Persist(flash, flash_ok, next, out)) return true;
    if (fail_writes) return false;
    memcpy(flash, out, sizeof flash);
    flash_ok = true;
    writes++;
    return true;
}

int main(void)
{
    /* CRC is lr1mac_utilities_crc: a context LBM wrote is valid, a flipped bit is not. */
    uint8_t c[DEVNONCE_CTX_SIZE];
    lbm_ctx(c, 7U, 1U);
    assert(DevNonce_CtxValid(c) && DevNonce_Get(c) == 7U);
    c[11] ^= 1U; assert(!DevNonce_CtxValid(c));
    uint8_t zero[DEVNONCE_CTX_SIZE] = {0};
    assert(DevNonce_Crc(zero, 36U) != 0U);

    /* Reservation: one write per block, flash always ahead of every nonce sent. */
    assert(DevNonce_Reserve(0U) == DEVNONCE_BLOCK && DevNonce_Reserve(0xFFF0U) == DEVNONCE_LAST);
    flash_ok = false; writes = 0;
    assert(store(0U));               /* factory reset context */
    assert(DevNonce_Get(flash) == DEVNONCE_BLOCK && writes == 1U);
    for (uint16_t n = 1U; n <= 1000U; ++n)
    {
        assert(n <= DevNonce_Get(flash));           /* never sent above the stored value */
        assert(store(n));
    }
    assert(writes == 1U + 1000U / DEVNONCE_BLOCK);
    assert(DevNonce_Get(flash) > 1000U);

    /* Restart: LBM loads the reserved value and continues above it. */
    uint16_t restored = DevNonce_Get(flash);
    assert(!DevNonce_Covered(flash, true, restored));     /* next join needs a new block */
    assert(DevNonce_Covered(flash, true, (uint16_t)(restored - 1U)));
    assert(!DevNonce_Covered(flash, false, 0U));

    /* Other fields changed (JoinAccept, region): written, reservation kept. */
    uint8_t next[DEVNONCE_CTX_SIZE], out[DEVNONCE_CTX_SIZE];
    lbm_ctx(next, (uint16_t)(restored - 5U), 2U);
    assert(DevNonce_Persist(flash, true, next, out) && DevNonce_Get(out) == restored && DevNonce_CtxValid(out));
    lbm_ctx(next, (uint16_t)(restored - 5U), 1U);
    assert(!DevNonce_Persist(flash, true, next, out));

    /* A failed block write: the stored value is the last nonce covered, the
     * caller stops the join, and a restart never goes below it. */
    flash_ok = true; lbm_ctx(flash, 64U, 1U);
    fail_writes = true;
    assert(store(63U));              /* below the block: nothing to write */
    assert(!store(64U));             /* block used up, write fails */
    assert(DevNonce_Get(flash) == 64U && !DevNonce_Covered(flash, true, 64U));
    fail_writes = false;

    /* End of range: never wraps, LAST is the last reservation. */
    lbm_ctx(flash, 0xFFF0U, 1U);
    assert(store(0xFFF0U) && DevNonce_Get(flash) == DEVNONCE_LAST);
    assert(!DevNonce_Covered(flash, true, DEVNONCE_LAST));
    puts("DevNonce: LBM context CRC, one flash write per 32 joins, restart above every nonce sent, failed write and end of range passed");
    return 0;
}
