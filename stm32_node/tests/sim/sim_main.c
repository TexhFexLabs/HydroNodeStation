/* Long-run simulation: scenarios, boot loop, network side and checks.
 *
 *   sim <scenario> <years> <seed>
 *
 * Prints a summary and a "RESULT ok|fail" line. Every finding names the
 * virtual day it happened on. */
#include "sim_world.h"
#include "fault_codes.h"
#include "power_policy.h"
#include "device_settings.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

void sim_firmware_main(bool install) __attribute__((noreturn));
void sim_child_start(void);
void sim_parent_advance(uint64_t to);
uint32_t sim_toa_ms(uint8_t dr, uint32_t phy_len);
uint32_t sim_fw_interval(void);
uint16_t sim_fw_revision(void);
uint16_t sim_fw_interval_setting(void);

#define DAY 86400000ULL
#define HOUR 3600000ULL

enum { S_NORMAL, S_DARK, S_DARK_NOOPT, S_SENSORS, S_RADIO, S_NVM, S_DOWNLINKS, S_COLD, S_LONGRUN, S_NOGW, S_LOCKOUT, S_N };
static const char *const names[S_N] = { "normal", "dark", "dark-noopt", "sensors", "radio", "nvm", "downlinks", "cold", "longrun", "no-gateway", "lockout" };
static int S;
static double day_clear[SIM_MAX_DAYS], day_temp[SIM_MAX_DAYS];

static double day_of(uint64_t t) { return (double)t / DAY; }
static uint32_t dayi(uint64_t t) { uint32_t d = (uint32_t)(t / DAY); return d < SIM_MAX_DAYS ? d : SIM_MAX_DAYS - 1U; }
static double doy(uint64_t t) { return fmod(day_of(t) + W->start_doy, 365.0); }
static bool between(uint64_t t, double d0, double d1) { double d = day_of(t); return d >= d0 && d < d1; }

/* ------------------------------------------------------------ weather */
static void make_weather(void)
{
    /* Markov chain of day types; grey spells are longer and more likely in
     * November to February. A slow random walk for the temperature anomaly. */
    int state = 0;
    double anomaly = 0;
    for (uint32_t d = 0; d < SIM_MAX_DAYS; ++d)
    {
        double y = fmod(d + W->start_doy, 365.0);
        bool winter = y < 60 || y > 305;
        double stay = winter ? 0.80 : 0.55;
        if (sim_uniform() > stay)
        {
            double r = sim_uniform();
            state = r < (winter ? 0.15 : 0.45) ? 0 : r < (winter ? 0.45 : 0.80) ? 1 : 2;
        }
        double base = state == 0 ? 0.85 : state == 1 ? 0.45 : 0.10;
        day_clear[d] = base * (0.85 + 0.3 * sim_uniform());
        anomaly = anomaly * 0.85 + (sim_uniform() - 0.5) * 3.0;
        day_temp[d] = anomaly;
    }
    if (S == S_COLD)
        for (uint32_t d = 0; d < SIM_MAX_DAYS; ++d) day_temp[d] -= 6.0;
}

double scen_clearness(uint64_t t)
{
    if ((S == S_DARK || S == S_DARK_NOOPT) && between(t, 20, 75)) return 0.01;   /* snow on the panel */
    if (S == S_LOCKOUT && between(t, 7, 40)) return 0.01;   /* covered panel: only resume could free the station */
    double c = day_clear[dayi(t)];
    uint32_t h = (uint32_t)(t / HOUR);
    double wobble = 0.75 + 0.25 * (double)((h * 2654435761U) >> 28) / 15.0;
    return c * wobble;
}

double scen_air_temp(uint64_t t)
{
    double y = doy(t);
    double hour = fmod(day_of(t), 1.0) * 24.0;
    double mean = 9.5 - 10.5 * cos(2.0 * M_PI * (y - 15.0) / 365.0);
    double clear = day_clear[dayi(t)];
    double diurnal = (2.0 + 6.0 * clear) * -cos(2.0 * M_PI * (hour - 3.0) / 24.0);
    return mean + diurnal + day_temp[dayi(t)];
}

bool scen_gateway_up(uint64_t t)
{
    if (S == S_RADIO)
    {
        if (between(t, 0, 2)) return false;          /* no gateway at the first boot */
        if (between(t, 5, 6.5)) return false;        /* 1.5 days */
        if (between(t, 30, 35)) return false;        /* 5 days: link check rejoin */
        if (between(t, 300, 330)) return false;      /* a month */
    }
    if (S == S_LONGRUN && between(t, 400, 404)) return false;
    if (S == S_NOGW) return false;                   /* installed where no gateway hears it */
    return true;
}

uint8_t scen_uplink_dr(uint64_t t)
{
    if (S == S_RADIO && between(t, 250, 280)) return 0;   /* SF12 */
    if (S == S_COLD) return 2;
    return between(t, 0, 1e9) && ((t / DAY) % 7U == 3U) ? 3 : 5;
}

int scen_modem_mode(uint64_t t)
{
    if (S != S_RADIO) return 0;
    if (between(t, 100, 102)) return 1;        /* every request BUSY / NO_TIME */
    if (between(t, 120, 121)) return 2;        /* TXDONE not sent */
    if (between(t, 150, 150.05)) return 4;     /* requests rejected */
    if (between(t, 200, 206)) return 3;        /* server lost the session, joins work */
    return 0;
}

comp_state_t scen_component(int c, uint64_t t)
{
    comp_state_t ok = {CS_OK, 0};
    if (S == S_SENSORS)
    {
        switch (c)
        {
            case C_GAUGE:
                if (between(t, 10, 20)) return (comp_state_t){CS_FLAKY, 30};
                /* 20-second bus disturbances every 6 hours */
                if (between(t, 170, 180) && (t % (6 * HOUR)) < 20000U) return (comp_state_t){CS_GONE, 0};
                if (between(t, 40, 45)) return (comp_state_t){CS_GONE, 0};
                if (between(t, 160, 160.2)) return (comp_state_t){CS_GONE, 0};
                break;
            case C_INA226: return (comp_state_t){CS_GONE, 0};
            case C_SPS30:
                if (between(t, 60, 90)) return (comp_state_t){CS_GONE, 0};
                if (between(t, 120, 130)) return (comp_state_t){CS_FLAKY, 40};
                break;
            case C_SCD41:
                if (between(t, 100, 150)) return (comp_state_t){CS_FLAKY, 20};
                if (between(t, 200, 260)) return (comp_state_t){CS_GONE, 0};
                break;
            case C_SHT45: if (between(t, 210, 211)) return (comp_state_t){CS_GONE, 0}; break;
            case C_BMP390: if (between(t, 220, 240)) return (comp_state_t){CS_FLAKY, 5}; break;
            case C_LTR390: if (between(t, 0, 3)) return (comp_state_t){CS_GONE, 0}; break;
            case C_TEMP: return (comp_state_t){CS_FLAKY, 2};
            case C_ADC: if (between(t, 280, 300)) return (comp_state_t){CS_GONE, 0}; break;
            default: break;
        }
    }
    return ok;
}

uint32_t scen_pulse_rate_mhz(int ch, uint64_t t)
{
    /* Rain bucket: rain on grey days. Anemometer: 0.3 Hz average, windy days 2 Hz. */
    double c = day_clear[dayi(t)];
    if (ch == 0) return c < 0.2 ? 15U : 0U;
    return (dayi(t) % 5U == 0U) ? 2000U : 300U;
}

double scen_base_ma(void) { return 1.05; }

/* --------------------------------------------------------- downlinks */
static void add_dl(double day, const char *hex, int expect)
{
    if (W->dl_n >= SIM_DL_N) return;
    dl_t *d = &W->dl[W->dl_n++];
    memset(d, 0, sizeof *d);
    d->at_ms = (uint64_t)(day * DAY);
    d->len = (uint8_t)(strlen(hex) / 2);
    for (uint8_t i = 0; i < d->len; ++i) { unsigned v; sscanf(hex + 2 * i, "%2x", &v); d->b[i] = (uint8_t)v; }
    d->expect = (int8_t)expect;
}

static void setup(uint64_t seed, double years)
{
    memset(W, 0, sizeof *W);
    snprintf(W->scenario, sizeof W->scenario, "%s", names[S]);
    W->seed = seed;
    W->rng = seed * 0x9E3779B97F4A7C15ULL + 1;
    W->end_ms = (uint64_t)(years * 365.0 * DAY);
    W->start_doy = (S == S_DARK || S == S_DARK_NOOPT) ? 305 : S == S_COLD ? 330 : 182;
    /* First RTC wrap 30 min into the run, then every 48.5 days. */
    W->rtc_tick0 = 0xFFFFFFFFU - 1800U * 1024U;
    W->iwdg_stdby_ok = S != S_DARK_NOOPT;
    W->install_first_boot = S == S_NORMAL;
    W->cap_mah = 1050.0;
    W->soc = (S == S_DARK || S == S_DARK_NOOPT) ? 0.55 : S == S_LOCKOUT ? 0.60 : 0.80;
    W->gauge_vcell_mv = sim_ocv_mv(W->soc);
    W->gauge_next_ms = 45000U;
    W->v_idle_min = W->v_term_min = 99999;
    W->temp_min = 999; W->temp_max = -999;
    W->powered = true;
    memset(W->flash, 0xFF, sizeof W->flash);
    W->sps_asleep = true;
    make_weather();

    if (S == S_NORMAL || S == S_LONGRUN)
    {
        for (double d = 33; d < years * 365; d += 30) add_dl(d, "12", 0);
        add_dl(100, "140702580D7A0CB20C1C0DDE1E0F", 0);      /* 600 s, tiers 30/15 */
        add_dl(130, "1400B4", -1);                         /* wrong length */
        add_dl(131, "1000B4", 0);                          /* back to 180 s */
        add_dl(200, "11", -1);                             /* fan cleaning, depends on mode */
    }
    if (S == S_NVM)
    {
        /* A settings write every day for 60 days, alternating values. */
        for (int d = 5; d < 65; ++d) add_dl(d, (d & 1) ? "1000B4" : "1000F0", -1);
        W->program_fail_pct = 20; W->program_fail_from = 50 * DAY; W->program_fail_to = 60 * DAY;
        W->cut_next_ms = 5 * DAY + 3 * HOUR;   /* then every 4.5 days: supply lost inside a flash write */
    }
    if (S == S_LOCKOUT)
    {
        /* Save 4200, recovery 4100, standby 4050, resume 4200 mV: above the
         * LiPo range of the backend (4100 per cell), refused. */
        add_dl(5, "140C00B4106810040FD210680000", 1);
        /* Valid but a trap: save 4100, recovery 4000, standby 3950, resume
         * 4100 mV. With a covered panel the cell never reaches resume; the
         * station must fall back to the factory thresholds on its own. */
        add_dl(7, "140D00B410040FA00F6E10040000", 0);
        /* The backend tries to undo it late, so the station has to get out
         * on its own first (an earlier undo reaches a station still in SAVE). */
        add_dl(20, "140E00B40DAC0CE40C800E100000", -1);
    }
    if (S == S_DOWNLINKS)
    {
        const struct { double d; const char *h; int e; } list[] = {
            {2, "140702580D7A0CB20C1C0DDE", 0},          /* 12 bytes: tiers kept */
            {3, "140802580D7A0CB20C1C0DDE1E0F", 0},      /* 14 bytes */
            {4, "140002580D7A0CB20C1C0DDE", 1},          /* revision 0 */
            {5, "140902580D7A0CB20CB20DDE", 1},          /* standby = recovery */
            {6, "140A00140D7A0CB20C1C0DDE", 1},          /* interval 20 s */
            {7, "140B02580D7A0CB20C1C0DDE5105", 1},      /* save tier 81 %: out of range */
            {8, "1400", 1}, {9, "10", 1}, {10, "100014", 1}, {11, "10FFFF", 1},
            {12, "99", 4}, {13, "12", 0}, {14, "11", -1}, {15, "1000B4", 0},
            /* save 4150 mV: above the backend's LiPo limit, refused (2.2.2);
             * save 4100 mV is the highest valid value. A cell charged to
             * 4.15 V stays above it, so the fan cleaning depends on the mode. */
            {20, "140C00B410360E740E100F3C0000", 1},
            {20.2, "140C00B410040E740E100F3C0000", 0},
            {20.3, "12", 0}, {20.4, "11", -1}, {20.5, "1000B4", 0},
            {21, "140D00B40DAC0CE40C800E100000", -1},    /* defaults again, tiers off */
            {40, "140E00B40DAC0CE40C800E101E0F", -1},
            {41, "FF", -1},
        };
        for (size_t i = 0; i < sizeof list / sizeof list[0]; ++i) add_dl(list[i].d, list[i].h, list[i].e);
    }
}

/* ------------------------------------------------------- network side */
static uint8_t open_state[0x400];
static uint32_t status_skip;

static void fault_entry(uint16_t code, uint16_t detail, uint64_t t)
{
    if (W->flog_n < SIM_FLOG_N) W->flog[W->flog_n++] = (flog_t){t, code, detail};
    else W->flog_dropped++;
    uint8_t cat = (uint8_t)((code >> 8) & 0x7FU);
    uint16_t key = code & 0x3FFU;
    if (code == FAULT_CODE(FAULT_CAT_SYSTEM, FAULT_SYS_BOOT)) { memset(open_state, 0, sizeof open_state); status_skip = 0; return; }
    if (code == FAULT_CODE(FAULT_CAT_SYSTEM, FAULT_SYS_STATUS)) { status_skip = detail; return; }
    if (code == FAULT_CODE(FAULT_CAT_SYSTEM, FAULT_SYS_OVERFLOW)) { sim_note("fault queue overflow, %u entries dropped", detail); return; }
    if (cat < 1 || cat > 3) return;
    if (status_skip && !(code & FAULT_RESOLVED))
    {
        status_skip--;
        if (!open_state[key]) sim_problem("status report names 0x%04X that was never reported open", code);
        return;
    }
    if (code & FAULT_RESOLVED)
    {
        if (!open_state[key]) sim_problem("0x%04X reported resolved but was not open", code);
        open_state[key] = 0;
    }
    else
    {
        if (open_state[key]) sim_problem("0x%04X reported open twice without a resolve or boot in between", code);
        open_state[key] = 1;
    }
}

static uint16_t be16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

void sim_network_uplink(uint8_t port, const uint8_t *b, uint8_t len, uint64_t t)
{
    W->ul_port[port]++;
    if (port == 99)
    {
        for (uint8_t i = 0; i + 4U <= len; i += 4U) fault_entry(be16(b + i), be16(b + i + 2), t);
        return;
    }
    if (port == 6)
    {
        if (len == SETTINGS_REPORT_LEN) memcpy(W->last_settings, b, len);
        else sim_problem("settings report with %u bytes", len);
        W->last_settings_ms = t;
        W->settings_reports++;
        return;
    }
    if (port < 2 || port > 4) { sim_problem("uplink on unexpected port %u", port); return; }
    static const uint8_t want[5] = {0, 0, 30, 32, 50};
    if (len != want[port]) sim_problem("port %u frame with %u bytes, want %u", port, len, want[port]);
    int mode = sim_fw_mode();
    W->reg_ul_mode[mode == 4 ? 3 : mode]++;
    W->ul_per_day[dayi(t)]++;
    /* Values missing although the part worked all round long. */
    uint64_t t0 = t > 60000U ? t - 60000U : 0;
    bool rht_ok = scen_component(C_SHT45, t0).mode == CS_OK && scen_component(C_SHT45, t).mode == CS_OK;
    if (rht_ok && be16(b) == 0x8000U) { W->missing_values++; sim_problem("temperature missing on port %u with a working SHT45", port); }
    bool uv_ok = scen_component(C_LTR390, t).mode == CS_OK;
    if (uv_ok && be16(b + 8) == 0xFFFFU && mode != POWER_MINIMAL && !sim_fw_installing())
    { W->missing_values++; sim_problem("UV missing on port %u in mode %d with a working LTR390", port, mode); }
    /* Like the SHT45: the part must have worked over the whole round, a part
     * that fails between pre-measurement and read is rightly missing. */
    if (port >= 3 && scen_component(C_SCD41, t0).mode == CS_OK && scen_component(C_SCD41, t).mode == CS_OK &&
        be16(b + 10) == 0xFFFFU)
    { W->missing_values++; sim_problem("CO2 missing on port %u with a working SCD41", port); }
    if (port == 4 && scen_component(C_SPS30, t0).mode == CS_OK && scen_component(C_SPS30, t).mode == CS_OK &&
        be16(b + 14) == 0xFFFFU)
    { W->missing_values++; sim_problem("PM missing on port 4 with a working SPS30"); }
    if (be16(b + 6) == 0xFFFFU && scen_component(C_GAUGE, t).mode == CS_OK) W->battery_missing++;
    const uint8_t *blk = b + len - 20;
    for (int ch = 0; ch < 2; ++ch)
    {
        uint16_t n = be16(blk + 16 + 2 * ch);
        if (n == 0xFFFFU) sim_problem("contact counter %d reported as off", ch + 1);
        else W->pulses_out[ch] += n;
        if (n == 0xFFFEU) W->pulse_saturated++;
    }
    /* Uplink raster: the gap to the previous regular uplink, when nothing
     * outside the firmware explains a longer one. */
    uint32_t iv = sim_fw_interval();
    if (W->last_reg_ul_ms && W->last_reg_boot == W->boots && !W->disturbed)
    {
        uint64_t gap = t - W->last_reg_ul_ms;
        uint32_t allowed = (iv > W->last_reg_iv ? iv : W->last_reg_iv);
        /* Duty cycle of the slowest data rate inside the gap: a frame queued
         * at SF12 just before the rate went up still blocked the band. */
        uint8_t dr = scen_uplink_dr(t);
        for (uint64_t x = W->last_reg_ul_ms; x < t; x += 60000U) { uint8_t r = scen_uplink_dr(x); if (r < dr) dr = r; }
        uint64_t slack = 60000U + 100ULL * sim_toa_ms(dr, 63U) * 3U;
        bool gw = true;
        for (uint64_t x = W->last_reg_ul_ms; x < t; x += 600000U)
            if (!scen_gateway_up(x) || scen_modem_mode(x) != 0) gw = false;
        if (gw && gap > allowed * 1000ULL + slack)
        {
            W->late_rounds++;
            sim_problem("regular uplink %.0f s after the previous one, interval %u s (mode %d)", gap / 1000.0, allowed, mode);
        }
        if (gap > W->max_gap_ms) { W->max_gap_ms = gap; W->max_gap_at_ms = t; }
    }
    W->last_reg_ul_ms = t;
    W->last_reg_iv = iv;
    W->last_reg_boot = W->boots;
    W->disturbed = false;
}

/* ------------------------------------------------------------- checks */
static int failures;
static void fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void fail(const char *fmt, ...)
{
    va_list ap; va_start(ap, fmt);
    char line[200]; vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    sim_problem("%s", line);
    failures++;
}

static int find_entry(uint16_t code, uint64_t after, uint64_t before, uint16_t *detail)
{
    for (uint32_t i = 0; i < W->flog_n; ++i)
        if (W->flog[i].code == code && W->flog[i].t_ms >= after && W->flog[i].t_ms < before)
        { if (detail) *detail = W->flog[i].detail; return (int)i; }
    return -1;
}

static void analyse(double years)
{
    /* Downlink acknowledgements. */
    for (uint32_t i = 0; i < W->dl_n; ++i)
    {
        dl_t *d = &W->dl[i];
        if (!d->delivered) { if (d->at_ms + 2 * DAY < W->end_ms) sim_note("downlink %02X of day %.1f never delivered", d->b[0], d->at_ms / (double)DAY); continue; }
        if (d->b[0] == 0xFF) continue;
        bool reset_after = false;   /* the acknowledgement dies with a reset in the same round */
        for (uint32_t k = 0; k < W->reset_n && k < SIM_RESET_N; ++k)
            if (W->reset_ms[k] >= d->done_ms && W->reset_ms[k] < d->done_ms + 600000U) reset_after = true;
        if (reset_after) continue;
        uint16_t r;
        if (find_entry(FAULT_CODE(FAULT_CAT_COMMAND, d->b[0]), d->done_ms, d->done_ms + 2 * DAY, &r) < 0)
            fail("no acknowledgement 0x06%02X for the downlink of day %.1f", d->b[0], d->done_ms / (double)DAY);
        else if (d->expect >= 0 && r != d->expect)
            fail("downlink %02X (%u bytes, day %.1f) answered %u, expected %d", d->b[0], d->len, d->done_ms / (double)DAY, r, d->expect);
    }
    /* Mode flapping: more than 6 changes on one day. */
    uint32_t per_day[SIM_MAX_DAYS] = {0};
    for (uint32_t i = 0; i < W->mlog_n; ++i) per_day[dayi(W->mlog[i].t_ms)]++;
    for (uint32_t d = 0; d < SIM_MAX_DAYS; ++d)
        if (per_day[d] > 6) fail("%u mode changes on day %u", per_day[d], d);
    /* Down-steps caused by a single loaded reading: idle voltage and charge
     * both well above what the step needs. */
    for (uint32_t i = 0; i < W->mlog_n; ++i)
    {
        mlog_t *m = &W->mlog[i];
        /* Steps after unreadable gauge values are the documented 3-invalid rule, counted apart. */
        /* Unknown voltage may lower the plan, never leave the network. */
        if (scen_component(C_GAUGE, m->t_ms).mode != CS_OK) { if (m->to == POWER_RECOVERY) W->invalid_steps++; continue; }
        if (S == S_DOWNLINKS || S == S_LOCKOUT) continue;   /* thresholds moved by downlink */
        if (m->to == POWER_SAVE && m->from == POWER_NORMAL && m->idle_mv > POWER_DEFAULT_SAVE_MV + 60 && m->soc_x100 > 3500)
            W->false_steps++;
        if (m->to == POWER_RECOVERY && m->idle_mv > POWER_DEFAULT_RECOVERY_MV + 60 && S != S_DOWNLINKS)
            W->false_steps++;
    }
    if (W->false_steps) fail("%u mode steps down with idle voltage and charge well above the threshold", W->false_steps);
    if (W->invalid_steps)
        fail("%u steps into RECOVERY while the gauge failed (voltage unknown, not low): radio off, rejoin", W->invalid_steps);
    /* A dead gauge is no reason to stop sending: days with the gauge gone
     * all day long and a gateway must still carry regular uplinks, and the
     * backend must learn about the gauge. */
    bool was_gone = false;
    for (uint32_t d = 1; d + 1 < (uint32_t)(W->end_ms / DAY) && d < SIM_MAX_DAYS; ++d)
    {
        bool gone = true, first;
        for (uint64_t x = d * DAY; x < (d + 1) * DAY; x += HOUR)
            if (scen_component(C_GAUGE, x).mode != CS_GONE || !scen_gateway_up(x) || scen_modem_mode(x) != 0) gone = false;
        first = gone && !was_gone;
        was_gone = gone;
        if (gone && W->ul_per_day[d] == 0) { fail("no regular uplink on day %u while only the gauge was gone", d); break; }
        if (first && find_entry(FAULT_CODE(FAULT_CAT_READ_ERROR, FAULT_COMP_MAX17048), d * DAY - DAY, (d + 2) * DAY, NULL) < 0 &&
            find_entry(FAULT_CODE(FAULT_CAT_NOT_FOUND, FAULT_COMP_MAX17048), d * DAY - DAY, (d + 2) * DAY, NULL) < 0 &&
            find_entry(FAULT_CODE(FAULT_CAT_SUPPLY, FAULT_SUPPLY_INVALID), d * DAY - DAY, (d + 2) * DAY, NULL) < 0)
        { fail("gauge gone on day %u but the backend got no 0x0106/0x0206/0x0323", d); break; }
    }
    /* Contact counters. */
    for (int ch = 0; ch < 2; ++ch)
    {
        uint64_t in = W->pulses_in[ch] - W->pulses_lost_off[ch];
        double lost = in ? 1.0 - (double)W->pulses_out[ch] / (double)in : 0.0;
        W->pulse_loss[ch] = lost;
        if (W->pulses_out[ch] > in) fail("counter %d reported %llu pulses, only %llu happened", ch + 1,
                                         (unsigned long long)W->pulses_out[ch], (unsigned long long)in);
    }
    if (W->sps_idle_reads) fail("%u SPS30 reads while it was not measuring (CRC-valid zeroes)", W->sps_idle_reads);
    if (W->sps_sleep_while_meas) sim_note("%u SPS30 Sleep commands while measuring (refused by the sensor)", W->sps_sleep_while_meas);
    if (W->scd_unready_reads) sim_note("%u SCD41 reads without a finished useful shot", W->scd_unready_reads);
    if (W->devnonce_reuse) fail("DevNonce reused %u times", W->devnonce_reuse);
    /* Join rate: LBM's own duty cycle restarts with every leave; a station
     * without gateway must not burn DevNonces (16 bit) and flash for it. */
    for (uint32_t d = 1; d < SIM_MAX_DAYS && d < (uint32_t)(W->end_ms / DAY); ++d)
        if (W->joins_per_day[d] > 48U) { fail("%u join requests on day %u (more than 48)", W->joins_per_day[d], d); break; }
    if (S == S_NOGW && W->join_requests)
    {
        double per_year = W->join_requests / years;
        if (per_year * 10.0 > 65535.0) fail("%.0f join requests per year: the 16-bit DevNonce lasts %.1f years", per_year, 65535.0 / per_year);
    }
    /* LBM keeps one pending uplink: a replaced one was counted as sent
     * (block, fault entries, settings report) but never left. */
    if (W->ul_replaced) fail("%u pending uplinks replaced in the modem before they were sent", W->ul_replaced);
    /* Restart rate: a station that resets more than 4 times a day, outside an
     * injected modem rejection, is in a reset loop. */
    uint32_t resets[SIM_MAX_DAYS] = {0};
    for (uint32_t i = 0; i < W->reset_n && i < SIM_RESET_N; ++i)
        if (scen_modem_mode(W->reset_ms[i]) != 4) resets[dayi(W->reset_ms[i])]++;
    for (uint32_t d = 0; d < SIM_MAX_DAYS; ++d) if (resets[d] > 4) fail("%u restarts on day %u", resets[d], d);
    /* Only when the weather of this seed took the cell down that far: a
     * sunny draw (seed 11 "cold" never goes below 3625 mV) has nothing to show. */
    if ((S == S_DARK || S == S_COLD) && W->v_idle_min >= POWER_DEFAULT_STANDBY_MV)
        sim_note("Standby not checked: idle battery never below %u mV (lowest %.0f mV)",
             POWER_DEFAULT_STANDBY_MV, W->v_idle_min);
    else if (S == S_DARK || S == S_COLD)
    {
        if (!W->standby_entries) fail("never reached Standby");
        if (find_entry(FAULT_CODE(FAULT_CAT_SYSTEM, FAULT_SYS_BOOT), 0, W->end_ms, NULL) < 0) fail("no boot entry");
        bool r8 = false;
        for (uint32_t i = 0; i < W->flog_n; ++i)
            if (W->flog[i].code == FAULT_CODE(FAULT_CAT_SYSTEM, FAULT_SYS_BOOT) && (W->flog[i].detail >> 8) == 8) r8 = true;
        if (!r8) fail("the boot after Standby never reported reason 8");
    }
    if (S == S_DARK || S == S_DARK_NOOPT || S == S_COLD || S == S_SENSORS || S == S_RADIO || S == S_LOCKOUT)
        if (W->last_reg_ul_ms + 3 * DAY < W->end_ms && scen_gateway_up(W->end_ms - HOUR))
            fail("no regular uplink in the last %.1f days of the run", (W->end_ms - W->last_reg_ul_ms) / (double)DAY);
    if (S == S_DARK_NOOPT && find_entry(FAULT_CODE(FAULT_CAT_SYSTEM, FAULT_SYS_NO_IWDG_STDBY), 0, W->end_ms, NULL) < 0)
        fail("0x0544 (no Standby possible) never reported");
    if (S == S_RADIO)
    {
        uint16_t days = 0;
        if (find_entry(FAULT_CODE(FAULT_CAT_RADIO, FAULT_RADIO_REJOIN), 33 * DAY, 40 * DAY, &days) < 0)
            fail("no rejoin entry 0x0430 after the 5-day gateway outage");
        else if (days != 3) fail("rejoin entry 0x0430 with %u days, want 3", days);
    }
    /* Flash endurance: 10k cycles per page (STM32WL datasheet). */
    uint32_t pmax = W->page_erases[0] > W->page_erases[1] ? W->page_erases[0] : W->page_erases[1];
    double per_year = pmax / years;
    if (per_year > 1000.0) fail("NVM page erased %.0f times per year: 10k cycles reached after %.1f years", per_year, 10000.0 / per_year);
    /* Silent days: whole day with gateway, healthy parts and a charged cell,
     * but no regular uplink. */
    uint32_t silent = 0, first_silent = 0;
    for (uint32_t d = 1; d + 1 < (uint32_t)(W->end_ms / DAY) && d < SIM_MAX_DAYS; ++d)
    {
        bool clean = true;
        for (uint64_t x = d * DAY; x < (d + 1) * DAY; x += HOUR)
            if (!scen_gateway_up(x) || scen_modem_mode(x) != 0 || scen_component(C_GAUGE, x).mode != CS_OK) clean = false;
        /* Flash that cannot be programmed: no DevNonce can be reserved, and a
         * join without one would risk a reused nonce. Joins stop by design. */
        if (W->program_fail_pct && d * DAY + DAY > W->program_fail_from && d * DAY < W->program_fail_to + DAY) clean = false;
        if (clean && W->ul_per_day[d] == 0 && W->day_soc_min[d] > 0.35)
            if (silent++ == 0) first_silent = d;
    }
    if (S == S_LOCKOUT)
    {
        /* Thresholds that keep a healthy cell in RECOVERY/Standby: the station
         * falls back to the factory values after 3 days and says so. */
        if (find_entry(FAULT_CODE(FAULT_CAT_SYSTEM, 0x47U), 0, W->end_ms, NULL) < 0)
            fail("no 0x0547 (factory thresholds restored) after the lockout");
        if (silent <= 4U) silent = 0;
    }
    if (silent)
        fail("%u days without a regular uplink although gateway, gauge and battery (> 35 %%) were fine, first day %u",
             silent, first_silent);
    (void)years;
}

static void print_summary(double years, double secs)
{
    printf("== scenario %s, %.2f years, seed %llu, %.1f s wall\n", W->scenario, years, (unsigned long long)W->seed, secs);
    double tot = 0; for (int i = 0; i < 6; ++i) tot += (double)W->mode_ms[i];
    static const char *mn[6] = {"NORMAL", "SAVE", "RECOVERY", "MINIMAL", "Standby", "off"};
    printf("modes:");
    for (int i = 0; i < 6; ++i) if (W->mode_ms[i]) printf(" %s %.1f%%", mn[i], 100.0 * W->mode_ms[i] / tot);
    printf(" | changes %u\n", W->mode_changes);
    uint32_t reg = W->ul_port[2] + W->ul_port[3] + W->ul_port[4];
    printf("uplinks: regular %u (p2 %u, p3 %u, p4 %u), faults p99 %u, settings p6 %u, lost on air %u, replaced in modem %u, requests while not joined %u\n",
           reg, W->ul_port[2], W->ul_port[3], W->ul_port[4], W->ul_port[99], W->ul_port[6], W->ul_lost, W->ul_replaced,
           W->ul_request_unjoined);
    if (W->ul_replaced) printf("  replaced by port: p2 %u p3 %u p4 %u p6 %u p99 %u\n", W->ul_replaced_port[2],
                               W->ul_replaced_port[3], W->ul_replaced_port[4], W->ul_replaced_port[6], W->ul_replaced_port[99]);
    static const char *rm[4] = {"NORMAL", "SAVE", "RECOVERY", "MINIMAL"};
    printf("raster (mean s between regular uplinks per mode):");
    for (int i = 0; i < 4; ++i)
    {
        int idx = i == 3 ? 3 : i;
        if (W->reg_ul_mode[idx]) printf(" %s %.0f", rm[i], W->mode_ms[i == 3 ? 3 : i] / 1000.0 / W->reg_ul_mode[idx]);
    }
    printf(" | max gap %.0f s (day %.1f), late rounds %u\n", W->max_gap_ms / 1000.0, W->max_gap_at_ms / (double)DAY, W->late_rounds);
    printf("join: requests %u, ok %u, failed %u, DevNonce max %u; link checks %u answered %u; airtime %.0f s, max/day %.1f s\n",
           W->join_requests, W->joins_ok, W->join_fails, W->devnonce_max, W->link_checks, W->link_answers,
           W->airtime_ms / 1000.0, 0.0 + ({ uint32_t m = 0; for (uint32_t d = 0; d < SIM_MAX_DAYS; ++d) if (W->airtime_per_day[d] > m) m = W->airtime_per_day[d]; m; }) / 1000.0);
    printf("boots %u:", W->boots);
    for (int r = 0; r < 16; ++r) if (W->boot_reason[r]) printf(" reason%d=%u", r, W->boot_reason[r]);
    printf(" | IWDG %u, brownouts %u, Standby entries %u (%.1f days), off %.1f days\n", W->iwdg_resets, W->brownouts,
           W->standby_entries, W->standby_ms / (double)DAY, W->off_ms / (double)DAY);
    uint32_t max_day = 0, max_day_at = 0; uint64_t sum = 0;
    for (uint32_t d = 0; d < SIM_MAX_DAYS; ++d) { sum += W->erases_per_day[d]; if (W->erases_per_day[d] > max_day) { max_day = W->erases_per_day[d]; max_day_at = d; } }
    uint32_t pmax = W->page_erases[0] > W->page_erases[1] ? W->page_erases[0] : W->page_erases[1];
    printf("flash: erases page0 %u page1 %u legacy %u, max %u on day %u, %.1f per year per page -> 10k cycles in %.0f years; context stores %u\n",
           W->page_erases[0], W->page_erases[1], W->page_erases[2], max_day, max_day_at, pmax / years,
           pmax ? 10000.0 / (pmax / years) : 1e9, W->ctx_stores);
    printf("battery: min idle %.0f mV (day %.1f), min under load %.0f mV, load %.0f mAh, solar %.0f mAh, box %.1f..%.1f degC\n",
           W->v_idle_min, W->v_idle_min_at / (double)DAY, W->v_term_min, W->mah_load, W->mah_solar, W->temp_min, W->temp_max);
    printf("sensors: SPS30 starts %u, SCD41 shots %u, I2C recoveries %u, missing values %u, battery field missing %u\n",
           W->sps_starts, W->scd_shots, W->i2c_recovers, W->missing_values, W->battery_missing);
    printf("counters: in %llu/%llu (lost while off %llu/%llu), reported %llu/%llu, loss %.3f%%/%.3f%%, saturated blocks %u\n",
           (unsigned long long)W->pulses_in[0], (unsigned long long)W->pulses_in[1],
           (unsigned long long)W->pulses_lost_off[0], (unsigned long long)W->pulses_lost_off[1],
           (unsigned long long)W->pulses_out[0], (unsigned long long)W->pulses_out[1],
           100 * W->pulse_loss[0], 100 * W->pulse_loss[1], W->pulse_saturated);
    uint32_t nvm_err = 0, acks[8] = {0}, boots_rep[16] = {0};
    for (uint32_t i = 0; i < W->flog_n; ++i)
    {
        uint16_t c = W->flog[i].code;
        if (c == FAULT_CODE(FAULT_CAT_SYSTEM, FAULT_SYS_NVM)) nvm_err++;
        if ((c >> 8) == FAULT_CAT_COMMAND && W->flog[i].detail < 8) acks[W->flog[i].detail]++;
        if (c == FAULT_CODE(FAULT_CAT_SYSTEM, FAULT_SYS_BOOT)) boots_rep[(W->flog[i].detail >> 8) & 15U]++;
    }
    printf("backend saw: boot entries by reason");
    for (int r = 0; r < 16; ++r) if (boots_rep[r]) printf(" %d:%u", r, boots_rep[r]);
    printf(", NVM errors 0x0543 %u, command results ok %u invalid %u refused %u save-failed %u unknown %u failed %u; power cuts %u\n",
           nvm_err, acks[0], acks[1], acks[2], acks[3], acks[4], acks[6], W->power_cuts_done);
    printf("fault states opened/resolved:");
    uint32_t oc[0x400][2]; memset(oc, 0, sizeof oc);
    for (uint32_t i = 0; i < W->flog_n; ++i)
    {
        uint16_t c = W->flog[i].code; uint8_t cat = (c >> 8) & 0x7F;
        if (cat >= 1 && cat <= 3) oc[c & 0x3FF][(c & FAULT_RESOLVED) ? 1 : 0]++;
    }
    for (int k = 0; k < 0x400; ++k) if (oc[k][0] || oc[k][1]) printf(" %04X %u/%u", k, oc[k][0], oc[k][1]);
    printf("\n");
    printf("faults on fPort 99: %u entries, modem events merged %u, fCnt max %u, loop passes %u M\n",
           W->flog_n, W->events_missed, W->fcnt_max, W->loop_iterations_hi);
    if (W->settings_reports)
        printf("last settings report: rev %u interval %u s mode %u save %u rec %u sby %u res %u tiers %u/%u\n",
               W->last_settings[4], be16(W->last_settings + 6), W->last_settings[5], be16(W->last_settings + 8),
               be16(W->last_settings + 10), be16(W->last_settings + 12), be16(W->last_settings + 14),
               W->last_settings[18], W->last_settings[19]);
    uint32_t show = getenv("SIM_MODELOG") ? W->mlog_n : (W->mlog_n < 12U ? W->mlog_n : 12U);
    for (uint32_t i = 0; i < show; ++i)
    {
        mlog_t *m = &W->mlog[i];
        printf("mode day %7.3f: %u -> %u  idle %u mV, loaded %u mV, gauge %u mV, charge %.1f %%\n", m->t_ms / (double)DAY,
               m->from, m->to, m->idle_mv, m->loaded_mv, m->gauge_mv, m->soc_x100 / 100.0);
    }
    if (show < W->mlog_n) printf("(%u more mode changes, SIM_MODELOG=1 lists all)\n", W->mlog_n - show);
    for (uint32_t i = 0; i < W->note_n; ++i) printf("note: %s\n", W->note[i]);
    for (uint32_t i = 0; i < W->problem_n; ++i) printf("PROBLEM: %s\n", W->problem[i]);
    if (W->problems_total > W->problem_n) printf("(%u findings in total, distinct ones listed)\n", W->problems_total);
}

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "usage: sim <scenario> [years] [seed]\n"); return 2; }
    for (S = 0; S < S_N && strcmp(argv[1], names[S]) != 0; ++S) { }
    if (S == S_N) { fprintf(stderr, "unknown scenario %s\n", argv[1]); return 2; }
    double years = argc > 2 ? atof(argv[2]) : 1.0;
    uint64_t seed = argc > 3 ? strtoull(argv[3], NULL, 10) : 1;
    if (years * 365 >= SIM_MAX_DAYS) { fprintf(stderr, "at most %u days\n", SIM_MAX_DAYS - 1); return 2; }
    W = mmap(NULL, sizeof *W, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANON, -1, 0);
    if (W == MAP_FAILED) { perror("mmap"); return 2; }
    setup(seed, years);
    struct timespec ts0; clock_gettime(CLOCK_MONOTONIC, &ts0);
    while (W->t_ms < W->end_ms)
    {
        W->exit_kind = 0;
        fflush(stdout);
        pid_t pid = fork();
        if (pid < 0) { perror("fork"); return 2; }
        if (pid == 0)
        {
            sim_child_start();
            sim_firmware_main(W->install_first_boot && W->boots == 0U);
        }
        int st = 0;
        waitpid(pid, &st, 0);
        W->boots++;
        W->disturbed = true;
        if (W->exit_kind != EXIT_END && W->exit_kind != EXIT_STANDBY && W->reset_n < SIM_RESET_N) W->reset_ms[W->reset_n++] = W->t_ms;
        uint32_t reason = W->bkp[6] & 15U;
        if (WIFSIGNALED(st))
        {
            fail("firmware process died with signal %d (crash on the device)", WTERMSIG(st));
            W->exit_kind = EXIT_RESET;
        }
        else if (W->exit_kind == 0) { fail("firmware returned with status %d", WEXITSTATUS(st)); break; }
        if (W->exit_kind != EXIT_END && W->exit_kind != EXIT_STANDBY) W->boot_reason[reason]++;
        switch (W->exit_kind)
        {
            case EXIT_END: break;
            case EXIT_STANDBY:
                W->standby = true;
                sim_parent_advance(W->standby_wake_ms < W->end_ms ? W->standby_wake_ms : W->end_ms);
                W->standby_wake = true;
                W->standby_wakes++;
                break;
            case EXIT_BROWNOUT:
            case EXIT_POWERCUT:
                W->powered = false;
                W->sps_measuring = false; W->sps_cleaning = false; W->sps_asleep = false; W->scd_phase = 0;
                memset(W->bkp, 0, sizeof W->bkp);   /* VBAT domain lost with VDD (no backup battery) */
                if (W->exit_kind == EXIT_POWERCUT) sim_parent_advance(W->t_ms + 2000U);
                while (W->t_ms < W->end_ms && sim_ocv_mv(W->soc) < 3350.0) sim_parent_advance(W->t_ms + 600000U);
                W->powered = true;
                break;
            default: break;
        }
        if (W->exit_kind == EXIT_END) break;
    }
    struct timespec ts1; clock_gettime(CLOCK_MONOTONIC, &ts1);
    analyse(years);
    print_summary(years, (ts1.tv_sec - ts0.tv_sec) + (ts1.tv_nsec - ts0.tv_nsec) / 1e9);
    bool ok = W->problem_n == 0;
    printf("RESULT %s %s\n", W->scenario, ok ? "ok" : "findings");
    return 0;
}
