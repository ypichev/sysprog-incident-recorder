#include "aos.h"
#include "board.h"
#include "perf.h"
#include <string.h>
Q_DEFINE_THIS_FILE
typedef struct { QActive super; QTimeEvt te; QEQueue wait; QEvtPtr waitSto[6]; BusReq cur; uint8_t rx[8], hard; bool told; } Bus;
static Bus inst;
QActive * const AO_Bus = &inst.super;
static QState Bus_initial(Bus * const me, void const * const par);
static QState Bus_idle(Bus * const me, QEvt const * const e);
static QState Bus_busy(Bus * const me, QEvt const * const e);
static QState Bus_fault(Bus * const me, QEvt const * const e);

void bus_request(QActive *from, uint8_t addr, uint8_t const *tx, uint8_t ntx, uint8_t nrx) {
    BusReq * const r = Q_NEW(BusReq, BUS_REQ_SIG);
    r->from = from; r->t_req = time_us(); r->addr = addr; r->ntx = ntx; r->nrx = nrx;
    memcpy(r->tx, tx, ntx);
    QACTIVE_POST(AO_Bus, &r->super, from);
}
static void reply(Bus * const me, QActive *to, bool ok) {
    BusDone * const d = Q_NEW(BusDone, BUS_DONE_SIG);
    d->ok = ok;
    memcpy(d->rx, me->rx, sizeof(d->rx));
    QACTIVE_POST(to, &d->super, &me->super);
}
void Bus_ctor(void) {
    QActive_ctor(&inst.super, Q_STATE_CAST(&Bus_initial));
    QTimeEvt_ctorX(&inst.te, &inst.super, TICK_SIG, 0U);
    QEQueue_init(&inst.wait, inst.waitSto, Q_DIM(inst.waitSto));
}
static QState Bus_initial(Bus * const me, void const * const par) { (void)par; return Q_TRAN(&Bus_idle); }
static QState Bus_idle(Bus * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: (void)QActive_recall(&me->super, &me->wait); return Q_HANDLED();
        case BUS_REQ_SIG: {
            me->cur = *Q_EVT_CAST(BusReq);
            if (me->cur.from == AO_Sensor) { perf_add(ST_BUSWAIT, time_us() - me->cur.t_req); }
            if ((bad & BAD_BUS_WAITS) != 0U) { bsp_block(5U); }
            if (bus_start(me->cur.addr, me->cur.tx, me->cur.ntx, me->rx, me->cur.nrx)) { return Q_TRAN(&Bus_busy); }
            reply(me, me->cur.from, false);
            if (++me->hard >= 3U) { return Q_TRAN(&Bus_fault); }
            (void)QActive_recall(&me->super, &me->wait);
            return Q_HANDLED();
        }
        default: return Q_SUPER(&QHsm_top);  /* late BUS_OK / BUS_ERR end here */
    }
}
static QState Bus_busy(Bus * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: QTimeEvt_armX(&me->te, MS(10U) + 1U, 0U); return Q_HANDLED();
        case Q_EXIT_SIG: (void)QTimeEvt_disarm(&me->te); return Q_HANDLED();
        case BUS_REQ_SIG:
            if (!QActive_defer(&me->super, &me->wait, e)) { reply(me, Q_EVT_CAST(BusReq)->from, false); }
            return Q_HANDLED();
        case BUS_OK_SIG: me->hard = 0U; me->told = false; reply(me, me->cur.from, true); return Q_TRAN(&Bus_idle);
        case BUS_ERR_SIG: reply(me, me->cur.from, false); return Q_TRAN(&Bus_idle);
        case TICK_SIG:
            bus_recover();
            reply(me, me->cur.from, false);
            if (++me->hard >= 3U) { return Q_TRAN(&Bus_fault); }
            return Q_TRAN(&Bus_idle);
        default: return Q_SUPER(&QHsm_top);
    }
}
static QState Bus_fault(Bus * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG:
            QTimeEvt_armX(&me->te, MS(100U), 0U);
            (void)QActive_recall(&me->super, &me->wait);
            if (!me->told) { me->told = true; (void)note(AO_Console, EVT_SIG, 'B', 0U, 1U); }
            return Q_HANDLED();
        case Q_EXIT_SIG: (void)QTimeEvt_disarm(&me->te); return Q_HANDLED();
        case BUS_REQ_SIG:
            reply(me, Q_EVT_CAST(BusReq)->from, false);
            (void)QActive_recall(&me->super, &me->wait);
            return Q_HANDLED();
        case TICK_SIG: bus_recover(); me->hard = 2U; return Q_TRAN(&Bus_idle);
        default: return Q_SUPER(&QHsm_top);
    }
}
