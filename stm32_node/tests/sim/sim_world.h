/* Shared state of the long-run simulation.
 *
 * Everything that survives an MCU reset on the real board (time, RTC backup
 * registers, flash, the battery, the sensors, the network) lives in one block
 * of shared memory. Each boot of the firmware runs in a fresh child process
 * forked from a parent that never ran firmware code, so a reset really
 * returns every static variable of the firmware to its power-on value. */
#ifndef SIM_WORLD_H
#define SIM_WORLD_H
#include <stdint.h>
#include <stdbool.h>

#define SIM_MAX_DAYS     4000U
#define SIM_FLOG_N       60000U
#define SIM_MLOG_N       8192U
#define SIM_PROBLEM_N    96U
#define SIM_DL_N         256U
#define SIM_NOTE_N       64U
#define SIM_RESET_N      4096U

enum { EXIT_END = 10, EXIT_RESET, EXIT_IWDG, EXIT_BROWNOUT, EXIT_STANDBY, EXIT_POWERCUT, EXIT_HANG };

/* Components with fault injection (index = FAULT_COMP_* where it exists). */
enum { C_SHT45 = 1, C_BMP390 = 2, C_LTR390 = 3, C_SCD41 = 4, C_SPS30 = 5, C_GAUGE = 6, C_INA226 = 7,
       C_ADC = 8, C_TEMP = 9, C_N = 10 };
/* Component state at a time: ok, gone (init and every read fail), flaky
 * (a read fails with the given probability). */
typedef struct { uint8_t mode; uint8_t pct; } comp_state_t;
enum { CS_OK = 0, CS_GONE = 1, CS_FLAKY = 2 };

typedef struct { uint64_t t_ms; uint16_t code, detail; } flog_t;
typedef struct { uint64_t t_ms; uint8_t from, to; uint16_t idle_mv, loaded_mv, gauge_mv, soc_x100; } mlog_t;
typedef struct { uint64_t at_ms; uint8_t len; uint8_t b[16]; int8_t expect; bool delivered; uint64_t done_ms; } dl_t;

typedef struct world {
    /* configuration (parent) */
    char scenario[32];
    uint64_t end_ms, seed, rng;
    double start_doy;
    uint32_t rtc_tick0;          /* RTC counter at t = 0, places the 32-bit tick wraps */
    bool iwdg_stdby_ok;          /* option byte IWDG_STDBY cleared */
    bool hang_done;              /* SIM_HANG_DAY self-test done */
    bool install_first_boot;     /* DIP 4 on the first boot */

    /* time and reset domain */
    uint64_t t_ms;
    uint32_t bkp[16];
    uint32_t csr_next;           /* RCC->CSR seen by the next boot */
    int exit_kind;
    uint64_t last_feed_ms;
    bool powered, standby, standby_wake;
    uint64_t standby_wake_ms;

    /* flash: 0/1 snapshot pages, 2 legacy context page, 3 legacy config page */
    uint8_t flash[4][2048];
    bool torn[4];
    uint32_t page_erases[4];
    uint64_t dw_programs;
    uint16_t erases_per_day[SIM_MAX_DAYS];
    uint32_t flash_ops, cut_at_op, power_cuts_done;
    uint64_t cut_next_ms;
    uint32_t program_fail_pct;
    uint64_t program_fail_from, program_fail_to;
    uint32_t ctx_stores;

    /* battery, charger and environment */
    double soc, cap_mah, mah_load, mah_solar;
    double gauge_vcell_mv;       /* last conversion of the MAX17048 (every 45 s in hibernate) */
    uint64_t gauge_next_ms;
    double crate_ref_soc, crate_pct_h; uint64_t crate_ref_ms;
    bool ce_high_fw;             /* firmware drives CE high (charging off) */
    double v_idle_min, v_term_min; uint64_t v_idle_min_at;
    double temp_min, temp_max, last_i_ma, last_v_term;

    /* parts powered across MCU resets */
    bool sps_measuring, sps_cleaning, sps_asleep, ina_shutdown;
    bool rail5v_off;             /* EN5V low: SPS30 unpowered (RECOVERY, Standby) */
    uint32_t rail5v_cuts;
    uint64_t sps_since_ms;
    int scd_phase; uint64_t scd_shot_ms;
    uint64_t radio_until_ms, scd_busy_until_ms;

    /* statistics */
    uint64_t mode_ms[6];         /* NORMAL SAVE RECOVERY MINIMAL Standby off */
    uint32_t mode_changes, false_steps, invalid_steps;
    mlog_t mlog[SIM_MLOG_N]; uint32_t mlog_n;
    uint32_t boots, boot_reason[16], iwdg_resets, brownouts, standby_entries, standby_wakes;
    uint64_t standby_ms, off_ms;
    uint64_t reset_ms[SIM_RESET_N]; uint32_t reset_n;
    uint32_t loop_iterations_hi, loop_iterations, led_flashes;

    /* radio and network side */
    uint32_t ul_port[256], ul_requested[256], ul_replaced_port[256];
    uint32_t ul_lost, ul_replaced, ul_request_unjoined, events_missed, tx_not_sent_injected;
    uint32_t join_requests, joins_ok, join_fails, fcnt_max;
    uint32_t devnonce_max, devnonce_reuse; bool devnonce_seen;
    uint16_t joins_per_day[SIM_MAX_DAYS];
    uint64_t airtime_ms; uint32_t airtime_per_day[SIM_MAX_DAYS];
    uint32_t reg_ul_mode[4];
    uint16_t ul_per_day[SIM_MAX_DAYS];
    float day_soc_min[SIM_MAX_DAYS];
    uint64_t last_reg_ul_ms, max_gap_ms, max_gap_at_ms;
    uint32_t last_reg_iv, last_reg_boot, late_rounds; bool disturbed;
    flog_t flog[SIM_FLOG_N]; uint32_t flog_n, flog_dropped;
    uint8_t last_settings[20]; uint64_t last_settings_ms; uint32_t settings_reports;
    uint32_t missing_values, battery_missing;
    uint32_t link_checks, link_answers;
    dl_t dl[SIM_DL_N]; uint32_t dl_n;

    /* sensor protocol anomalies (firmware used a part wrongly) */
    uint32_t sps_idle_reads, sps_short_reads, sps_sleep_while_meas, scd_unready_reads;
    uint32_t i2c_recovers, sps_starts, scd_shots;

    /* contact counters */
    uint64_t pulse_next0, pulse_next1;
    uint64_t pulses_in[2], pulses_out[2], pulses_lost_off[2];
    uint32_t pulse_saturated; double pulse_loss[2];

    /* findings */
    char problem[SIM_PROBLEM_N][200]; uint32_t problem_n, problems_total;
    char note[SIM_NOTE_N][200]; uint32_t note_n;
} world_t;

extern world_t *W;

/* scenario hooks (sim_main.c) */
double scen_clearness(uint64_t t_ms);          /* 0..1, sky clearness of that hour */
double scen_air_temp(uint64_t t_ms);
bool scen_gateway_up(uint64_t t_ms);
uint8_t scen_uplink_dr(uint64_t t_ms);
comp_state_t scen_component(int comp, uint64_t t_ms);
int scen_modem_mode(uint64_t t_ms);            /* 0 normal, 1 request NO_TIME, 2 TXDONE not sent, 3 join lost */
uint32_t scen_pulse_rate_mhz(int ch, uint64_t t_ms); /* contact pulses per 1000 s */
double scen_base_ma(void);

/* sim_hw.c */
void sim_advance_to(uint64_t target);
double sim_irradiance(void);
double sim_box_temp(void);
uint64_t sim_now(void);
void sim_problem(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void sim_note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void sim_exit(int kind) __attribute__((noreturn));
void sim_advance_ms(uint64_t ms);
double sim_ocv_mv(double soc);
double sim_v_term_mv(double i_ma);
double sim_r_int(void);
uint32_t sim_rand(void);
double sim_uniform(void);
void sim_child_start(void);
void sim_after_iteration(void);
void sim_flash_note_write(void);

/* sim_modem.c */
uint64_t sim_modem_next_ms(void);
void sim_modem_note_mode(void);

/* firmware accessors (fw_glue.c) */
int sim_fw_mode(void);
bool sim_fw_installing(void);
#endif
