#include "aos.h"
#include "app.h"
#include "board.h"
#include "perf.h"
#include <string.h>
typedef struct { QActive super; QEQueue wait; QEvtPtr waitSto[8]; rec_t rec; uint32_t t0; uint8_t tries; } Logger;
static Logger inst;
QActive * const AO_Logger = &inst.super;
static QState Logger_initial(Logger * const me, void const * const par);
static QState Logger_idle(Logger * const me, QEvt const * const e);
static QState Logger_storing(Logger * const me, QEvt const * const e);
static QState Logger_writing(Logger * const me, QEvt const * const e);
static QState Logger_verifying(Logger * const me, QEvt const * const e);
void Logger_ctor(void) {
    QActive_ctor(&inst.super, Q_STATE_CAST(&Logger_initial));
    QEQueue_init(&inst.wait, inst.waitSto, Q_DIM(inst.waitSto));
}
uint32_t Logger_deferMin(void) { return inst.wait.nMin; }
static QState Logger_initial(Logger * const me, void const * const par) { (void)par; return Q_TRAN(&Logger_idle); }
static QState Logger_idle(Logger * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: (void)QActive_recall(&me->super, &me->wait); return Q_HANDLED();
        case LOG_SIG:
            me->t0 = time_us(); me->tries = 0U;
            rec_seal(&me->rec, Q_EVT_CAST(NoteEvt)->code, Q_EVT_CAST(NoteEvt)->arg);
            if (test_inv) { (void)note(&me->super, LOG_SIG, EV_TEST, 0U, 1U); }
            return Q_TRAN(&Logger_writing);
        default: return Q_SUPER(&QHsm_top);
    }
}

static QState Logger_storing(Logger * const me, QEvt const * const e) {
    if (e->sig == LOG_SIG) {
        if (QEQueue_getFree(&me->wait) == 0U) { ++c_loglost; }
        else { (void)QActive_defer(&me->super, &me->wait, e); }
        return Q_HANDLED();
    }
    return Q_SUPER(&QHsm_top);
}
static QState failed(Logger * const me) {
    ++c_bus_err;
    if (++me->tries < 3U) { return Q_TRAN(&Logger_writing); }
    ++c_loglost;
    return Q_TRAN(&Logger_idle);
}
static QState Logger_writing(Logger * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: {
            uint8_t b[9];
            b[0] = jr_slot(&me->rec); memcpy(&b[1], &me->rec, 8U);
            bus_request(&me->super, RTC_ADDR7, b, 9U, 0U);
            return Q_HANDLED();
        }
        case BUS_DONE_SIG:
            if ((bad & BAD_LOGGER_BLOCKS) != 0U) { bsp_block(20U); }
            return Q_EVT_CAST(BusDone)->ok ? Q_TRAN(&Logger_verifying) : failed(me);
        default: return Q_SUPER(&Logger_storing);
    }
}
static QState Logger_verifying(Logger * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: { uint8_t const a = jr_slot(&me->rec); bus_request(&me->super, RTC_ADDR7, &a, 1U, 8U); return Q_HANDLED(); }
        case BUS_DONE_SIG:
            if (!Q_EVT_CAST(BusDone)->ok || (memcmp(Q_EVT_CAST(BusDone)->rx, &me->rec, 8U) != 0)) { return failed(me); }
            ++c_logs;
            perf_add(ST_LOG, time_us() - me->t0);
            return Q_TRAN(&Logger_idle);
        default: return Q_SUPER(&Logger_storing);
    }
}
