#include "aos.h"
#include "app.h"
#include "board.h"
#include "perf.h"
#ifndef CHUNK
#define CHUNK 4U
#endif
typedef struct { QActive super; uint32_t t0; uint16_t bin; uint8_t job; bool queued; } Capture;
static Capture inst;
QActive * const AO_Capture = &inst.super;
static QEvt const stepEvt = QEVT_INITIALIZER(OP_STEP_SIG);
static QState Capture_initial(Capture * const me, void const * const par);
static QState Capture_idle(Capture * const me, QEvt const * const e);
static QState Capture_running(Capture * const me, QEvt const * const e);
void Capture_ctor(void) { QActive_ctor(&inst.super, Q_STATE_CAST(&Capture_initial)); }
static void next(Capture * const me) { if (!me->queued) { me->queued = true; QACTIVE_POST(&me->super, &stepEvt, me); } }
static QState Capture_initial(Capture * const me, void const * const par) { (void)par; return Q_TRAN(&Capture_idle); }
static QState Capture_idle(Capture * const me, QEvt const * const e) {
    switch (e->sig) {
        case OP_START_SIG: me->job = Q_EVT_CAST(NoteEvt)->code; return Q_TRAN(&Capture_running);
        case OP_CANCEL_SIG: {
            uint32_t const d = time_us() - Q_EVT_CAST(TimeEvt)->t;
            if (d > bsp_cancel_max) { bsp_cancel_max = d; }
            return Q_HANDLED();
        }
        case OP_STEP_SIG: me->queued = false; return Q_HANDLED();
        default: return Q_SUPER(&QHsm_top);
    }
}
static QState Capture_running(Capture * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: me->t0 = time_us(); me->bin = 0U; PROBE(PIN_OP, true); op_begin(); next(me); return Q_HANDLED();
        case Q_EXIT_SIG: PROBE(PIN_OP, false); return Q_HANDLED();
        case OP_STEP_SIG:
            me->queued = false;

            do { op_step(me->bin++); } while ((((bad & BAD_ONE_STEP) != 0U) || ((me->bin % CHUNK) != 0U)) && (me->bin < OP_BINS));
            if (me->bin < OP_BINS) { next(me); return Q_HANDLED(); }
            ++c_ops;
            perf_add(ST_OP, time_us() - me->t0);
            (void)note(AO_Controller, OP_DONE_SIG, me->job, op_result(), 0U);
            return Q_TRAN(&Capture_idle);
        case OP_CANCEL_SIG: {
            uint32_t const d = time_us() - Q_EVT_CAST(TimeEvt)->t;
            if (d > bsp_cancel_max) { bsp_cancel_max = d; }
            return Q_TRAN(&Capture_idle);
        }
        default: return Q_SUPER(&QHsm_top);
    }
}
