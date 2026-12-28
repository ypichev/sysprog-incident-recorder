#include "aos.h"
#include "app.h"
#include "board.h"
#include "cli.h"
#include "perf.h"
#include <stdlib.h>
#include <string.h>
#define ROOM 160U  /* free bytes needed to print a line */
typedef struct { QActive super; QTimeEvt te, tx; char line[32]; uint8_t len, slot; uint16_t i, n; char what; } Console;
static Console inst;
QActive * const AO_Console = &inst.super;
static QEvt const nextEvt = QEVT_INITIALIZER(NEXT_SIG);
static QState Console_initial(Console * const me, void const * const par);
static QState Console_on(Console * const me, QEvt const * const e);
static QState Console_ready(Console * const me, QEvt const * const e);
static QState Console_reporting(Console * const me, QEvt const * const e);
static QState Console_listing(Console * const me, QEvt const * const e);
static QState Console_testing(Console * const me, QEvt const * const e);
void Console_ctor(void) {
    QActive_ctor(&inst.super, Q_STATE_CAST(&Console_initial));
    QTimeEvt_ctorX(&inst.te, &inst.super, TICK_SIG, 0U);
    QTimeEvt_ctorX(&inst.tx, &inst.super, TXWAIT_SIG, 0U);
}
static QState Console_initial(Console * const me, void const * const par) { (void)par; return Q_TRAN(&Console_ready); }
static void again(Console * const me) { QACTIVE_POST(&me->super, &nextEvt, me); }
static void later(Console * const me) { (void)QTimeEvt_disarm(&me->tx); QTimeEvt_armX(&me->tx, MS(2U), 0U); }

static QState Console_on(Console * const me, QEvt const * const e) {
    (void)me;
    if (e->sig == EVT_SIG) {
        uint8_t const c = Q_EVT_CAST(NoteEvt)->code;
        char const *const n = (c == EV_SHOCK) ? "shock" : (c == EV_LIGHT) ? "light" : (c == EV_SENSOR_LOST) ? "sensor_lost" : (c == EV_SENSOR_OK) ? "sensor_ok" : "bus_fault";
        if (uart_tx_free() < ROOM) { ++bsp_lost_lines; }
        else { uart_printf("EVT t_us=%lu name=%s\r\n", (unsigned long)time_us(), n); }
        return Q_HANDLED();
    }
    return Q_SUPER(&QHsm_top);
}
static QState test(Console * const me, char const *t) {
    static QEvt const flood = QEVT_INITIALIZER(FLOOD_SIG);
    perf_reset();
    me->i = 0U; me->n = 0U; me->what = 'R';
    if (strcmp(t, "INV") == 0) { test_inv = true; (void)note(AO_Logger, LOG_SIG, EV_TEST, 0U, 1U); me->n = 60U; return Q_TRAN(&Console_testing); }
    if (strcmp(t, "STARVE") == 0) { QACTIVE_POST(AO_Controller, &flood, me); return Q_TRAN(&Console_testing); }
    if (strcmp(t, "QUEUE") == 0) {
        unsigned s = 0U;
        for (unsigned i = 0U; i < 50U; ++i) { if (note(AO_Logger, LOG_SIG, EV_TEST, (uint8_t)i, 1U)) { ++s; } else { ++c_loglost; } }
        uart_printf("QUEUE sent=50 accepted=%u lost=%u len=8\r\n", s, 50U - s);
        return Q_TRAN(&Console_testing);
    }
    if (strcmp(t, "QSTRICT") == 0) { static QEvt const x = QEVT_INITIALIZER(ECHO_SIG); for (;;) { QACTIVE_POST(AO_Logger, &x, me); } }
    if (strcmp(t, "COST") == 0) {
        for (unsigned i = 0U; i < 50U; ++i) { static TimeEvt ev = { QEVT_INITIALIZER(ECHO_SIG), 0U }; ev.t = time_us(); QACTIVE_POST(AO_Controller, &ev.super, me); }
        bsp_tick_cost();
        return Q_TRAN(&Console_reporting);
    }
    uart_printf("ERR test\r\n");
    return Q_HANDLED();
}
static QState command(Console * const me, char const *l) {
    if (cli_common(l)) {
        if (strncmp(l, "RUN S3", 6) == 0) { static QEvt const c = QEVT_INITIALIZER(CAPTURE_SIG); QACTIVE_POST(AO_Controller, &c, me); }
        return Q_HANDLED();
    }
    me->i = 0U;
    if (strcmp(l, "REPORT") == 0) { me->what = 'R'; return Q_TRAN(&Console_reporting); }
    if (strcmp(l, "TASKS") == 0) { me->what = 'T'; return Q_TRAN(&Console_reporting); }
    if (strcmp(l, "QSTAT") == 0) { me->what = 'Q'; return Q_TRAN(&Console_reporting); }
    if (strcmp(l, "TRACE") == 0) { me->what = 'S'; return Q_TRAN(&Console_reporting); }
    if (strcmp(l, "TRACE ARM") == 0) { bsp_trace(true); uart_printf("OK\r\n"); return Q_HANDLED(); }
    if (strcmp(l, "LOG") == 0) { return Q_TRAN(&Console_listing); }
    if (strncmp(l, "TEST ", 5) == 0) { return test(me, l + 5); }
    if (strncmp(l, "BAD ", 4) == 0) { bad = (uint8_t)atoi(l + 4); uart_printf("OK bad=%u\r\n", bad); return Q_HANDLED(); }
    if (strcmp(l, "CAPTURE") == 0) { static QEvt const c = QEVT_INITIALIZER(CAPTURE_SIG); QACTIVE_POST(AO_Controller, &c, me); uart_printf("OK\r\n"); return Q_HANDLED(); }
    if (*l != '\0') { uart_printf("ERR unknown\r\n"); }
    return Q_HANDLED();
}
static QState Console_ready(Console * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: again(me); return Q_HANDLED();
        case RX_SIG: bsp_rx_rearm();  /* fall through */
        case NEXT_SIG:  /* fall through */
        case TXWAIT_SIG: {
            char c;
            if (uart_tx_free() < ROOM) { later(me); return Q_HANDLED(); }
            while (bsp_rx_get(&c)) {
                if ((c != '\n') && (c != '\r')) { if (me->len < sizeof(me->line) - 1U) { me->line[me->len++] = c; } continue; }
                me->line[me->len] = '\0'; me->len = 0U;
                QState const r = command(me, me->line);
                if (c == '\n') { uint32_t const t = bsp_nl_time(); if (strcmp(me->line, "PING") == 0) { perf_add(ST_CMD, time_us() - t); } }
                if (r == Q_HANDLED()) { again(me); }
                return r;
            }
            return Q_HANDLED();
        }
        default: return Q_SUPER(&Console_on);
    }
}
static bool line(Console * const me) {
    unsigned const i = me->i++;
    if (me->what == 'S') { return bsp_trace_line(i); }
    if (me->what == 'T') { return bsp_task_line(i); }
    if (me->what == 'Q') { return bsp_queue_line(i); }
    if (i < ST_N + 2U) { (void)perf_line(i); return true; }
    unsigned const k = i - (ST_N + 2U);
    return (k < 7U) ? bsp_task_line(k) : bsp_queue_line(k - 7U);
}
static QState Console_reporting(Console * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: again(me); return Q_HANDLED();
        case NEXT_SIG:  /* fall through */
        case TXWAIT_SIG:
            if (uart_tx_free() < ROOM) { later(me); return Q_HANDLED(); }
            if (line(me)) { again(me); return Q_HANDLED(); }
            uart_printf("END\r\n");
            return Q_TRAN(&Console_ready);
        case RX_SIG: bsp_rx_rearm(); return Q_HANDLED();
        default: return Q_SUPER(&Console_on);
    }
}
static QState Console_listing(Console * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: me->slot = JR_BASE; bus_request(&me->super, RTC_ADDR7, &me->slot, 1U, 8U); return Q_HANDLED();
        case BUS_DONE_SIG: {
            rec_t r;
            memcpy(&r, Q_EVT_CAST(BusDone)->rx, 8U);
            if (!Q_EVT_CAST(BusDone)->ok) { uart_printf("REC error\r\n"); }
            else { uart_printf("REC seq=%u code=%u arg=%u t_ms=%lu crc=%s\r\n", r.seq, r.code, r.arg, (unsigned long)r.t_ms, rec_valid(&r) ? "ok" : "bad"); }
            me->slot += 8U;
            if (me->slot >= JR_BASE + 8U * JR_SLOTS) { return Q_TRAN(&Console_ready); }
            bus_request(&me->super, RTC_ADDR7, &me->slot, 1U, 8U);
            return Q_HANDLED();
        }
        case RX_SIG: bsp_rx_rearm(); return Q_HANDLED();
        default: return Q_SUPER(&Console_on);
    }
}

static QState Console_testing(Console * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: QTimeEvt_armX(&me->te, (me->n != 0U) ? MS(7U) : MS(500U), 0U); return Q_HANDLED();
        case Q_EXIT_SIG: (void)QTimeEvt_disarm(&me->te); return Q_HANDLED();
        case TICK_SIG:
            if (me->n == 0U) { test_inv = false; me->i = 0U; return Q_TRAN(&Console_reporting); }
            bsp_spin(25000U);
            if (--me->n == 0U) { test_inv = false; }
            QTimeEvt_armX(&me->te, MS(7U), 0U);
            return Q_HANDLED();
        case RX_SIG: bsp_rx_rearm(); return Q_HANDLED();
        default: return Q_SUPER(&Console_on);
    }
}
