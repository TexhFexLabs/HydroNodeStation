#ifndef POWER_POLICY_H
#define POWER_POLICY_H
#include <stdint.h>
#include <stdbool.h>
/* Battery thresholds in pack mV (1S LiPo: pack = cell). Defaults for the
 * station's LiPo; changeable by downlink 0x14 (firmware 2.1) and kept in NVM.
 *   NORMAL -> SAVE      POWER_CONFIRM_READINGS valid readings below save in a
 *                       row, back at save + POWER_SAVE_EXIT_MV
 *   -> RECOVERY         POWER_CONFIRM_READINGS valid readings below recovery in
 *                       a row, radio off. Only a low voltage does this.
 *   voltage unknown     POWER_UNKNOWN_READINGS invalid readings in a row over
 *                       at least POWER_UNKNOWN_AFTER_S: SAVE plan (no PM, no
 *                       flash writes since nvm_port reads the gauge itself),
 *                       still on air, 0x0323 open (firmware 2.2.2; before, it
 *                       went to RECOVERY and a 20-second bus disturbance or a
 *                       dead gauge took the station off the network)
 *   RECOVERY -> Standby two valid readings below standby in a row
 *   RECOVERY -> running resume or more, stable for POWER_RESTART_STABLE_S
 * Validate against the actual cell and its protection circuit. */
typedef struct { uint16_t save, recovery, standby, resume; } power_thresholds_t;
/* Charge levels from the fuel gauge (firmware 2.2.1), whole percent, 0 = off.
 *   -> SAVE      POWER_CONFIRM_READINGS gauge readings at or below save
 *   -> MINIMAL   the same at or below minimal
 * Each is left at its level + POWER_SOC_EXIT_PCT. The voltage thresholds stay
 * as the backstop (a dead gauge never keeps the station in a mode), and
 * RECOVERY and Standby depend on the voltage only.
 * Defaults for the 1200 mAh cell (about 1050 mAh left, 2 mA in NORMAL):
 * 25 % keeps about ten days of SAVE, 10 % about four days of MINIMAL. */
typedef struct { uint8_t save, minimal; } power_soc_t;
#define POWER_DEFAULT_SOC_SAVE      25U
#define POWER_DEFAULT_SOC_MINIMAL   10U
#define POWER_DEFAULT_SOC ((power_soc_t){POWER_DEFAULT_SOC_SAVE, POWER_DEFAULT_SOC_MINIMAL})
#define POWER_SOC_MIN_PCT           5U
#define POWER_SOC_MAX_PCT           80U
#define POWER_SOC_GAP_PCT           5U   /* minimal + 5 <= save when both are on */
#define POWER_SOC_EXIT_PCT          5U
#define POWER_SOC_UNKNOWN           0xFFFFU
#define POWER_DEFAULT_SAVE_MV       3500U
#define POWER_DEFAULT_RECOVERY_MV   3300U
#define POWER_DEFAULT_STANDBY_MV    3200U
#define POWER_DEFAULT_RESUME_MV     3600U
#define POWER_DEFAULT_THRESHOLDS \
    ((power_thresholds_t){POWER_DEFAULT_SAVE_MV, POWER_DEFAULT_RECOVERY_MV, \
                          POWER_DEFAULT_STANDBY_MV, POWER_DEFAULT_RESUME_MV})
#define POWER_SAVE_EXIT_MV          150U
/* A single reading never lowers the mode: a load step (SPS30 fan, radio) on a
 * cold cell pulls it 150 to 280 mV down for seconds (field data, December
 * 2026). Readings are taken at least POWER_CHECK_S apart when idle. */
#define POWER_CONFIRM_READINGS      2U
/* Rules shared with backend, web, apps and ESP firmware (Power-Sync §5).
 * 4100 mV is the backend's LiPo limit per cell (ThresholdRules): up to 2.2.1
 * the station took 4200, and save/resume 4200 mV held a healthy cell, which
 * rests below that, in RECOVERY/Standby for good. */
#define POWER_PACK_MIN_MV           2800U
#define POWER_PACK_MAX_MV           4100U
#define POWER_GAP_STANDBY_MV        50U   /* standby + 50 <= recovery */
#define POWER_GAP_RECOVERY_MV       50U   /* recovery + 50 <= save */
#define POWER_GAP_RESUME_MV         100U  /* recovery + 100 <= resume */
#define POWER_RESUME_ABOVE_SAVE_MV  400U  /* resume <= save + 400 */
/* Flash writes need a battery that will not brown out mid-erase; fixed, not
 * a setting, so a low recovery threshold never weakens it. */
#define POWER_FLASH_WRITE_MIN_MV    3300U
#define POWER_RESTART_STABLE_S 60U
#define POWER_UNKNOWN_READINGS 3U
#define POWER_UNKNOWN_AFTER_S  180U
#define POWER_CHECK_S 60U
/* The values are the mode byte of the settings report (fPort 6); 3 is
 * Standby on the backend side. */
typedef enum { POWER_NORMAL = 0, POWER_SAVE = 1, POWER_RECOVERY = 2, POWER_MINIMAL = 4 } power_mode_t;
/* Charge tier from the gauge, ordered by how much is switched off. */
typedef enum { POWER_TIER_NONE, POWER_TIER_SAVE, POWER_TIER_MINIMAL } power_tier_t;
typedef struct {
    power_thresholds_t th;
    power_soc_t soc;
    power_mode_t mode;
    /* What the voltage alone asks for while running: NORMAL or SAVE. */
    power_mode_t voltage_mode;
    power_tier_t tier;
    uint16_t soc_x100;
    uint32_t recovery_since;
    uint32_t failed_since;   /* first invalid reading of the current row */
    uint8_t stable, failures, low, below_save, below_recovery;
    uint8_t soc_save_count, soc_minimal_count, soc_failures;
    bool standby;
    bool unknown;            /* voltage unknown for a while: SAVE plan, 0x0323 */
} power_policy_t;
bool PowerPolicy_Validate(const power_thresholds_t *t);
bool PowerPolicy_ValidateSoc(const power_soc_t *s);
void PowerPolicy_Init(power_policy_t *p, const power_thresholds_t *t, uint16_t mv, bool valid);
/* New thresholds take effect at the next reading; the mode stays until then. */
void PowerPolicy_SetThresholds(power_policy_t *p, const power_thresholds_t *t);
void PowerPolicy_SetSoc(power_policy_t *p, const power_soc_t *s);
/* The gauge's charge in 0.01 %, POWER_SOC_UNKNOWN when it could not be read.
 * Feeds the tier; the mode follows at the next PowerPolicy_Update(). */
void PowerPolicy_GaugeReading(power_policy_t *p, uint16_t soc_x100);
void PowerPolicy_Update(power_policy_t *p, uint16_t mv, bool valid, uint32_t now);
/* The resume threshold travels through Standby in an RTC backup register, so
 * the hourly wake-up compares without reading flash. Unpack falls back to the
 * default for an empty or foreign word. */
uint32_t PowerPolicy_PackResume(uint16_t resume_mv);
uint16_t PowerPolicy_UnpackResume(uint32_t word);
/* Lockout fallback (2.2.2): time spent in RECOVERY/Standby although the cell
 * is at or above the factory resume threshold, i.e. only the configured
 * thresholds keep the station off the air. After POWER_LOCKOUT_S the station
 * returns to the factory thresholds and reports 0x0547. The count lives in
 * an RTC backup word (tagged, seconds saturate), so the hourly Standby
 * wake-ups add to it without flash. A valid reading below the factory resume
 * clears it, an invalid one neither adds nor clears. */
#define POWER_LOCKOUT_S             (3U * 86400U)
uint32_t PowerPolicy_LockoutAdd(uint32_t word, uint16_t mv, bool valid, uint32_t elapsed_s);
uint32_t PowerPolicy_LockoutSeconds(uint32_t word);
/* Adaptive measurement plan (TD_2_0_17). Rounds count 1..10.
 *   NORMAL:  base interval (180 s), CO2 every 5th round, PM every 10th.
 *   SAVE:    twice the base interval, CO2 every 10th round, no PM.
 *   MINIMAL: base interval but at least POWER_MINIMAL_INTERVAL_S,
 *            temperature, humidity, pressure and the block only (no UV).
 *   RECOVERY: no radio, no measurements. */
#define POWER_MEASURE_CO2 (1U << 0)
#define POWER_MEASURE_PM  (1U << 1)
#define POWER_MINIMAL_INTERVAL_S 900U
#define POWER_ROUNDS      10U
uint8_t PowerPolicy_Measurements(power_mode_t mode, uint8_t round);
uint32_t PowerPolicy_Interval(power_mode_t mode, uint32_t base_s);
/* The UV sensor is read in every running mode except MINIMAL. */
bool PowerPolicy_MeasuresUv(power_mode_t mode);
#endif
