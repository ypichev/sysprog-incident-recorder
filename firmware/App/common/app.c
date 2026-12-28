#include "app.h"
#include "board.h"
#include "perf.h"
#include "sine_table.h"
#include <string.h>

uint8_t const mpu_reg_accel = 0x3BU;
bool mpu_start(void) {
    static uint8_t const wake[2] = { 0x6BU, 0x00U };
    uint8_t const who = 0x75U;
    uint8_t id = 0U, pwr = 0xFFU;
    if (!bus_xfer(MPU_ADDR7, &who, 1U, &id, 1U) || (id != 0x68U)) { return false; }
    /* Wokwi: NACK here, check by reading back */
    (void)bus_xfer(MPU_ADDR7, wake, 2U, NULL, 0U);
    return bus_xfer(MPU_ADDR7, wake, 1U, &pwr, 1U) && ((pwr & 0x40U) == 0U);
}
sample_t mpu_parse(uint8_t const r[6]) {
    sample_t s;
    for (unsigned i = 0U; i < 3U; ++i) { s.a[i] = (int16_t)(((uint16_t)r[2U * i] << 8) | r[2U * i + 1U]); }
    return s;
}

static struct { char const *name; uint32_t shock_mg; uint16_t light; } const prof[2] = {
    { "CARGO", 800U, 4096U }, { "SITE", 250U, 2000U } };
static uint8_t mode;
bool mode_set(char const *n) {
    for (uint8_t i = 0U; i < 2U; ++i) { if (strcmp(n, prof[i].name) == 0) { mode = i; return true; } }
    return false;
}
char const *mode_name(void) { return prof[mode].name; }
uint8_t detect_shock(sample_t const *s) {
    static bool active;
    uint32_t m2 = 0U;  /* mg^2 */
    for (unsigned i = 0U; i < 3U; ++i) { int32_t const mg = ((int32_t)s->a[i] * 1000) / 16384; m2 += (uint32_t)(mg * mg); }
    uint32_t const hi = 1000U + prof[mode].shock_mg, lo = 1000U - prof[mode].shock_mg;
    bool const out = (m2 > hi * hi) || (m2 < lo * lo);
    bool const begin = out && !active;
    active = out;
    return begin ? EV_SHOCK : 0U;
}
uint8_t detect_light(uint16_t v) {
    static bool active;
    bool const out = v >= prof[mode].light;
    bool const begin = out && !active;
    active = out;
    return begin ? EV_LIGHT : 0U;
}

#define WN 64U
static sample_t win[WN], snap[WN];
static uint8_t win_i;
static uint64_t best;
static uint8_t best_k;
static int32_t isin(uint32_t p) {  /* Q14, 256 steps per turn */
    p &= 255U;
    uint32_t const q = p & 127U;
    int32_t const v = qsin[(q <= 64U) ? q : (128U - q)];
    return (p < 128U) ? v : -v;
}
void win_push(sample_t const *s) { win[win_i] = *s; win_i = (win_i + 1U) & (WN - 1U); }
void op_begin(void) {
    uint32_t const pm = __get_PRIMASK();
    __disable_irq();
    memcpy(snap, win, sizeof(snap));
    __set_PRIMASK(pm);
    best = 0U; best_k = 0U;
}
void op_step(uint16_t bin) {
    uint32_t const ax = bin / 64U, k = 2U * ((bin % 64U) + 1U);
    int32_t re = 0, im = 0;
    for (uint32_t i = 0U; i < WN; ++i) {
        int32_t const x = snap[i].a[ax];
        re += (x * isin(k * i + 64U)) >> 7;  /* < 2^29 after 64 samples */
        im += (x * isin(k * i)) >> 7;
    }
    uint64_t const p = (uint64_t)((int64_t)re * re) + (uint64_t)((int64_t)im * im);
    if (p > best) { best = p; best_k = (uint8_t)k; }
}
uint8_t op_result(void) { return best_k; }

uint8_t jr_seq;
static uint8_t crc8(uint8_t const *d, unsigned n) {
    uint8_t c = 0xFFU;
    while (n-- != 0U) { c ^= *d++; for (int i = 0; i < 8; ++i) { c = (uint8_t)(((uint32_t)c << 1) ^ ((c & 0x80U) ? 0x31U : 0U)); } }
    return c;
}
void rec_seal(rec_t *r, uint8_t code, uint8_t arg) {
    r->t_ms = time_us() / 1000U; r->seq = ++jr_seq; r->code = code; r->arg = arg;
    r->crc = crc8((uint8_t const *)r, 7U);
}
bool rec_valid(rec_t const *r) { return (r->code != 0U) && (r->crc == crc8((uint8_t const *)r, 7U)); }
uint8_t jr_slot(rec_t const *r) { return (uint8_t)(JR_BASE + 8U * (r->seq % JR_SLOTS)); }
bool jr_boot_scan(void) {
    unsigned good = 0U, bad = 0U;
    bool ok = true;
    for (uint8_t i = 0U; i < JR_SLOTS; ++i) {
        rec_t r; uint8_t const a = (uint8_t)(JR_BASE + 8U * i);
        if (!bus_xfer(RTC_ADDR7, &a, 1U, (uint8_t *)&r, 8U)) { ok = false; continue; }
        if (rec_valid(&r)) { if ((good == 0U) || ((int8_t)(r.seq - jr_seq) > 0)) { jr_seq = r.seq; } ++good; }
        else if (r.code != 0U) { ++bad; }
    }
    uart_printf("JOURNAL ok=%d valid=%u damaged=%u last_seq=%u\r\n", ok, good, bad, jr_seq);
    return ok;
}
void banner(char const *lab) {
    uart_printf("\r\nBANNER fw=%s build=%s clk=%lu calib_us=%lu\r\n", lab, FW_VERSION, (unsigned long)SystemCoreClock, (unsigned long)cpu_calib_us());
}

volatile bool scen_op_loop;
static volatile uint32_t s_left;
static uint32_t s_ms, s_btn_at, s_rnd;
static char s_kind;
static char const *s_txt;
static uint16_t s_rep;
static uint32_t rnd(uint32_t lo, uint32_t hi) {
    s_rnd = (s_rnd >> 1) ^ ((0U - (s_rnd & 1U)) & 0xD0000001U);
    return lo + s_rnd % (hi - lo);
}
void scen_start(char k, uint32_t sec) {
    NVIC_DisableIRQ(TIM16_IRQn);
    s_kind = k; s_ms = 0U; s_rnd = 0x5EED1234U; s_txt = NULL; s_rep = 0U;
    s_left = sec * 1000U;
    s_btn_at = (k == '3') ? 300U : 1500U;
    scen_op_loop = (k == '3');
    TIM16->CNT = 0U; TIM16->SR = 0U;
    TIM16->CR1 = TIM_CR1_CEN;
    NVIC_EnableIRQ(TIM16_IRQn);
}
static volatile uint32_t burst;
void scen_burst(uint32_t n) { burst = n; if (s_left == 0U) { scen_start('B', 1U); } }
void TIM16_IRQHandler(void) {
    TIM16->SR = ~TIM_SR_UIF;
    ++s_ms;
    if (burst != 0U) { --burst; sim_button(); }
    /* 8 bytes per ms = 70 % of 115200 */
    if (s_kind == '2') { if ((s_ms % 1000U) == 700U) { s_rep = 1U; } }
    if (s_kind == '3') { if ((s_ms % 100U) == 10U) { s_rep = 10U; } }
    for (unsigned i = 0U; i < 8U; ++i) {
        if (s_txt == NULL) { if (s_rep == 0U) { break; } --s_rep; ++c_cmd_sent; s_txt = "PING\n"; }
        app_rx_isr((uint8_t)*s_txt++);
        if (*s_txt == '\0') { s_txt = NULL; }
    }
    if ((s_kind == '2' || s_kind == '3') && (s_ms == s_btn_at)) {
        sim_button();
        s_btn_at += (s_kind == '3') ? rnd(350U, 650U) : rnd(2000U, 4000U);
    }
    if (--s_left == 0U) {
        scen_op_loop = false;
        if ((s_kind == '1') || (s_kind == '2') || (s_kind == '3')) {
            c_window = time_us(); s_kind = 'E'; s_rep = 0U; s_txt = NULL; s_left = 500U; return;
        }
        TIM16->CR1 = 0U;
        for (char const *p = (s_kind == 'B') ? "" : "\nREPORT\n"; *p != '\0'; ++p) { app_rx_isr((uint8_t)*p); }
    }
}
