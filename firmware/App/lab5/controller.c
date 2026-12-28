#include "aos.h"
#include "app.h"
#include "board.h"
#include "perf.h"
#ifndef OP_TIMEOUT_MS
#define OP_TIMEOUT_MS 1000U
#endif
typedef struct { QActive super; QTimeEvt te; uint8_t job; bool again; } Controller;
static Controller inst;
QActive * const AO_Controller = &inst.super;
static uint32_t flood_end;
static QState Controller_initial(Controller * const me, void const * const par);
static QState Controller_on(Controller * const me, QEvt const * const e);
static QState Controller_idle(Controller * const me, QEvt const * const e);
static QState Controller_capturing(Controller * const me, QEvt const * const e);

void Controller_ctor(void) {
    QActive_ctor(&inst.super, Q_STATE_CAST(&Controller_initial));
    QTimeEvt_ctorX(&inst.te, &inst.super, OP_TIMEOUT_SIG, 0U);
}
static void log_event(uint8_t code, uint8_t arg) { if (!note(AO_Logger, LOG_SIG, code, arg, 1U)) { ++c_loglost; } }
static void react(void) {
    PROBE(PIN_REACT, true);
    perf_add(ST_BTN, time_us() - bsp_btn_time());
    ++c_btn;
    HAL_GPIO_TogglePin(PIN_LED);
    log_event(EV_BUTTON, 0U);
    PROBE(PIN_REACT, false);
}
static QState Controller_initial(Controller * const me, void const * const par) { (void)par; return Q_TRAN(&Controller_idle); }
static QState Controller_on(Controller * const me, QEvt const * const e) {
    static QEvt const flood = QEVT_INITIALIZER(FLOOD_SIG);
    switch (e->sig) {
        case INCIDENT_SIG: {
            NoteEvt const * const n = Q_EVT_CAST(NoteEvt);
            log_event(n->code, n->arg);
            (void)note(AO_Console, EVT_SIG, n->code, 0U, 1U);
            return Q_HANDLED();
        }
        case OP_DONE_SIG: ++bsp_late; return Q_HANDLED();  /* cancelled job */
        case WORK_SIG: bsp_spin(30000U); return Q_HANDLED();
        case ECHO_SIG: perf_add(ST_LOOP, time_us() - ((TimeEvt const *)e)->t); return Q_HANDLED();
        case FLOOD_SIG:
            if (flood_end == 0U) { flood_end = time_us() + 2000000U; }
            if ((int32_t)(flood_end - time_us()) > 0) { QACTIVE_POST(&me->super, &flood, me); } else { flood_end = 0U; }
            return Q_HANDLED();
        default: return Q_SUPER(&QHsm_top);
    }
}
static QState Controller_idle(Controller * const me, QEvt const * const e) {
    switch (e->sig) {
        case BUTTON_SIG: react(); return Q_TRAN(&Controller_capturing);
        case CAPTURE_SIG: return Q_TRAN(&Controller_capturing);
        case INCIDENT_SIG:
            (void)Controller_on(me, e);
            return (Q_EVT_CAST(NoteEvt)->code == EV_SHOCK) ? Q_TRAN(&Controller_capturing) : Q_HANDLED();
        default: return Q_SUPER(&Controller_on);
    }
}
static QState Controller_capturing(Controller * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG:
            me->again = false; ++me->job;
            QTimeEvt_armX(&me->te, ((bad & BAD_SHORT_TIMEOUT) != 0U) ? MS(50U) : MS(OP_TIMEOUT_MS), 0U);
            (void)note(AO_Capture, OP_START_SIG, me->job, 0U, 0U);
            return Q_HANDLED();
        case Q_EXIT_SIG: (void)QTimeEvt_disarm(&me->te); return Q_HANDLED();
        case BUTTON_SIG: react(); me->again = true; return Q_HANDLED();
        case CAPTURE_SIG: me->again = true; return Q_HANDLED();
        case OP_DONE_SIG: {
            NoteEvt const * const n = Q_EVT_CAST(NoteEvt);
            if (n->code != me->job) { break; }  /* old job */
            log_event(EV_SPECTRUM, n->arg);
            return (me->again || scen_op_loop) ? Q_TRAN(&Controller_capturing) : Q_TRAN(&Controller_idle);
        }
        case OP_TIMEOUT_SIG: {
            TimeEvt * const c = Q_NEW(TimeEvt, OP_CANCEL_SIG);
            c->t = time_us();
            QACTIVE_POST(AO_Capture, &c->super, me);
            ++bsp_timeouts;
            return Q_TRAN(&Controller_idle);
        }
        default: break;
    }
    return Q_SUPER(&Controller_on);
}
