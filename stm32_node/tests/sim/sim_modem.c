/* Stand-in for LoRa Basics Modem (LBM) as lora_app.c uses it.
 *
 * Modelled after the LBM sources in Middlewares/Third_Party/LoRaWAN:
 * - one pending user uplink; a new request replaces a pending one and still
 *   returns OK (smtc_modem_send_tx -> lorawan_send_add_task)
 * - EU868 1 % duty cycle: a task waits for its band, it is not rejected
 * - join: DevNonce stored through StoreContext after every JoinRequest TX,
 *   modem context (reset counter) after every join attempt, LBM retries on
 *   its own with the 1/100, 1/1000, 1/10000 join duty cycle
 *   (lr1_stack_mac_layer.c); leave_network resets that schedule
 * - user alarm on MCU seconds, ALARM event when due
 * - LinkCheckReq as its own MAC uplink, LINK_CHECK event answered or not
 * - TXDONE after the RX windows, DOWNDATA before it
 * - events: one slot per type, a second one of the same type counts as missed
 * Not modelled: ADR commands from the network, MAC command queues, class B/C,
 * LBM panics (counted via Runtime_NotePanic on the device), confirmed frames. */
#include "sim_world.h"
#include "smtc_modem_api.h"
#include "smtc_modem_utilities.h"
#include "stm32_systime.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

void sim_network_uplink(uint8_t port, const uint8_t *buf, uint8_t len, uint64_t t_ms);
void sim_advance_ms(uint64_t ms);

#define ALARM_NONE 0x7FFFFFFFU
#define NO_TIME_MS UINT64_MAX

/* lr1_mac_nvm_context_t of lr1mac_defs.h, byte for byte (40 bytes): the
 * application parses it to reserve DevNonces, so the layout must be real. */
typedef struct { uint8_t version; uint16_t devnonce; uint8_t join_nonce[6]; uint8_t cert, region, port_off;
                 uint8_t rfu[16]; uint8_t padding[4]; uint32_t crc; } lw_ctx_t;
_Static_assert(sizeof(lw_ctx_t) == 40U && offsetof(lw_ctx_t, devnonce) == 2U && offsetof(lw_ctx_t, crc) == 36U,
               "LBM context layout");
typedef struct { uint32_t reset_counter, crc; } md_ctx_t;
enum { TX_IDLE, TX_JOIN, TX_USER, TX_MAC };

static Callbacks_t *cb;
static bool inited, joined, join_task;
static uint32_t join_task_s, next_join_s, first_join_s, retry_cpt;
static uint16_t devnonce;
static uint32_t reset_counter;
static uint32_t alarm_s = ALARM_NONE;
static int tx_kind = TX_IDLE;
static uint64_t tx_start_ms, tx_end_ms, rx_end_ms, band_free_ms;
static bool tx_saved, tx_received;
static uint32_t tx_toa_ms;
static bool user_pending, lc_pending;
static uint8_t user_port, user_len, user_buf[SMTC_MODEM_MAX_LORAWAN_PAYLOAD_LENGTH];
static uint8_t tx_port, tx_len, tx_buf[SMTC_MODEM_MAX_LORAWAN_PAYLOAD_LENGTH];
static uint8_t dl_buf[SMTC_MODEM_MAX_LORAWAN_PAYLOAD_LENGTH], dl_len, dl_port;
static uint8_t lc_margin, lc_gw;
static uint32_t fcnt;
static smtc_modem_event_t evq[24];
static int evn;
static uint32_t busy_toggle;

static uint32_t now_s(void) { return SysTimeGetMcuTime().Seconds; }

/* lr1mac_utilities_crc */
static uint32_t lw_crc(const void *p, size_t n)
{
    const uint8_t *b = p; uint32_t c = 0xFFFFFFFAU;
    for (size_t i = 0; i < n; ++i) { c ^= b[i]; for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320U & (0U - (c & 1U))); }
    return ~c + 3U;
}

static uint32_t crc32(const void *p, size_t n)
{
    const uint8_t *b = p; uint32_t c = UINT32_MAX;
    for (size_t i = 0; i < n; ++i) { c ^= b[i]; for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320U & (0U - (c & 1U))); }
    return ~c;
}

uint32_t sim_toa_ms(uint8_t dr, uint32_t phy_len)
{
    int sf = 12 - (dr > 5 ? 5 : dr);
    double tsym = pow(2.0, sf) / 125.0;           /* ms */
    int de = sf >= 11 ? 1 : 0;
    double n = ceil((8.0 * phy_len - 4.0 * sf + 28.0 + 16.0) / (4.0 * (sf - 2 * de))) * 5.0;
    if (n < 0) n = 0;
    return (uint32_t)((12.25 + 8.0 + n) * tsym + 0.5);
}

static void push_event(smtc_modem_event_type_t type, const smtc_modem_event_t *data)
{
    for (int i = 0; i < evn; ++i)
        if (evq[i].event_type == type)
        {
            uint8_t missed = evq[i].missed_events;
            if (data) evq[i] = *data;
            evq[i].event_type = type;
            evq[i].missed_events = (uint8_t)(missed + 1U);
            W->events_missed++;
            return;
        }
    if (evn >= (int)(sizeof evq / sizeof evq[0])) return;
    smtc_modem_event_t e = data ? *data : (smtc_modem_event_t){0};
    e.event_type = type;
    e.missed_events = 0;
    evq[evn++] = e;
}

/* --- contexts through the application's NVM callbacks ----------------- */
static void save_lw_ctx(void)
{
    lw_ctx_t c; memset(&c, 0, sizeof c);
    cb->RestoreContext(CONTEXT_LORAWAN_STACK, 0, (uint8_t *)&c, sizeof c);
    /* lr1mac_core_context_save: rewritten when DevNonce, JoinNonce or region differ */
    uint8_t jn[6]; memset(jn, 0xFF, sizeof jn);
    if (c.devnonce != devnonce || c.region != 1U || memcmp(c.join_nonce, jn, sizeof jn) != 0)
    {
        c.version = 1U; c.region = 1U; c.devnonce = devnonce;
        memcpy(c.join_nonce, jn, sizeof jn);
        c.crc = lw_crc(&c, offsetof(lw_ctx_t, crc));
        cb->StoreContext(CONTEXT_LORAWAN_STACK, 0, (const uint8_t *)&c, sizeof c);
        W->ctx_stores++;
    }
}
static bool load_lw_ctx(void)
{
    lw_ctx_t c; memset(&c, 0, sizeof c);
    cb->RestoreContext(CONTEXT_LORAWAN_STACK, 0, (uint8_t *)&c, sizeof c);
    if (lw_crc(&c, offsetof(lw_ctx_t, crc)) != c.crc) return false;
    devnonce = c.devnonce;
    return true;
}
static void store_modem_ctx(void)
{
    md_ctx_t c = {0};
    cb->RestoreContext(CONTEXT_MODEM, 0, (uint8_t *)&c, sizeof c);
    if (c.reset_counter != reset_counter)
    {
        c.reset_counter = reset_counter;
        c.crc = crc32(&c, offsetof(md_ctx_t, crc));
        cb->StoreContext(CONTEXT_MODEM, 0, (const uint8_t *)&c, sizeof c);
        W->ctx_stores++;
    }
}

void smtc_modem_init(Callbacks_t *handler)
{
    cb = handler;
    inited = true;
    md_ctx_t m = {0};
    cb->RestoreContext(CONTEXT_MODEM, 0, (uint8_t *)&m, sizeof m);
    if (crc32(&m, offsetof(md_ctx_t, crc)) != m.crc)
    {
        memset(&m, 0, sizeof m);
        m.crc = crc32(&m, offsetof(md_ctx_t, crc));
        cb->StoreContext(CONTEXT_MODEM, 0, (const uint8_t *)&m, sizeof m);
        W->ctx_stores++;
    }
    reset_counter = m.reset_counter + 1U;
    if (!load_lw_ctx())
    {
        /* lr1mac_core_init: factory reset context, then save with the region. */
        lw_ctx_t c; memset(&c, 0, sizeof c);
        c.version = 1U; memset(c.join_nonce, 0xFF, sizeof c.join_nonce);
        c.crc = lw_crc(&c, offsetof(lw_ctx_t, crc));
        cb->StoreContext(CONTEXT_LORAWAN_STACK, 0, (const uint8_t *)&c, sizeof c);
        W->ctx_stores++;
        devnonce = 0;
        save_lw_ctx();
    }
    if (devnonce < W->devnonce_max && W->devnonce_seen)
        sim_note("DevNonce restored as %u below the highest one sent (%u)", devnonce, W->devnonce_max);
    push_event(SMTC_MODEM_EVENT_RESET, NULL);
}

smtc_modem_return_code_t smtc_modem_set_certification_mode(uint8_t s, bool e) { (void)s; (void)e; return SMTC_MODEM_RC_OK; }
smtc_modem_return_code_t smtc_modem_set_crystal_error_ppm(uint32_t p) { (void)p; return SMTC_MODEM_RC_OK; }
smtc_modem_return_code_t smtc_modem_set_deveui(uint8_t s, const uint8_t e[SMTC_MODEM_EUI_LENGTH]) { (void)s; (void)e; return SMTC_MODEM_RC_OK; }
smtc_modem_return_code_t smtc_modem_set_joineui(uint8_t s, const uint8_t e[SMTC_MODEM_EUI_LENGTH]) { (void)s; (void)e; return SMTC_MODEM_RC_OK; }
smtc_modem_return_code_t smtc_modem_set_appkey(uint8_t s, const uint8_t k[SMTC_MODEM_KEY_LENGTH]) { (void)s; (void)k; return SMTC_MODEM_RC_OK; }
smtc_modem_return_code_t smtc_modem_set_nwkkey(uint8_t s, const uint8_t k[SMTC_MODEM_KEY_LENGTH]) { (void)s; (void)k; return SMTC_MODEM_RC_OK; }
smtc_modem_return_code_t smtc_modem_set_region(uint8_t s, smtc_modem_region_t r) { (void)s; (void)r; save_lw_ctx(); return SMTC_MODEM_RC_OK; }
uint16_t lorawan_api_devnonce_get(uint8_t s) { (void)s; return devnonce; }

/* Negative: time until the band is free again (modem_duty_cycle_get_status). */
smtc_modem_return_code_t smtc_modem_get_duty_cycle_status(uint8_t s, int32_t *ms)
{
    (void)s;
    *ms = band_free_ms > W->t_ms ? -(int32_t)(band_free_ms - W->t_ms) : 0;
    return SMTC_MODEM_RC_OK;
}
uint8_t smtc_modem_is_certification_port_disabled(uint8_t s) { (void)s; return 0U; }
smtc_modem_return_code_t smtc_modem_set_join_duty_cycle_backoff_bypass(uint8_t s, bool e) { (void)s; (void)e; return SMTC_MODEM_RC_OK; }
smtc_modem_return_code_t smtc_modem_adr_set_profile(uint8_t s, smtc_modem_adr_profile_t p, const uint8_t d[SMTC_MODEM_CUSTOM_ADR_DATA_LENGTH]) { (void)s; (void)p; (void)d; return SMTC_MODEM_RC_OK; }

smtc_modem_return_code_t smtc_modem_get_status(uint8_t s, smtc_modem_status_mask_t *m)
{
    (void)s;
    *m = joined ? SMTC_MODEM_STATUS_JOINED : (join_task ? SMTC_MODEM_STATUS_JOINING : 0);
    return SMTC_MODEM_RC_OK;
}

smtc_modem_return_code_t smtc_modem_join_network(uint8_t s)
{
    (void)s;
    if (joined || join_task || tx_kind == TX_JOIN) return SMTC_MODEM_RC_BUSY;
    join_task = true;
    join_task_s = now_s();
    return SMTC_MODEM_RC_OK;
}

smtc_modem_return_code_t smtc_modem_leave_network(uint8_t s)
{
    (void)s;
    if (tx_kind != TX_IDLE) { W->radio_until_ms = W->t_ms; tx_kind = TX_IDLE; }
    joined = false; join_task = false; user_pending = false; lc_pending = false;
    retry_cpt = 0U;
    return SMTC_MODEM_RC_OK;
}

smtc_modem_return_code_t smtc_modem_request_uplink(uint8_t s, uint8_t port, bool confirmed, const uint8_t *p, uint8_t len)
{
    (void)s; (void)confirmed;
    int mode = scen_modem_mode(W->t_ms);
    if (mode == 1) return (busy_toggle++ & 1U) ? SMTC_MODEM_RC_BUSY : SMTC_MODEM_RC_NO_TIME;
    if (mode == 4) return SMTC_MODEM_RC_INVALID;
    if (!joined) { W->ul_request_unjoined++; return SMTC_MODEM_RC_FAIL; }
    if (len > SMTC_MODEM_MAX_LORAWAN_PAYLOAD_LENGTH) return SMTC_MODEM_RC_INVALID;
    if (user_pending)
    {
        W->ul_replaced++;
        W->ul_replaced_port[user_port]++;
        sim_note("pending uplink on port %u replaced by port %u before it was sent", user_port, port);
    }
    user_pending = true; user_port = port; user_len = len;
    memcpy(user_buf, p, len);
    W->ul_requested[port]++;
    return SMTC_MODEM_RC_OK;
}

smtc_modem_return_code_t smtc_modem_alarm_start_timer(uint32_t t)
{
    if (t > 864000U) return SMTC_MODEM_RC_INVALID;
    alarm_s = now_s() + t;
    return SMTC_MODEM_RC_OK;
}
smtc_modem_return_code_t smtc_modem_alarm_clear_timer(void) { alarm_s = ALARM_NONE; return SMTC_MODEM_RC_OK; }

smtc_modem_return_code_t smtc_modem_trig_lorawan_mac_request(uint8_t s, smtc_modem_lorawan_mac_request_mask_t m)
{
    (void)s;
    if (!joined) return SMTC_MODEM_RC_FAIL;
    if (m & SMTC_MODEM_LORAWAN_MAC_REQ_LINK_CHECK) lc_pending = true;
    return SMTC_MODEM_RC_OK;
}
smtc_modem_return_code_t smtc_modem_get_lorawan_link_check_data(uint8_t s, uint8_t *margin, uint8_t *gw)
{
    (void)s; *margin = lc_margin; *gw = lc_gw; return SMTC_MODEM_RC_OK;
}
smtc_modem_return_code_t smtc_modem_get_downlink_data(uint8_t buff[SMTC_MODEM_MAX_LORAWAN_PAYLOAD_LENGTH], uint8_t *len,
                                                      smtc_modem_dl_metadata_t *meta, uint8_t *remaining)
{
    if (dl_len == 0U) return SMTC_MODEM_RC_FAIL;
    memcpy(buff, dl_buf, dl_len);
    *len = dl_len;
    memset(meta, 0, sizeof *meta);
    meta->fport = dl_port;
    *remaining = 0U;
    dl_len = 0U;
    return SMTC_MODEM_RC_OK;
}

smtc_modem_return_code_t smtc_modem_get_event(smtc_modem_event_t *e, uint8_t *pending)
{
    if (evn == 0) { *pending = 0; return SMTC_MODEM_RC_NO_EVENT; }
    *e = evq[0];
    memmove(evq, evq + 1, sizeof evq[0] * (size_t)(evn - 1));
    evn--;
    *pending = (uint8_t)evn;
    return SMTC_MODEM_RC_OK;
}

/* --- radio ------------------------------------------------------------- */
static void start_tx(int kind, uint8_t dr, uint32_t phy_len)
{
    tx_kind = kind;
    tx_toa_ms = sim_toa_ms(dr, phy_len);
    tx_start_ms = W->t_ms;
    tx_end_ms = W->t_ms + tx_toa_ms;
    rx_end_ms = tx_end_ms + (kind == TX_JOIN ? 6300U : 2300U);
    W->radio_until_ms = tx_end_ms;
    band_free_ms = tx_end_ms + (uint64_t)tx_toa_ms * 99U;   /* 1 % */
    tx_saved = false;
    W->airtime_ms += tx_toa_ms;
    uint32_t day = (uint32_t)(W->t_ms / 86400000U);
    if (day < SIM_MAX_DAYS) W->airtime_per_day[day] += tx_toa_ms;
}

static uint8_t join_dr(void)
{
    /* JOIN_DR_DISTRIBUTION_EU_868 {1,2,3,4,4,6} over DR0..DR5 */
    static const uint8_t w[6] = {1, 2, 3, 4, 4, 6};
    uint32_t r = sim_rand() % 20U, acc = 0;
    for (uint8_t d = 0; d < 6; ++d) { acc += w[d]; if (r < acc) return d; }
    return 5;
}

static void finish_tx(void)
{
    uint32_t s = now_s();
    int mode = scen_modem_mode(tx_start_ms);
    bool gw = scen_gateway_up(tx_start_ms);
    if (tx_kind == TX_JOIN)
    {
        if (gw && mode != 3)
        {
            joined = true; fcnt = 0; retry_cpt = 0;
            W->joins_ok++;
            push_event(SMTC_MODEM_EVENT_JOINED, NULL);
        }
        else
        {
            W->join_fails++;
            /* lorawan_join_internal_add_task: next join time + random 0..5 s */
            join_task = true;
            join_task_s = (s > next_join_s ? s : next_join_s) + sim_rand() % 6U;
            push_event(SMTC_MODEM_EVENT_JOINFAIL, NULL);
        }
        if (joined) join_task = false;
        store_modem_ctx();
    }
    else if (tx_kind == TX_USER)
    {
        bool sent = mode != 2;
        tx_received = sent && gw && mode != 3;
        if (tx_received)
        {
            sim_network_uplink(tx_port, tx_buf, tx_len, tx_start_ms);
            /* One application downlink per received uplink, RX1 on fPort 2. */
            for (uint32_t i = 0; i < W->dl_n; ++i)
            {
                dl_t *d = &W->dl[i];
                if (d->delivered || d->at_ms > tx_start_ms) continue;
                d->delivered = true; d->done_ms = W->t_ms;
                memcpy(dl_buf, d->b, d->len); dl_len = d->len; dl_port = 2U;
                push_event(SMTC_MODEM_EVENT_DOWNDATA, NULL);
                break;
            }
        }
        else W->ul_lost++;
        smtc_modem_event_t e = {0};
        e.event_data.txdone.status = sent ? SMTC_MODEM_EVENT_TXDONE_SENT : SMTC_MODEM_EVENT_TXDONE_NOT_SENT;
        if (!sent) W->tx_not_sent_injected++;
        push_event(SMTC_MODEM_EVENT_TXDONE, &e);
    }
    else if (tx_kind == TX_MAC)
    {
        bool ok = gw && mode == 0;
        W->link_checks++;
        if (ok) { W->link_answers++; lc_margin = 20; lc_gw = 2; }
        smtc_modem_event_t e = {0};
        e.event_data.link_check.status = ok ? SMTC_MODEM_EVENT_MAC_REQUEST_ANSWERED : SMTC_MODEM_EVENT_MAC_REQUEST_NOT_ANSWERED;
        push_event(SMTC_MODEM_EVENT_LINK_CHECK, &e);
    }
    tx_kind = TX_IDLE;
}

static void step(void)
{
    uint64_t t = W->t_ms;
    uint32_t s = now_s();
    if (alarm_s != ALARM_NONE && (int32_t)(s - alarm_s) >= 0)
    {
        alarm_s = ALARM_NONE;
        push_event(SMTC_MODEM_EVENT_ALARM, NULL);
    }
    if (tx_kind == TX_JOIN && !tx_saved && t >= tx_end_ms)
    {
        /* lr1mac: "save devnonce after the end of TX" */
        tx_saved = true;
        save_lw_ctx();
    }
    if (tx_kind != TX_IDLE && t >= rx_end_ms) finish_tx();
    if (tx_kind != TX_IDLE || t < band_free_ms) return;
    if (join_task && !joined && (int32_t)(s - join_task_s) >= 0)
    {
        if (retry_cpt == 0U) first_join_s = s;
        uint8_t dr = join_dr();
        /* lr1_stack_mac_join_request_build: 16 bit, 0xFFFF wraps to 1 */
        devnonce = devnonce < 0xFFFFU ? (uint16_t)(devnonce + 1U) : 1U;
        if (W->devnonce_seen && devnonce <= W->devnonce_max)
        {
            if (W->devnonce_reuse++ == 0U || devnonce == 1U)
                sim_problem("DevNonce %u sent again (highest before: %u): a LoRaWAN 1.0.4 network rejects this join",
                            devnonce, W->devnonce_max);
        }
        W->devnonce_seen = true;
        if (devnonce > W->devnonce_max) W->devnonce_max = devnonce;
        W->join_requests++;
        { uint32_t day = (uint32_t)(t / 86400000U); if (day < SIM_MAX_DAYS) W->joins_per_day[day]++; }
        join_task = false;
        start_tx(TX_JOIN, dr, 23U);
        retry_cpt++;
        uint32_t toa = tx_toa_ms;
        if (s + toa / 10U < first_join_s + 3600U) next_join_s = s + toa / 10U;
        else if (s + toa < first_join_s + 11U * 3600U) next_join_s = s + toa * 12U / 10U;
        else next_join_s = s + toa * 12U;
        return;
    }
    if (!joined) return;
    if (user_pending)
    {
        user_pending = false;
        tx_port = user_port; tx_len = user_len; memcpy(tx_buf, user_buf, user_len);
        fcnt++;
        if (fcnt > W->fcnt_max) W->fcnt_max = fcnt;
        start_tx(TX_USER, scen_uplink_dr(t), (uint32_t)user_len + 13U);
        return;
    }
    if (lc_pending)
    {
        lc_pending = false;
        fcnt++;
        start_tx(TX_MAC, scen_uplink_dr(t), 13U);
    }
}

static uint64_t next_internal_ms(void)
{
    uint64_t t = W->t_ms, n = NO_TIME_MS;
    if (alarm_s != ALARM_NONE)
    {
        SysTime_t st = SysTimeGetMcuTime();
        int32_t d = (int32_t)(alarm_s - st.Seconds);
        uint64_t a = d <= 0 ? t : t + (uint64_t)d * 1000U - (uint64_t)st.SubSeconds;
        if (a < n) n = a;
    }
    if (tx_kind == TX_JOIN && !tx_saved && tx_end_ms < n) n = tx_end_ms;
    if (tx_kind != TX_IDLE && rx_end_ms < n) n = rx_end_ms;
    if (tx_kind == TX_IDLE)
    {
        uint64_t ready = NO_TIME_MS;
        if (join_task && !joined)
        {
            SysTime_t st = SysTimeGetMcuTime();
            int32_t d = (int32_t)(join_task_s - st.Seconds);
            ready = d <= 0 ? t : t + (uint64_t)d * 1000U;
        }
        if (joined && (user_pending || lc_pending)) ready = t;
        if (ready != NO_TIME_MS)
        {
            if (ready < band_free_ms) ready = band_free_ms;
            if (ready < n) n = ready;
        }
    }
    return n;
}

/* Radio interrupts wake the MCU: TX done and the end of the RX windows. */
uint64_t sim_modem_next_ms(void)
{
    uint64_t n = NO_TIME_MS;
    if (tx_kind == TX_JOIN && !tx_saved) n = tx_end_ms;
    if (tx_kind != TX_IDLE && rx_end_ms < n) n = rx_end_ms;
    return n;
}

bool smtc_modem_is_irq_flag_pending(void)
{
    return inited && (evn > 0 || sim_modem_next_ms() <= W->t_ms);
}

uint32_t smtc_modem_run_engine(void)
{
    if (!inited) return ALARM_NONE;
    for (int guard = 0; guard < 8; ++guard)
    {
        step();
        if (evn == 0) break;
        cb->EventCallback();
    }
    uint64_t n = next_internal_ms();
    if (n == NO_TIME_MS) return 0x7FFFFFFFU;
    return n <= W->t_ms ? 0U : (uint32_t)(n - W->t_ms > 0x7FFFFFFFU ? 0x7FFFFFFFU : n - W->t_ms);
}
