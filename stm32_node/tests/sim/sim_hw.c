/* Hardware and time model of the long-run simulation.
 *
 * Virtual time in milliseconds. The RTC counter (1024 Hz, 32 bit, keeps
 * running across MCU resets), the UTIL timer driver, STOP2, the IWDG, the
 * battery with charger and solar panel, the fuel gauge (VCELL conversion every
 * 45 s in hibernate), the sensors on I2C, the flash pages and the contact
 * inputs. The firmware above it is compiled unchanged. */
#include "sim_world.h"
#include "sim_hal.h"
#include "stm32_timer.h"
#include "stm32_systime.h"
#include "max17048.h"
#include "ina226.h"
#include "sht45.h"
#include "bmp390.h"
#include "ltr390.h"
#include "scd41.h"
#include "sps30.h"
#include "power_rail.h"
#include "led.h"
#include "nvm_store.h"
#include "power_policy.h"
#include "lorawan_api.h"
#include "adc_if.h"
#include "i2c.h"
#include "bq25185.h"
#include "sys_app.h"
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>

world_t *W;
I2C_HandleTypeDef hi2c2;
RNG_HandleTypeDef hrng;
RTC_HandleTypeDef hrtc;
RCC_TypeDef sim_rcc;
IWDG_TypeDef sim_iwdg;
FLASH_TypeDef sim_flash_regs;
static RTC_TypeDef rtc_regs;

/* Child-local (reset by every boot, because every boot is a fresh fork). */
static uint32_t primask;
static bool in_isr, in_child, fw_ready, slept, rtc_irq_pending, sb_flag;
static uint64_t boot_ms, iter_t0;
static uint32_t boot_counter, timer_context;
static bool alarm_armed;
static uint64_t alarm_ms;
static uint64_t override_ms;  /* time seen by an ISR replayed inside a sleep */
static uint32_t last_i2c_error;
static int cur_mode = -1;
static uint64_t awake_since;

#define IWDG_MS          31000ULL   /* 32.8 s nominal, LSI +5 % */
#define BROWNOUT_MV      2900.0     /* LDO dropout / cell protection, under load */
#define RESTORE_MV       3350.0     /* supply comes back (charger present) */
#define STANDBY_MA       0.03
#define OFF_MA           0.0
#define SELF_DISCHARGE_MA 0.03
#define SPS_MA           85.0       /* SPS30 fan, battery side through the 5 V boost */
#define SCD_MA           15.0
#define TX_MA            45.0
#define RX_MA            6.0
#define CPU_MA           3.5
#define CHARGE_MAX_MA    150.0

/* ----------------------------------------------------------------- misc */
uint32_t sim_rand(void)
{
    uint64_t x = W->rng;
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    W->rng = x;
    return (uint32_t)(x >> 16);
}
double sim_uniform(void) { return (sim_rand() & 0xFFFFFFU) / 16777216.0; }

uint64_t sim_now(void) { return override_ms ? override_ms : W->t_ms; }

static void push_text(char (*list)[200], uint32_t *n, uint32_t cap, const char *fmt, va_list ap)
{
    char line[200];
    vsnprintf(line, sizeof line, fmt, ap);
    for (uint32_t i = 0; i < *n; ++i)
        if (strncmp(list[i] + 12, line, 60) == 0) return;   /* same finding, keep the first */
    if (*n >= cap) return;
    snprintf(list[*n], 200, "day %6.1f: %s", W->t_ms / 86400000.0, line);
    (*n)++;
}
void sim_problem(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    W->problems_total++;
    push_text(W->problem, &W->problem_n, SIM_PROBLEM_N, fmt, ap);
    va_end(ap);
}
void sim_note(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    push_text(W->note, &W->note_n, SIM_NOTE_N, fmt, ap);
    va_end(ap);
}
void sim_log(int level, const char *fmt, ...)
{
    if (!getenv("SIM_TRACE") || level > atoi(getenv("SIM_TRACE"))) return;
    va_list ap; va_start(ap, fmt);
    fprintf(stderr, "[%10.3f] ", W->t_ms / 1000.0);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

/* ------------------------------------------------------------- CPU / IRQ */
static void dispatch_isrs(void);
uint32_t __get_PRIMASK(void) { return primask; }
void __disable_irq(void) { primask = 1U; }
void __enable_irq(void) { primask = 0U; dispatch_isrs(); }
void __set_PRIMASK(uint32_t p) { primask = p; if (!p) dispatch_isrs(); }

void HAL_NVIC_SetPriority(int irq, uint32_t pre, uint32_t sub) { (void)irq; (void)pre; (void)sub; }
void HAL_NVIC_EnableIRQ(int irq) { (void)irq; }
void HAL_GPIO_Init(void *port, GPIO_InitTypeDef *init) { (void)port; (void)init; }
void HAL_GPIO_WritePin(void *port, uint32_t pin, int state) { (void)port; (void)pin; (void)state; }
void HAL_PWR_EnableBkUpAccess(void) { }
void sim_clear_reset_flags(void) { sim_rcc.CSR = 0U; }
uint32_t HAL_RTCEx_BKUPRead(RTC_HandleTypeDef *h, uint32_t reg) { (void)h; return W->bkp[reg & 15U]; }
void HAL_RTCEx_BKUPWrite(RTC_HandleTypeDef *h, uint32_t reg, uint32_t v) { (void)h; W->bkp[reg & 15U] = v; }
uint8_t SystemClock_LseAttempts(void) { return 1U; }
HAL_StatusTypeDef HAL_RNG_Init(RNG_HandleTypeDef *h) { (void)h; return HAL_OK; }
HAL_StatusTypeDef HAL_RNG_GenerateRandomNumber(RNG_HandleTypeDef *h, uint32_t *v) { (void)h; *v = sim_rand(); return HAL_OK; }
HAL_StatusTypeDef HAL_RNG_DeInit(RNG_HandleTypeDef *h) { (void)h; return HAL_OK; }
void BSP_RADIO_SwitchPowerOff(void) { }
void GetUniqueId(uint8_t *id) { for (int i = 0; i < 8; ++i) id[i] = (uint8_t)(0x10 + i); }
uint8_t GetBatteryLevel(void) { return 200U; }
int16_t GetTemperatureLevel(void) { return 20; }
lr1mac_version_t lorawan_api_get_spec_version(uint8_t s) { (void)s; return (lr1mac_version_t){1, 0, 4, 0}; }
lr1mac_version_t lorawan_api_get_regional_parameters_version(uint8_t s) { (void)s; return (lr1mac_version_t){2, 1, 0, 1}; }

void sim_exit(int kind)
{
    uint32_t csr = 0U;
    switch (kind)
    {
        case EXIT_RESET: csr = 1UL << 28; break;
        case EXIT_IWDG: csr = 1UL << 29; break;
        case EXIT_BROWNOUT: case EXIT_POWERCUT: csr = (1UL << 27) | (1UL << 26); break;
        default: break;
    }
    W->csr_next = csr;
    W->exit_kind = kind;
    fflush(stdout); fflush(stderr);
    _exit(kind);
}
void NVIC_SystemReset(void) { sim_exit(EXIT_RESET); }
void HAL_NVIC_SystemReset(void) { sim_exit(EXIT_RESET); }

/* ------------------------------------------------------------------ RTC */
static uint64_t total_ticks(uint64_t t) { return (uint64_t)W->rtc_tick0 + t * 1024U / 1000U; }
static uint64_t tick_time(uint64_t total) /* first ms at which the counter reaches it */
{
    uint64_t k = total - W->rtc_tick0;
    return (k * 1000U + 1023U) / 1024U;
}
static uint32_t counter_now(void) { return (uint32_t)total_ticks(sim_now()); }

SysTime_t SysTimeGetMcuTime(void)
{
    /* TIMER_IF_GetTime: MSBticks restart at 0 with every boot, the counter
     * keeps running in the backup domain. */
    uint64_t x = (uint64_t)boot_counter + (total_ticks(sim_now()) - total_ticks(boot_ms));
    return (SysTime_t){ (uint32_t)(x >> 10), (int16_t)(((x & 1023U) * 1000U) >> 10) };
}
uint32_t HAL_GetTick(void)
{
    SysTime_t s = SysTimeGetMcuTime();
    return s.Seconds * 1000U + (uint32_t)s.SubSeconds;
}
RTC_TypeDef *sim_rtc_regs(void) { rtc_regs.SSR = UINT32_MAX - counter_now(); return &rtc_regs; }

static UTIL_TIMER_Status_t drv_init(void) { timer_context = counter_now(); return UTIL_TIMER_OK; }
static UTIL_TIMER_Status_t drv_deinit(void) { return UTIL_TIMER_OK; }
static UTIL_TIMER_Status_t drv_start(uint32_t timeout)
{
    /* RTC alarm A compares the 32-bit counter: it fires when the counter
     * reaches context + timeout, a full wrap later if that is already past. */
    uint32_t target = timer_context + timeout;
    uint32_t delta = target - counter_now();
    if (delta == 0U) delta = 1U;
    alarm_ms = tick_time(total_ticks(sim_now()) + delta);
    if (alarm_ms <= sim_now()) alarm_ms = sim_now() + 1U;
    if (delta > 0x80000000U)
        sim_problem("UTIL timer alarm armed %u ticks ahead (behind the counter, fires after a wrap)", delta);
    alarm_armed = true;
    return UTIL_TIMER_OK;
}
static UTIL_TIMER_Status_t drv_stop(void) { alarm_armed = false; rtc_irq_pending = false; return UTIL_TIMER_OK; }
static uint32_t drv_set_ctx(void) { timer_context = counter_now(); return timer_context; }
static uint32_t drv_get_ctx(void) { return timer_context; }
static uint32_t drv_elapsed(void) { return counter_now() - timer_context; }
static uint32_t drv_value(void) { return counter_now(); }
static uint32_t drv_min(void) { return 3U; }
static uint32_t drv_ms2tick(uint32_t ms) { return (uint32_t)((((uint64_t)ms) << 10) / 1000U); }
static uint32_t drv_tick2ms(uint32_t t) { return (uint32_t)((((uint64_t)t) * 1000U) >> 10); }
const UTIL_TIMER_Driver_s UTIL_TimerDriver = {
    drv_init, drv_deinit, drv_start, drv_stop, drv_set_ctx, drv_get_ctx, drv_elapsed, drv_value, drv_min,
    drv_ms2tick, drv_tick2ms };

/* --------------------------------------------------------- environment */
static double env_cache_key = -1, env_air, env_g, env_box;
static void env_update(uint64_t t)
{
    double key = (double)(t / 60000U);
    if (key == env_cache_key) return;
    env_cache_key = key;
    double day = t / 86400000.0;
    double doy = fmod(day, 365.0);
    double hour = fmod(day, 1.0) * 24.0;
    /* Clear-sky irradiance, 48 deg N, local solar time. */
    double decl = 23.44 * M_PI / 180.0 * sin(2.0 * M_PI * (284.0 + doy) / 365.0);
    double lat = 48.0 * M_PI / 180.0;
    double ha = (hour - 12.0) * 15.0 * M_PI / 180.0;
    double sin_el = sin(lat) * sin(decl) + cos(lat) * cos(decl) * cos(ha);
    double g = sin_el > 0 ? 1000.0 * pow(sin_el, 1.15) : 0.0;
    env_g = g * scen_clearness(t);
    env_air = scen_air_temp(t);
    env_box = env_air + 12.0 * env_g / 1000.0 + 1.0;
    if (env_box < W->temp_min) W->temp_min = env_box;
    if (env_box > W->temp_max) W->temp_max = env_box;
}
double sim_irradiance(void) { env_update(sim_now()); return env_g; }
double sim_box_temp(void) { env_update(sim_now()); return env_box; }

/* ---------------------------------------------------------------- battery */
double sim_ocv_mv(double soc)
{
    static const double s[] = {0.0, 0.03, 0.06, 0.10, 0.20, 0.30, 0.40, 0.50, 0.60, 0.70, 0.80, 0.90, 1.0};
    static const double v[] = {3000, 3300, 3450, 3580, 3690, 3745, 3785, 3825, 3875, 3945, 4025, 4105, 4190};
    if (soc <= 0) return v[0];
    for (int i = 1; i < 13; ++i)
        if (soc <= s[i]) return v[i - 1] + (v[i] - v[i - 1]) * (soc - s[i - 1]) / (s[i] - s[i - 1]);
    return v[12];
}
double sim_r_int(void)
{
    /* Ohm, cell + protection + wiring; at 0 degC an 85 mA fan load sags about
     * 230 mV (field data: 150 to 280 mV). */
    double t = sim_box_temp();
    return 0.55 * exp((25.0 - t) / 19.0) + 0.15;
}
static double charge_ma(void)
{
    if (W->powered && !W->standby && W->ce_high_fw) return 0.0;
    double panel = 100.0 * sim_irradiance() / 1000.0;   /* 5.7 V / 100 mA panel */
    double i = panel < CHARGE_MAX_MA ? panel : CHARGE_MAX_MA;
    if (W->soc > 0.92) i *= (1.0 - W->soc) / 0.08;
    return i > 0 ? i : 0.0;
}
static double load_ma(uint64_t t)
{
    if (!W->powered) return OFF_MA;
    if (W->standby) return STANDBY_MA;
    double i = scen_base_ma();
    if (W->sps_measuring || W->sps_cleaning) i += SPS_MA;
    if (t < W->scd_busy_until_ms) i += SCD_MA;
    if (t < W->radio_until_ms) i += TX_MA;
    else if (t < W->radio_until_ms + 2200U) i += RX_MA;
    if (in_child && !slept) i += CPU_MA;
    return i;
}
double sim_v_term_mv(double i_load)
{
    return sim_ocv_mv(W->soc) + (charge_ma() - i_load) * sim_r_int();
}
static void gauge_convert(uint64_t t)
{
    double v = sim_v_term_mv(load_ma(t));
    W->gauge_vcell_mv = floor(v / 1.25) * 1.25;
    double soc_pct = W->soc * 100.0;
    if (W->crate_ref_ms == 0) { W->crate_ref_ms = t; W->crate_ref_soc = soc_pct; }
    else if (t - W->crate_ref_ms >= 600000U)
    {
        W->crate_pct_h = (soc_pct - W->crate_ref_soc) * 3600000.0 / (double)(t - W->crate_ref_ms);
        W->crate_ref_ms = t; W->crate_ref_soc = soc_pct;
    }
}
static void integrate(uint64_t t0, uint64_t t1)
{
    double h = (t1 - t0) / 3600000.0;
    double il = load_ma(t0), ic = charge_ma();
    W->mah_load += il * h;
    W->mah_solar += ic * h;
    W->soc += (ic - il - SELF_DISCHARGE_MA) * h / W->cap_mah;
    if (W->soc > 1.0) W->soc = 1.0;
    if (W->soc < 0.0) W->soc = 0.0;
    W->last_i_ma = il;
    if (W->powered && !W->standby)
    {
        double v = sim_v_term_mv(il);
        W->last_v_term = v;
        if (v < W->v_term_min) W->v_term_min = v;
        double idle = sim_ocv_mv(W->soc) - scen_base_ma() * sim_r_int();
        if (idle < W->v_idle_min) { W->v_idle_min = idle; W->v_idle_min_at = t1; }
    }
    int m = !W->powered ? 5 : W->standby ? 4 : cur_mode < 0 ? 0 : cur_mode == 4 ? 3 : cur_mode == 2 ? 2 : cur_mode;
    W->mode_ms[m] += t1 - t0;
    if (!W->powered) W->off_ms += t1 - t0;
    if (W->standby) W->standby_ms += t1 - t0;
}

/* --------------------------------------------------------- contact inputs */
static uint64_t pulse_next(int ch, uint64_t from)
{
    uint32_t r = scen_pulse_rate_mhz(ch, from);   /* pulses per 1000 s */
    if (r == 0U) return from + 600000U;           /* re-check the rate in 10 min */
    double mean_ms = 1e6 / r;
    double u = sim_uniform();
    return from + 1U + (uint64_t)(-log(1.0 - u) * mean_ms);
}

/* --------------------------------------------------------------- advance */
static void consume_iwdg(void)
{
    if (sim_iwdg.KR == 0xAAAAU || sim_iwdg.KR == 0xCCCCU) { W->last_feed_ms = W->t_ms; sim_iwdg.KR = 0U; }
}
static void dispatch_isrs(void)
{
    if (in_isr || primask) return;
    in_isr = true;
    while (rtc_irq_pending)
    {
        rtc_irq_pending = false;
        UTIL_TIMER_IRQ_Handler();
    }
    in_isr = false;
}
static void pulses_until(uint64_t t)
{
    for (int ch = 0; ch < 2; ++ch)
    {
        uint64_t *nx = ch ? &W->pulse_next1 : &W->pulse_next0;
        if (*nx == 0) *nx = pulse_next(ch, W->t_ms);
        while (*nx <= t)
        {
            uint64_t at = *nx;
            bool real = scen_pulse_rate_mhz(ch, at) != 0U;
            *nx = pulse_next(ch, at);
            if (!real) continue;
            W->pulses_in[ch]++;
            if (!in_child || !fw_ready || !W->powered || W->standby) { W->pulses_lost_off[ch]++; continue; }
            /* EXTI ISR at its own time; a pulse inside a STOP2 sleep wakes the
             * MCU only for the ISR (the main-loop pass it causes is not run). */
            override_ms = at;
            bool was = in_isr; in_isr = true;
            HAL_GPIO_EXTI_Callback(ch ? CNT2_Pin : CNT1_Pin);
            in_isr = was;
            override_ms = 0;
        }
    }
}
void sim_advance_to(uint64_t target)
{
    if (in_child) consume_iwdg();
    while (W->t_ms < target)
    {
        uint64_t t = W->t_ms, next = target;
        if (in_child && alarm_armed && alarm_ms < next) next = alarm_ms > t ? alarm_ms : t + 1U;
        if (W->gauge_next_ms > t && W->gauge_next_ms < next) next = W->gauge_next_ms;
        if (W->radio_until_ms > t && W->radio_until_ms < next) next = W->radio_until_ms;
        if (W->radio_until_ms + 2200U > t && W->radio_until_ms + 2200U < next) next = W->radio_until_ms + 2200U;
        if (W->scd_busy_until_ms > t && W->scd_busy_until_ms < next) next = W->scd_busy_until_ms;
        uint64_t minute = (t / 60000U + 1U) * 60000U;
        if (minute < next) next = minute;
        if (in_child && !W->standby && W->last_feed_ms + IWDG_MS + 1U < next) next = W->last_feed_ms + IWDG_MS + 1U;
        if (next >= W->end_ms) next = W->end_ms;
        integrate(t, next);
        pulses_until(next);
        W->t_ms = next;
        if (next >= W->gauge_next_ms) { gauge_convert(next); W->gauge_next_ms = next + 45000U; }
        uint32_t day = (uint32_t)(next / 86400000U);
        if (day < SIM_MAX_DAYS && (W->day_soc_min[day] == 0.0f || W->soc < W->day_soc_min[day])) W->day_soc_min[day] = (float)W->soc;
        if (W->t_ms >= W->end_ms) { if (in_child) sim_exit(EXIT_END); return; }
        if (in_child)
        {
            if (W->powered && W->last_v_term < BROWNOUT_MV)
            {
                W->brownouts++;
                sim_problem("supply collapsed: %.0f mV under %.1f mA (soc %.1f %%, mode %d)",
                            W->last_v_term, W->last_i_ma, W->soc * 100.0, cur_mode);
                sim_exit(EXIT_BROWNOUT);
            }
            if (!W->standby && W->t_ms - W->last_feed_ms > IWDG_MS)
            {
                W->iwdg_resets++;
                sim_problem("IWDG reset: no watchdog feed for %.1f s (mode %d)",
                            (W->t_ms - W->last_feed_ms) / 1000.0, cur_mode);
                sim_exit(EXIT_IWDG);
            }
            if (alarm_armed && W->t_ms >= alarm_ms) { alarm_armed = false; rtc_irq_pending = true; }
            dispatch_isrs();
            if (rtc_irq_pending && slept) return;   /* the pending alarm ends the STOP2 sleep */
        }
    }
}
void sim_advance_ms(uint64_t ms) { sim_advance_to(W->t_ms + ms); }
static void busy(uint32_t ms) { if (ms) sim_advance_ms(ms); }

/* STOP2 until the next interrupt: RTC alarm (UTIL timers incl. the 8 s sleep
 * timer) or the radio. Entered with PRIMASK set, like the firmware does. */
void UTIL_LPM_EnterLowPower(void)
{
    uint64_t wake = W->end_ms;
    if (alarm_armed && alarm_ms < wake) wake = alarm_ms;
    uint64_t m = sim_modem_next_ms();
    if (m < wake) wake = m;
    if (wake <= W->t_ms) return;
    slept = true;
    awake_since = 0;
    sim_advance_to(wake);
}

void HAL_Delay(uint32_t ms) { busy(ms); }

void sim_after_iteration(void)
{
    consume_iwdg();
    if (!slept)
    {
        /* A pass without sleeping costs CPU time; a firmware that never
         * sleeps shows up here instead of freezing the virtual clock. */
        if (W->t_ms == iter_t0) sim_advance_ms(1U);
        if (!awake_since) awake_since = W->t_ms;
        else if (W->t_ms - awake_since > 120000U)
        {
            sim_problem("MCU awake for more than 120 s without STOP2 (mode %d)", cur_mode);
            awake_since = W->t_ms;
        }
    }
    slept = false;
    iter_t0 = W->t_ms;
    if (++W->loop_iterations >= 1000000U) { W->loop_iterations = 0; W->loop_iterations_hi++; }
    int m = sim_fw_mode();
    if (m != cur_mode)
    {
        if (cur_mode >= 0)
        {
            W->mode_changes++;
            if (cur_mode == POWER_RECOVERY || m == POWER_RECOVERY) W->disturbed = true;
            if (W->mlog_n < SIM_MLOG_N)
            {
                mlog_t *e = &W->mlog[W->mlog_n++];
                e->t_ms = W->t_ms; e->from = (uint8_t)cur_mode; e->to = (uint8_t)m;
                e->idle_mv = (uint16_t)(sim_ocv_mv(W->soc) - scen_base_ma() * sim_r_int());
                e->loaded_mv = (uint16_t)W->last_v_term;
                e->gauge_mv = (uint16_t)W->gauge_vcell_mv;
                e->soc_x100 = (uint16_t)(W->soc * 10000.0);
            }
        }
        cur_mode = m;
    }
}

/* Every boot is a fresh process: start the clock view and the IWDG. */
void sim_child_start(void)
{
    in_child = true;
    boot_ms = W->t_ms;
    boot_counter = (uint32_t)total_ticks(boot_ms);
    iter_t0 = W->t_ms;
    sim_rcc.CSR = W->csr_next;
    W->csr_next = 0;
    sb_flag = W->standby_wake;
    W->standby_wake = false;
    W->standby = false;
    W->powered = true;
    W->last_feed_ms = W->t_ms;
    sim_flash_regs.OPTR = W->iwdg_stdby_ok ? 0U : FLASH_OPTR_IWDG_STDBY;
    W->sps_measuring = W->sps_measuring && W->powered;
}
void sim_fw_ready(void) { fw_ready = true; cur_mode = sim_fw_mode(); }

/* Parent side: time passes without firmware (Standby, supply off). */
void sim_parent_advance(uint64_t to)
{
    in_child = false;
    sim_advance_to(to);
}

/* --------------------------------------------------------------- standby */
int sim_pwr_flag(uint32_t f) { return f == PWR_FLAG_SB ? sb_flag : 0; }
void sim_pwr_clear(uint32_t f) { if (f == PWR_FLAG_SB) sb_flag = false; }
void MX_RTC_Init(void) { }
static uint32_t standby_alarm_ssr;
static bool standby_alarm_set;
HAL_StatusTypeDef HAL_RTC_DeactivateAlarm(RTC_HandleTypeDef *h, uint32_t a) { (void)h; (void)a; standby_alarm_set = false; return HAL_OK; }
HAL_StatusTypeDef HAL_RTC_SetAlarm_IT(RTC_HandleTypeDef *h, RTC_AlarmTypeDef *a, uint32_t f)
{
    (void)h; (void)f;
    standby_alarm_ssr = a->AlarmTime.SubSeconds;
    standby_alarm_set = true;
    return HAL_OK;
}
void HAL_PWREx_EnableInternalWakeUpLine(void) { }
void HAL_PWR_EnterSTANDBYMode(void)
{
    if (!standby_alarm_set)
    {
        sim_problem("Standby entered without a wake-up alarm");
        W->standby_wake_ms = W->t_ms + 86400000ULL * 365U;
    }
    else
    {
        /* SSR counts down; the alarm matches when it reaches the value. */
        uint32_t ssr = UINT32_MAX - counter_now();
        uint32_t ticks = ssr - standby_alarm_ssr;
        W->standby_wake_ms = tick_time(total_ticks(W->t_ms) + ticks);
    }
    W->standby_entries++;
    W->standby = true;
    sim_exit(EXIT_STANDBY);
}

/* ---------------------------------------------------------------- I2C parts */
static bool fails(int comp)
{
    comp_state_t s = scen_component(comp, W->t_ms);
    bool f = s.mode == CS_GONE || (s.mode == CS_FLAKY && (int)(sim_rand() % 100U) < s.pct);
    last_i2c_error = f ? 4U : 0U;   /* HAL_I2C_ERROR_AF */
    return f;
}
uint32_t HAL_I2C_GetError(I2C_HandleTypeDef *h) { (void)h; return last_i2c_error; }
void MX_I2C2_Init(void) { }
int32_t I2C2_RecoverBus(void) { W->i2c_recovers++; busy(2); return 0; }

int32_t MAX17048_Init(void) { busy(1); return fails(C_GAUGE) ? MAX17048_ERR_I2C : MAX17048_OK; }
int32_t MAX17048_SetRcomp(uint8_t r) { (void)r; return fails(C_GAUGE) ? MAX17048_ERR_I2C : MAX17048_OK; }
int32_t MAX17048_Read(MAX17048_Data_t *d)
{
    if (fails(C_GAUGE)) return MAX17048_ERR_I2C;
    d->voltage_mv = (uint16_t)W->gauge_vcell_mv;
    return MAX17048_OK;
}
int32_t MAX17048_ReadGauge(MAX17048_Gauge_t *g)
{
    g->soc_x100 = MAX17048_SOC_INVALID;
    g->crate_x100 = MAX17048_CRATE_INVALID;
    if (fails(C_GAUGE)) return MAX17048_ERR_I2C;
    /* ModelGauge estimate: true charge plus a slowly varying error. */
    double est = W->soc * 100.0 + 2.0 * sin(W->t_ms / 86400000.0 / 9.0);
    if (est < 0) est = 0;
    g->soc_x100 = (uint16_t)(est * 100.0);
    g->crate_x100 = (int16_t)(W->crate_pct_h * 100.0);
    return MAX17048_OK;
}
int32_t MAX17048_ReadCrate(int16_t *c)
{
    if (fails(C_GAUGE)) { *c = MAX17048_CRATE_INVALID; return MAX17048_ERR_I2C; }
    *c = (int16_t)(W->crate_pct_h * 100.0);
    return MAX17048_OK;
}

int32_t SHT45_Init(void) { busy(2); return fails(C_SHT45) ? -1 : SHT45_OK; }
int32_t SHT45_Read(SHT45_Data_t *d)
{
    busy(10);
    /* Self-test of the hang detection: SIM_HANG_DAY=n stalls one read for
     * 60 s (clock stretching without a timeout); the IWDG must catch it. */
    const char *hd = getenv("SIM_HANG_DAY");
    if (hd && !W->hang_done && W->t_ms >= (uint64_t)(atof(hd) * 86400000.0)) { W->hang_done = true; busy(60000); }
    if (fails(C_SHT45)) return -1;
    d->temperature = (int16_t)(scen_air_temp(W->t_ms) * 100.0);
    d->humidity = (uint16_t)(6000 + sim_rand() % 3000U);
    return SHT45_OK;
}
int32_t BMP390_Init(void) { busy(5); return fails(C_BMP390) ? -1 : BMP390_OK; }
int32_t BMP390_Read(BMP390_Data_t *d)
{
    busy(40);
    if (fails(C_BMP390)) return -1;
    d->pressure_hPa = (uint16_t)(10130 + (int)(sim_rand() % 300U) - 150);
    d->temperature = (int16_t)(scen_air_temp(W->t_ms) * 100.0);
    return BMP390_OK;
}
int32_t LTR390_Init(void) { busy(2); return fails(C_LTR390) ? -1 : LTR390_OK; }
int32_t LTR390_ReadUV(LTR390_Data_t *d)
{
    busy(110);
    if (fails(C_LTR390)) return -1;
    d->uvi_x100 = (uint16_t)(sim_irradiance() * 0.8);
    return LTR390_OK;
}

/* SCD41: two power-cycled single shots, the second one is the reading. */
int32_t SCD41_Init(void) { busy(30); return fails(C_SCD41) ? -1 : SCD41_STATUS_OK; }
int32_t SCD41_Sleep(void) { busy(1); W->scd_phase = 0; return fails(C_SCD41) ? -1 : SCD41_STATUS_OK; }
int32_t SCD41_StartCo2SingleShot(void)
{
    busy(1);
    if (fails(C_SCD41)) return -1;
    W->scd_phase = 1; W->scd_shot_ms = W->t_ms; W->scd_busy_until_ms = W->t_ms + 5000U; W->scd_shots++;
    return SCD41_STATUS_OK;
}
int32_t SCD41_DiscardAndRestartCo2SingleShot(void)
{
    busy(1);
    if (fails(C_SCD41)) return -1;
    W->scd_phase = 2; W->scd_shot_ms = W->t_ms; W->scd_busy_until_ms = W->t_ms + 5000U; W->scd_shots++;
    return SCD41_STATUS_OK;
}
int32_t SCD41_ReadCo2SingleShot(uint16_t *co2, int16_t *t, uint16_t *rh)
{
    (void)t; (void)rh;
    busy(2);
    if (fails(C_SCD41)) return -1;
    if (W->scd_phase != 2 || W->t_ms - W->scd_shot_ms < 5000U) { W->scd_unready_reads++; return -1; }
    W->scd_phase = 0;
    *co2 = (uint16_t)(420U + sim_rand() % 80U);
    return SCD41_STATUS_OK;
}
int32_t SCD41_ReadRhtSingleShot(int16_t *t, uint16_t *rh) { (void)t; (void)rh; return -1; }

/* +5 V rail (TPS63900, EN5V with 1 MOhm pull-down): it feeds only the SPS30.
 * Powering it up leaves the SPS30 in Idle; cutting it stops the fan. */
void PowerRail_Init(void) { PowerRail_5V_Activate(); }
void PowerRail_3V3Sw_Activate(void) { }
void PowerRail_3V3Sw_Deactivate(void) { }
void PowerRail_5V_Activate(void)
{
    if (!W->rail5v_off) return;
    W->rail5v_off = false;
    W->sps_measuring = false; W->sps_cleaning = false; W->sps_asleep = false;
}
void PowerRail_5V_Deactivate(void)
{
    if (!W->rail5v_off) W->rail5v_cuts++;
    W->rail5v_off = true;
    W->sps_measuring = false; W->sps_cleaning = false; W->sps_asleep = false;
}
bool PowerRail_IsOn(power_rail_t rail) { return rail == POWER_RAIL_5V && !W->rail5v_off; }

/* SPS30: Sleep only from Idle, Start only when awake, data while measuring.
 * Unpowered or asleep it does not answer: in Sleep-Mode the I2C interface is
 * off (datasheet 6.3.6), only the wake-up sequence brings it back. */
static bool sps_silent(void) { return W->rail5v_off || W->sps_asleep || fails(C_SPS30); }
int32_t SPS30_Init(void)
{
    busy(30);
    if (W->rail5v_off || fails(C_SPS30)) return SPS30_STATUS_ERROR;
    W->sps_measuring = false; W->sps_cleaning = false; W->sps_asleep = true;
    return SPS30_STATUS_OK;
}
int32_t SPS30_AcquireBus(void) { return SPS30_STATUS_OK; }
int32_t SPS30_ReleaseBus(void) { return SPS30_STATUS_OK; }
int32_t SPS30_WakeUp(void)
{
    busy(SPS30_WAKEUP_DELAY_MS);
    if (W->rail5v_off || fails(C_SPS30)) return SPS30_STATUS_ERROR;
    W->sps_asleep = false;
    return SPS30_STATUS_OK;
}
int32_t SPS30_StartMeasurement(void)
{
    busy(SPS30_START_MEASUREMENT_DELAY_MS);
    if (sps_silent()) return SPS30_STATUS_ERROR;
    if (!W->sps_measuring) { W->sps_measuring = true; W->sps_since_ms = W->t_ms; W->sps_starts++; }
    return SPS30_STATUS_OK;
}
int32_t SPS30_ReadMeasurement(SPS30_Data_t *d)
{
    busy(5);
    if (sps_silent()) return SPS30_STATUS_ERROR;
    memset(d, 0, sizeof *d);
    if (!W->sps_measuring) { W->sps_idle_reads++; return SPS30_STATUS_OK; }  /* CRC-valid zeroes */
    if (W->t_ms - W->sps_since_ms < 10000U) W->sps_short_reads++;
    d->mc_2_5 = (uint16_t)(30U + sim_rand() % 300U);
    d->mc_1_0 = d->mc_2_5 / 2U; d->mc_4_0 = d->mc_2_5 + 5U; d->mc_10_0 = d->mc_2_5 + 10U;
    d->typ_size = 600U;
    return SPS30_STATUS_OK;
}
int32_t SPS30_StopMeasurement(void)
{
    busy(1);
    if (sps_silent()) return SPS30_STATUS_ERROR;
    W->sps_measuring = false; W->sps_cleaning = false;
    return SPS30_STATUS_OK;
}
int32_t SPS30_SetFanAutoCleaningInterval(uint32_t s) { (void)s; return SPS30_STATUS_OK; }
int32_t SPS30_StartFanCleaning(void)
{
    busy(1);
    if (sps_silent() || !W->sps_measuring) return SPS30_STATUS_ERROR;
    W->sps_cleaning = true;
    return SPS30_STATUS_OK;
}
int32_t SPS30_Sleep(void)
{
    busy(1);
    if (sps_silent()) return SPS30_STATUS_ERROR;
    if (W->sps_measuring) { W->sps_sleep_while_meas++; return SPS30_STATUS_ERROR; }
    W->sps_asleep = true;
    return SPS30_STATUS_OK;
}

int32_t INA226_Init(void) { busy(2); if (fails(C_INA226)) return INA226_ERR_I2C; W->ina_shutdown = true; return INA226_OK; }
int32_t INA226_Shutdown(void) { if (fails(C_INA226)) return INA226_ERR_I2C; W->ina_shutdown = true; return INA226_OK; }
uint32_t INA226_LastI2cError(void) { return last_i2c_error; }
int32_t INA226_Measure(INA226_Data_t *d)
{
    busy(36);
    if (fails(C_INA226)) return INA226_ERR_I2C;
    double i = charge_ma();
    double g = sim_irradiance();
    d->bus_mv = (uint16_t)(g > 1 ? (i > 0 ? sim_ocv_mv(W->soc) + 250.0 : 4800.0 + 0.8 * g) : 0.0);
    d->current_01ma = (uint16_t)(i * 10.0);
    return INA226_OK;
}
bool SYS_ReadSolarMv(uint16_t *mv)
{
    if (fails(C_ADC)) return false;
    double g = sim_irradiance();
    *mv = (uint16_t)(g > 1 ? 4800.0 + 0.8 * g : 0.0);
    return true;
}
bool SYS_ReadBoardTemperature(int16_t *t)
{
    comp_state_t s = scen_component(C_TEMP, W->t_ms);
    if (s.mode == CS_GONE) return false;
    double v = sim_box_temp() + 1.5;
    if (s.mode == CS_FLAKY && (int)(sim_rand() % 100U) < s.pct) v = (sim_rand() & 1U) ? 127.0 : -60.0;
    *t = (int16_t)(v * 100.0);
    return true;
}

void Led_Flash(led_t led, uint8_t count, uint16_t on_ms, uint16_t off_ms) { (void)led; (void)count; (void)on_ms; (void)off_ms; W->led_flashes++; }
void Led_Off(led_t led) { (void)led; }
void BQ25185_ChargeDisable(void) { W->ce_high_fw = true; }
void BQ25185_ChargeEnable(void) { W->ce_high_fw = false; }

/* --------------------------------------------------------------- flash */
static void flash_op(int page, bool erase)
{
    W->flash_ops++;
    if (W->cut_next_ms && W->t_ms >= W->cut_next_ms && sim_rand() % 4U == 0U)
    {
        W->cut_at_op = W->flash_ops;
        W->cut_next_ms += 4 * 86400000ULL + 43200000ULL;
    }
    if (W->cut_at_op != 0U && W->flash_ops == W->cut_at_op)
    {
        /* Supply lost mid-operation: the page reads back with ECC errors. */
        W->torn[page] = true;
        W->power_cuts_done++;
        W->cut_at_op = 0U;
        sim_note("power cut during flash %s of page %d (op %u)", erase ? "erase" : "program", page, W->flash_ops);
        sim_exit(EXIT_POWERCUT);
    }
}
static bool page_read(int page, uint32_t off, void *data, uint32_t size)
{
    if (W->torn[page]) return false;
    memcpy(data, &W->flash[page][off], size);
    return true;
}
static bool erase_page(int page)
{
    flash_op(page, true);
    busy(22);
    memset(W->flash[page], 0xFF, sizeof W->flash[page]);
    W->torn[page] = false;
    W->page_erases[page]++;
    uint32_t day = (uint32_t)(W->t_ms / 86400000U);
    if (day < SIM_MAX_DAYS) W->erases_per_day[day]++;
    return true;
}
static bool program(int page, uint32_t off, const void *data, uint32_t size)
{
    if ((off & 7U) || (size & 7U)) return false;
    const uint8_t *src = data;
    for (uint32_t i = 0; i < size; i += 8U)
    {
        flash_op(page, false);
        if (W->program_fail_pct && W->t_ms >= W->program_fail_from && W->t_ms < W->program_fail_to &&
            sim_rand() % 100U < W->program_fail_pct)
            return false;
        for (int b = 0; b < 8; ++b)
            if (W->flash[page][off + i + (uint32_t)b] != 0xFFU) return false;   /* PROGERR: not erased */
        memcpy(&W->flash[page][off + i], src + i, 8);
        W->dw_programs++;
    }
    return true;
}
bool NvmPort_Read(uint32_t slot, uint32_t offset, void *data, uint32_t size)
{
    if (slot > 1U || offset > NVM_PAGE_BYTES || size > NVM_PAGE_BYTES - offset) return false;
    return page_read((int)slot, offset, data, size);
}
bool NvmPort_CanWrite(void)
{
    MAX17048_Data_t b;
    return MAX17048_Read(&b) == MAX17048_OK && b.voltage_mv >= POWER_FLASH_WRITE_MIN_MV;
}
bool NvmPort_Erase(uint32_t slot)
{
    if (slot > 1U || !NvmPort_CanWrite()) return false;
    return erase_page((int)slot);
}
bool NvmPort_Program(uint32_t slot, uint32_t offset, const void *data, uint32_t size)
{
    if (slot > 1U || offset > NVM_PAGE_BYTES || size > NVM_PAGE_BYTES - offset) return false;
    return program((int)slot, offset, data, size);
}
bool NvmPort_LoadLegacy(void *data)
{
    memset(data, 0xFF, NVM_PAYLOAD_BYTES);
    return page_read(2, 0, data, NVM_CONTEXT_BYTES) && page_read(3, 0, (uint8_t *)data + NVM_CONFIG_OFFSET, 8U);
}
bool NvmPort_WasMigrated(void)
{
    uint64_t marker;
    return !page_read(2, 0x7F8U, &marker, 8U) || marker != UINT64_MAX;
}
bool NvmPort_MarkMigrated(void)
{
    if (NvmPort_WasMigrated()) return true;
    uint64_t marker = UINT64_C(0x484E4D4947524154);
    if (program(2, 0x7F8U, &marker, 8U)) return NvmPort_WasMigrated();
    if (!NvmPort_CanWrite()) return false;
    if (!erase_page(2)) return false;
    return program(2, 0x7F8U, &marker, 8U) && NvmPort_WasMigrated();
}
bool NvmPort_HandleEcc(void) { return false; }
