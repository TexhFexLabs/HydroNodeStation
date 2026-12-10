#include "power_policy.h"

#define RESUME_TAG 0x52530000UL /* "RS" in the upper half of the backup word */
#define LOCKOUT_TAG 0x4C000000UL /* "L" in the top byte, seconds below */
#define LOCKOUT_MAX 0x00FFFFFFUL

bool PowerPolicy_Validate(const power_thresholds_t *t)
{
    const uint16_t v[] = {t->save, t->recovery, t->standby, t->resume};
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; ++i)
    {
        if (v[i] < POWER_PACK_MIN_MV || v[i] > POWER_PACK_MAX_MV) return false;
    }
    const uint32_t save = t->save, recovery = t->recovery, standby = t->standby, resume = t->resume;
    return standby + POWER_GAP_STANDBY_MV <= recovery &&
           recovery + POWER_GAP_RECOVERY_MV <= save &&
           recovery + POWER_GAP_RESUME_MV <= resume &&
           resume <= save + POWER_RESUME_ABOVE_SAVE_MV;
}

bool PowerPolicy_ValidateSoc(const power_soc_t *s)
{
    const uint8_t v[] = {s->save, s->minimal};
    for (unsigned i = 0; i < sizeof v / sizeof v[0]; ++i)
    {
        if (v[i] != 0U && (v[i] < POWER_SOC_MIN_PCT || v[i] > POWER_SOC_MAX_PCT)) return false;
    }
    return s->save == 0U || s->minimal == 0U || (uint32_t)s->minimal + POWER_SOC_GAP_PCT <= s->save;
}

void PowerPolicy_Init(power_policy_t *p, const power_thresholds_t *t, uint16_t mv, bool valid)
{
    *p = (power_policy_t){.th = *t,
                          .soc = POWER_DEFAULT_SOC,
                          .mode = (valid && mv >= t->resume) ? POWER_NORMAL : POWER_RECOVERY,
                          .voltage_mode = POWER_NORMAL,
                          .tier = POWER_TIER_NONE,
                          .soc_x100 = POWER_SOC_UNKNOWN};
}

void PowerPolicy_SetThresholds(power_policy_t *p, const power_thresholds_t *t)
{
    p->th = *t;
}

void PowerPolicy_SetSoc(power_policy_t *p, const power_soc_t *s)
{
    p->soc = *s;
}

static uint8_t count_up(uint8_t n) { return n < UINT8_MAX ? (uint8_t)(n + 1U) : n; }

void PowerPolicy_GaugeReading(power_policy_t *p, uint16_t soc_x100)
{
    if (soc_x100 > 10000U)
    {
        /* Unknown charge: the tier holds for two readings, then the voltage
         * alone decides, so a dead gauge never pins the station. */
        p->soc_x100 = POWER_SOC_UNKNOWN;
        p->soc_save_count = 0;
        p->soc_minimal_count = 0;
        if (p->soc_failures < 3U) { p->soc_failures++; }
        if (p->soc_failures >= 3U) { p->tier = POWER_TIER_NONE; }
        return;
    }
    p->soc_failures = 0;
    p->soc_x100 = soc_x100;
    const uint32_t save = p->soc.save, minimal = p->soc.minimal, soc = soc_x100;
    bool at_save = save != 0U && soc <= save * 100U;
    bool at_minimal = minimal != 0U && soc <= minimal * 100U;
    p->soc_save_count = at_save ? count_up(p->soc_save_count) : 0U;
    p->soc_minimal_count = at_minimal ? count_up(p->soc_minimal_count) : 0U;
    power_tier_t t = p->tier;
    /* Leave a tier only well above its level; MINIMAL steps down to SAVE first. */
    if (t == POWER_TIER_MINIMAL && (minimal == 0U || soc >= (minimal + POWER_SOC_EXIT_PCT) * 100U))
        t = POWER_TIER_SAVE;
    if (t == POWER_TIER_SAVE && (save == 0U || soc >= (save + POWER_SOC_EXIT_PCT) * 100U))
        t = POWER_TIER_NONE;
    if (t < POWER_TIER_SAVE && p->soc_save_count >= POWER_CONFIRM_READINGS) t = POWER_TIER_SAVE;
    if (p->soc_minimal_count >= POWER_CONFIRM_READINGS) t = POWER_TIER_MINIMAL;
    p->tier = t;
}

/* Running mode: the stricter of what the voltage and the charge ask for. */
static power_mode_t running_mode(const power_policy_t *p)
{
    if (p->tier == POWER_TIER_MINIMAL) return POWER_MINIMAL;
    if (p->tier == POWER_TIER_SAVE || p->voltage_mode == POWER_SAVE) return POWER_SAVE;
    return POWER_NORMAL;
}

void PowerPolicy_Update(power_policy_t *p, uint16_t mv, bool valid, uint32_t now)
{
    if (!valid)
    {
        /* A missing reading is no undervoltage: it never leads to RECOVERY
         * or Standby, and it breaks a row of low readings. The station keeps
         * the network; only after a while does it fall back to the SAVE plan.
         * RECOVERY (a boot without a reading included) is left only on valid
         * readings at or above resume. */
        p->low = 0;
        p->standby = false;
        p->stable = 0;
        p->below_save = 0;
        p->below_recovery = 0;
        if (p->failures == 0U) { p->failed_since = now; }
        p->failures = count_up(p->failures);
        if (p->mode != POWER_RECOVERY && p->failures >= POWER_UNKNOWN_READINGS &&
            (uint32_t)(now - p->failed_since) >= POWER_UNKNOWN_AFTER_S)
        {
            p->unknown = true;
            p->voltage_mode = POWER_SAVE;
            p->mode = running_mode(p);
        }
        return;
    }
    p->failures = 0;
    p->unknown = false;
    p->below_save = mv < p->th.save ? count_up(p->below_save) : 0U;
    p->below_recovery = mv < p->th.recovery ? count_up(p->below_recovery) : 0U;
    p->low = mv < p->th.standby ? count_up(p->low) : 0U;
    if (mv < p->th.recovery &&
        (p->mode == POWER_RECOVERY || p->below_recovery >= POWER_CONFIRM_READINGS))
    {
        p->mode = POWER_RECOVERY;
        p->stable = 0;
        p->standby = p->low >= 2U;
        return;
    }
    p->standby = false;
    uint32_t save_exit = (uint32_t)p->th.save + POWER_SAVE_EXIT_MV;
    if (p->mode == POWER_RECOVERY)
    {
        if (mv < p->th.resume) { p->stable = 0; return; }
        if (!p->stable) { p->stable = 1; p->recovery_since = now; }
        if ((uint32_t)(now - p->recovery_since) >= POWER_RESTART_STABLE_S)
        {
            p->voltage_mode = mv >= save_exit ? POWER_NORMAL : POWER_SAVE;
            p->mode = running_mode(p);
        }
        return;
    }
    if (mv < p->th.save)
    {
        if (p->below_save >= POWER_CONFIRM_READINGS) { p->voltage_mode = POWER_SAVE; }
    }
    else if (mv >= save_exit) { p->voltage_mode = POWER_NORMAL; }
    p->mode = running_mode(p);
}

uint32_t PowerPolicy_PackResume(uint16_t resume_mv)
{
    return RESUME_TAG | resume_mv;
}

uint16_t PowerPolicy_UnpackResume(uint32_t word)
{
    uint16_t mv = (uint16_t)word;
    if ((word & 0xFFFF0000UL) != RESUME_TAG || mv < POWER_PACK_MIN_MV || mv > POWER_PACK_MAX_MV)
        return POWER_DEFAULT_RESUME_MV;
    return mv;
}

uint32_t PowerPolicy_LockoutSeconds(uint32_t word)
{
    return (word & ~LOCKOUT_MAX) == LOCKOUT_TAG ? word & LOCKOUT_MAX : 0U;
}

uint32_t PowerPolicy_LockoutAdd(uint32_t word, uint16_t mv, bool valid, uint32_t elapsed_s)
{
    uint32_t s = PowerPolicy_LockoutSeconds(word);
    if (!valid) { return LOCKOUT_TAG | s; }
    if (mv < POWER_DEFAULT_RESUME_MV) { return LOCKOUT_TAG; }
    s = elapsed_s >= LOCKOUT_MAX - s ? LOCKOUT_MAX : s + elapsed_s;
    return LOCKOUT_TAG | s;
}

uint8_t PowerPolicy_Measurements(power_mode_t mode, uint8_t round)
{
    if (round == 0U || round > POWER_ROUNDS) { return 0U; }
    switch (mode)
    {
        case POWER_NORMAL:
            return (uint8_t)(((round % 5U == 0U) ? POWER_MEASURE_CO2 : 0U) |
                             ((round % 10U == 0U) ? POWER_MEASURE_PM : 0U));
        case POWER_SAVE:
            return (round % 10U == 0U) ? POWER_MEASURE_CO2 : 0U;
        default:
            return 0U;
    }
}

uint32_t PowerPolicy_Interval(power_mode_t mode, uint32_t base_s)
{
    if (mode == POWER_SAVE) return 2U * base_s;
    if (mode == POWER_MINIMAL) return base_s > POWER_MINIMAL_INTERVAL_S ? base_s : POWER_MINIMAL_INTERVAL_S;
    return base_s;
}

bool PowerPolicy_MeasuresUv(power_mode_t mode)
{
    return mode == POWER_NORMAL || mode == POWER_SAVE;
}
