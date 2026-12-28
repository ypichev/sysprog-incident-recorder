#include "app.h"
#include "board.h"
#include "cli.h"
#include "perf.h"
#include <string.h>

#define RXN 128U
static volatile uint8_t  rxb[RXN];
static volatile uint8_t  rx_h, rx_t;
static volatile uint32_t nl_t[32];
static volatile uint8_t  nl_h;
static volatile bool     btn_pending;
static volatile uint32_t btn_t;

void app_rx_isr(uint8_t c) {
    uint8_t const n = (uint8_t)((rx_h + 1U) & (RXN - 1U));
    if (n == rx_t) { ++c_rxlost; return; }
    if (c == '\n') { nl_t[nl_h & 31U] = time_us(); ++nl_h; }
    rxb[rx_h] = c; rx_h = n;
}
void app_button_isr(void) { if (!btn_pending) { btn_t = time_us(); btn_pending = true; } }
void uart_wait_space(void) { }

#define LQN 8U
static struct { uint8_t code, arg; } lq[LQN];
static uint8_t lq_h, lq_t;
static bool op_request;
static void log_put(uint8_t code, uint8_t arg) {
    uint8_t const n = (lq_h + 1U) % LQN;
    if (n == lq_t) { ++c_loglost; return; }
    lq[lq_h].code = code; lq[lq_h].arg = arg; lq_h = n;
}
static bool logger_task(void) {
    if (lq_t == lq_h) { return false; }
    uint32_t const t0 = time_us();
    rec_t r, v; uint8_t b[9];
    rec_seal(&r, lq[lq_t].code, lq[lq_t].arg);
    lq_t = (lq_t + 1U) % LQN;
    b[0] = jr_slot(&r); memcpy(&b[1], &r, 8U);
    if (bus_xfer(RTC_ADDR7, b, 9U, NULL, 0U) && bus_xfer(RTC_ADDR7, b, 1U, (uint8_t *)&v, 8U) && rec_valid(&v)) { ++c_logs; }
    else { ++c_bus_err; }
    perf_add(ST_LOG, time_us() - t0);
    return true;
}

static bool sensor_task(void) {
    static uint32_t next; static uint8_t fails, div; static bool ok;
    uint32_t const now = time_us();
    if ((int32_t)(now - next) < 0) { return false; }
    next = ((now - next) > SENSOR_PERIOD_US) ? (now + SENSOR_PERIOD_US) : (next + SENSOR_PERIOD_US);
    jitter_mark();
    PROBE(PIN_SENSOR, true);
    uint8_t raw[6];
    if (!ok && !mpu_start()) { ++c_bus_err; }
    else if (bus_xfer(MPU_ADDR7, &mpu_reg_accel, 1U, raw, 6U)) {
        sample_t const s = mpu_parse(raw);
        if (!ok) { ok = true; if (boot_first_us == 0U) { boot_first_us = time_us(); } else { uart_printf("EVT t_us=%lu name=sensor_ok\r\n", (unsigned long)time_us()); log_put(EV_SENSOR_OK, 0U); } }
        fails = 0U;
        win_push(&s);
        if (detect_shock(&s) != 0U) { uart_printf("EVT t_us=%lu name=shock\r\n", (unsigned long)time_us()); log_put(EV_SHOCK, 0U); op_request = true; }
    } else {
        ++c_bus_err;
        if (++fails == 3U) { ok = false; uart_printf("EVT t_us=%lu name=sensor_lost\r\n", (unsigned long)time_us()); log_put(EV_SENSOR_LOST, 0U); }
    }
    if (++div >= LIGHT_DIV) {
        div = 0U;
        uint16_t const v = light_read();
        if (detect_light(v) != 0U) { uart_printf("EVT t_us=%lu name=light\r\n", (unsigned long)time_us()); log_put(EV_LIGHT, (uint8_t)(v >> 4)); }
    }
    PROBE(PIN_SENSOR, false);
    perf_add(ST_SENSOR, time_us() - now);
    return true;
}

static bool button_task(void) {
    if (!btn_pending) { return false; }
    uint32_t const t = btn_t;
    btn_pending = false;
    PROBE(PIN_REACT, true);
    perf_add(ST_BTN, time_us() - t);
    ++c_btn;
    HAL_GPIO_TogglePin(PIN_LED);
    log_put(EV_BUTTON, 0U);
    op_request = true;
    PROBE(PIN_REACT, false);
    return true;
}

static bool op_task(void) {
    if (!op_request && !scen_op_loop) { return false; }
    op_request = false;
    uint32_t const t0 = time_us();
    PROBE(PIN_OP, true);
    op_begin();
    for (uint16_t i = 0U; i < OP_BINS; ++i) { op_step(i); }
    PROBE(PIN_OP, false);
    ++c_ops;
    perf_add(ST_OP, time_us() - t0);
    log_put(EV_SPECTRUM, op_result());
    return true;
}

static void command(char const *l) {
    if (cli_common(l)) { return; }
    if (strcmp(l, "REPORT") == 0) { for (unsigned i = 0U; perf_line(i); ++i) { } uart_printf("END\r\n"); }
    else if (strcmp(l, "CAPTURE") == 0) { op_request = true; uart_printf("OK\r\n"); }
    else if (strcmp(l, "LOG") == 0) {
        for (uint8_t i = 0U; i < JR_SLOTS; ++i) {
            rec_t r; uint8_t const a = (uint8_t)(JR_BASE + 8U * i);
            if (bus_xfer(RTC_ADDR7, &a, 1U, (uint8_t *)&r, 8U)) { uart_printf("REC seq=%u code=%u arg=%u t_ms=%lu crc=%s\r\n", r.seq, r.code, r.arg, (unsigned long)r.t_ms, rec_valid(&r) ? "ok" : "bad"); }
        }
    }
    else if (strcmp(l, "BUSTEST") == 0) {
        uint8_t b[9] = { JR_BASE, 0x11U, 0x22U, 0x00U, 0x44U, 0x55U, 0x66U, 0x77U, 0x88U }, v[8] = {0}, r = 0x75U, id = 0U, raw[6] = {0};
        bool const w = bus_xfer(RTC_ADDR7, b, 9U, NULL, 0U), q = bus_xfer(RTC_ADDR7, b, 1U, v, 8U);
        bool const m = bus_xfer(MPU_ADDR7, &r, 1U, &id, 1U);
        uint8_t const wk[2] = { 0x6BU, 0U }; bool const k = bus_xfer(MPU_ADDR7, wk, 2U, NULL, 0U);
        r = 0x3BU; bool const a = bus_xfer(MPU_ADDR7, &r, 1U, raw, 6U);
        uart_printf("NV %d %d %02x%02x%02x%02x%02x%02x%02x%02x\r\n", w, q, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
        r = 0x6BU; uint8_t pw = 0xEEU; (void)bus_xfer(MPU_ADDR7, &r, 1U, &pw, 1U); uart_printf("PWR=%02x\r\n", pw);
        uart_printf("MPU id=%d %02x wake=%d rd=%d %02x%02x%02x%02x%02x%02x\r\n", m, id, k, a, raw[0], raw[1], raw[2], raw[3], raw[4], raw[5]);
    }
    else if (strcmp(l, "CRASH") == 0) {
        rec_t r; uint8_t b[5]; rec_seal(&r, EV_TEST, 0U); b[0] = jr_slot(&r); memcpy(&b[1], &r, 4U);
        (void)bus_xfer(RTC_ADDR7, b, 5U, NULL, 0U); NVIC_SystemReset();
    }
    else if (*l != '\0') { uart_printf("ERR unknown\r\n"); }
}
static bool cmd_task(void) {
    static char line[32]; static uint8_t len, nl;
    bool worked = false;
    while (rx_t != rx_h) {
        char const c = (char)rxb[rx_t];
        rx_t = (rx_t + 1U) & (RXN - 1U);
        worked = true;
        if ((c == '\n') || (c == '\r')) {
            line[len] = '\0'; len = 0U;
            command(line);
            if (c == '\n') { if (strcmp(line, "PING") == 0) { perf_add(ST_CMD, time_us() - nl_t[nl & 31U]); } ++nl; }
            break;
        }
        if (len < sizeof(line) - 1U) { line[len++] = c; }
    }
    return worked;
}

int main(void) {
    stack_paint();
    board_init();
    NVIC_EnableIRQ(USART2_IRQn);
    USART2->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
    NVIC_EnableIRQ(EXTI4_15_IRQn);
    banner("lab3");
    (void)jr_boot_scan();
    perf_reset();
    for (;;) {
        uint32_t const t0 = time_us();
        bool w = sensor_task();
        w |= button_task();
        w |= cmd_task();
        w |= logger_task();
        w |= op_task();
        if (w) { uint32_t const d = time_us() - t0; perf_add(ST_LOOP, d); c_busy_us += d; }
    }
}
