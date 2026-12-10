#ifndef DEVNONCE_GUARD_H
#define DEVNONCE_GUARD_H
#include <stdbool.h>
#include <stdint.h>
/* DevNonce reservation (firmware 2.2.2).
 *
 * LBM stores its LoRaWAN context, DevNonce included, after every JoinRequest:
 * one flash page erase per join attempt. Without a gateway that wore the NVM
 * pages out in months. The application keeps a reserved value in flash
 * instead: the stored context carries a DevNonce DEVNONCE_BLOCK above the
 * last one used, and is only written again once LBM has used it up. After a
 * restart LBM continues from the reserved value, so a nonce is never sent
 * twice, also when power fails right after a JoinRequest.
 *
 * Invariant: every JoinRequest LBM sends carries a nonce <= the value in
 * flash. Writing a new block when the stored one is reached (not exceeded)
 * keeps it; a write that fails stops the join until a write succeeds.
 *
 * The layout is lr1_mac_nvm_context_t (lr1mac_defs.h), 40 bytes, CRC
 * lr1mac_utilities_crc over the first 36. Pure functions, no flash access. */
#define DEVNONCE_CTX_SIZE    40U
#define DEVNONCE_BLOCK       32U
#define DEVNONCE_LAST        0xFFFFU  /* LBM wraps 0xFFFF -> 1: never let it */
#define DEVNONCE_WARN        0xF000U  /* from here a join reports 0x0546 */

uint32_t DevNonce_Crc(const uint8_t *buf, uint32_t len);
bool DevNonce_CtxValid(const uint8_t ctx[DEVNONCE_CTX_SIZE]);
uint16_t DevNonce_Get(const uint8_t ctx[DEVNONCE_CTX_SIZE]);
/* Sets the nonce and recomputes the CRC. */
void DevNonce_Set(uint8_t ctx[DEVNONCE_CTX_SIZE], uint16_t nonce);
/* Value to keep in flash once `used` was sent: used + block, at most LAST. */
uint16_t DevNonce_Reserve(uint16_t used);
/* LBM asks to store `next`; `stored` is what flash holds (stored_ok: it could
 * be read). Returns true when `out` must be written, false when flash already
 * covers it (only the nonce moved, still below the reservation). */
bool DevNonce_Persist(const uint8_t *stored, bool stored_ok, const uint8_t next[DEVNONCE_CTX_SIZE],
                      uint8_t out[DEVNONCE_CTX_SIZE]);
/* Before a JoinRequest: is the next nonce (current + 1) covered by flash? */
bool DevNonce_Covered(const uint8_t *stored, bool stored_ok, uint16_t current);
#endif
