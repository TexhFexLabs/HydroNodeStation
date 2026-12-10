#include "devnonce_guard.h"
#include <string.h>

#define NONCE_OFFSET 2U
#define CRC_OFFSET   36U

uint32_t DevNonce_Crc(const uint8_t *buf, uint32_t len)
{
    /* lr1mac_utilities_crc */
    uint32_t crc = 0xFFFFFFFAUL;
    while (len-- > 0U)
    {
        crc ^= *buf++;
        for (int i = 0; i < 8; i++) { crc = (crc >> 1) ^ (0xEDB88320UL & (0UL - (crc & 1UL))); }
    }
    return ~crc + 3UL;
}

static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

bool DevNonce_CtxValid(const uint8_t ctx[DEVNONCE_CTX_SIZE])
{
    return DevNonce_Crc(ctx, CRC_OFFSET) == get32(ctx + CRC_OFFSET);
}

uint16_t DevNonce_Get(const uint8_t ctx[DEVNONCE_CTX_SIZE])
{
    return (uint16_t)(ctx[NONCE_OFFSET] | (ctx[NONCE_OFFSET + 1U] << 8));
}

void DevNonce_Set(uint8_t ctx[DEVNONCE_CTX_SIZE], uint16_t nonce)
{
    ctx[NONCE_OFFSET] = (uint8_t)nonce;
    ctx[NONCE_OFFSET + 1U] = (uint8_t)(nonce >> 8);
    uint32_t crc = DevNonce_Crc(ctx, CRC_OFFSET);
    for (uint32_t i = 0; i < 4U; ++i) { ctx[CRC_OFFSET + i] = (uint8_t)(crc >> (8U * i)); }
}

uint16_t DevNonce_Reserve(uint16_t used)
{
    return used >= DEVNONCE_LAST - DEVNONCE_BLOCK ? (uint16_t)DEVNONCE_LAST : (uint16_t)(used + DEVNONCE_BLOCK);
}

/* Everything but the nonce and the CRC equal. */
static bool same_rest(const uint8_t *a, const uint8_t *b)
{
    return a[0] == b[0] && memcmp(a + NONCE_OFFSET + 2U, b + NONCE_OFFSET + 2U, CRC_OFFSET - NONCE_OFFSET - 2U) == 0;
}

bool DevNonce_Persist(const uint8_t *stored, bool stored_ok, const uint8_t next[DEVNONCE_CTX_SIZE],
                      uint8_t out[DEVNONCE_CTX_SIZE])
{
    uint16_t used = DevNonce_Get(next);
    memcpy(out, next, DEVNONCE_CTX_SIZE);
    if (!stored_ok || !DevNonce_CtxValid(stored))
    {
        DevNonce_Set(out, DevNonce_Reserve(used));
        return true;
    }
    uint16_t reserved = DevNonce_Get(stored);
    if (used < reserved)
    {
        if (same_rest(stored, next)) { return false; }
        DevNonce_Set(out, reserved);   /* other fields changed: keep the reservation */
        return true;
    }
    DevNonce_Set(out, DevNonce_Reserve(used));
    return true;
}

bool DevNonce_Covered(const uint8_t *stored, bool stored_ok, uint16_t current)
{
    return stored_ok && DevNonce_CtxValid(stored) && current < DevNonce_Get(stored);
}
