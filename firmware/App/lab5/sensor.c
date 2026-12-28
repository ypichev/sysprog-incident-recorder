#include "aos.h"
#include "app.h"
#include "board.h"
#include "perf.h"
typedef struct { QActive super; QTimeEvt te, light; uint32_t t0; uint8_t step, fails, skip; bool wait, was_lost; } Sensor;
static Sensor inst;
QActive * const AO_Sensor = &inst.super;
static QState Sensor_initial(Sensor * const me, void const * const par);
static QState Sensor_watching(Sensor * const me, QEvt const * const e);
static QState Sensor_starting(Sensor * const me, QEvt const * const e);
static QState Sensor_active(Sensor * const me, QEvt const * const e);
static QState Sensor_lost(Sensor * const me, QEvt const * const e);

void Sensor_ctor(void) {
    QActive_ctor(&inst.super, Q_STATE_CAST(&Sensor_initial));
    QTimeEvt_ctorX(&inst.te, &inst.super, TICK_SIG, 0U);
    QTimeEvt_ctorX(&inst.light, &inst.super, LIGHT_SIG, 0U);
}
static void incident(uint8_t code, uint8_t arg) { (void)note(AO_Controller, INCIDENT_SIG, code, arg, 1U); }
static QState Sensor_initial(Sensor * const me, void const * const par) {
    (void)par;
    QTimeEvt_armX(&me->te, MS(SENSOR_PERIOD_MS), MS(SENSOR_PERIOD_MS));
    QTimeEvt_armX(&me->light, MS(SENSOR_PERIOD_MS * LIGHT_DIV) + 1U, MS(SENSOR_PERIOD_MS * LIGHT_DIV));
    return Q_TRAN(&Sensor_starting);
}

static QState Sensor_watching(Sensor * const me, QEvt const * const e) {
    if (e->sig == LIGHT_SIG) {
        uint16_t const v = light_read();
        if (detect_light(v) != 0U) { incident(EV_LIGHT, (uint8_t)(v >> 4)); }
        if ((bad & BAD_CTRL_BUSY) != 0U) { (void)note(AO_Controller, WORK_SIG, 0U, 0U, 1U); }
        return Q_HANDLED();
    }
    return Q_SUPER(&QHsm_top);
}

static void ask(Sensor * const me) {
    static uint8_t const who = 0x75U, wake[2] = { 0x6BU, 0x00U };
    me->wait = true;
    if (me->step == 0U) { bus_request(&me->super, MPU_ADDR7, &who, 1U, 1U); }
    else if (me->step == 1U) { bus_request(&me->super, MPU_ADDR7, wake, 2U, 0U); }
    else { bus_request(&me->super, MPU_ADDR7, wake, 1U, 1U); }
}
static QState Sensor_starting(Sensor * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG: me->step = 0U; me->wait = false; return Q_HANDLED();
        case TICK_SIG: if (!me->wait) { ask(me); } return Q_HANDLED();
        case BUS_DONE_SIG: {
            BusDone const * const d = Q_EVT_CAST(BusDone);
            me->wait = false;
            /* Wokwi: NACK on wake-up write */
            bool const ok = (me->step == 0U) ? (d->ok && (d->rx[0] == 0x68U)) :
                            (me->step == 1U) ? true : (d->ok && ((d->rx[0] & 0x40U) == 0U));
            if (!ok) { ++c_bus_err; return Q_TRAN(&Sensor_lost); }
            if (++me->step == 3U) { return Q_TRAN(&Sensor_active); }
            ask(me);
            return Q_HANDLED();
        }
        default: return Q_SUPER(&Sensor_watching);
    }
}
static QState Sensor_active(Sensor * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG:
            me->fails = 0U; me->wait = false;
            if (me->was_lost) { me->was_lost = false; incident(EV_SENSOR_OK, 0U); }
            return Q_HANDLED();
        case TICK_SIG:
            jitter_mark();
            if (me->wait) { return Q_HANDLED(); }  /* previous answer is late: skip */
            PROBE(PIN_SENSOR, true);
            me->t0 = time_us(); me->wait = true;
            bus_request(&me->super, MPU_ADDR7, &mpu_reg_accel, 1U, 6U);
            return Q_HANDLED();
        case BUS_DONE_SIG: {
            BusDone const * const d = Q_EVT_CAST(BusDone);
            me->wait = false;
            if (d->ok) {
                sample_t const s = mpu_parse(d->rx);
                if (boot_first_us == 0U) { boot_first_us = time_us(); }
                me->fails = 0U;
                win_push(&s);
                if (detect_shock(&s) != 0U) { incident(EV_SHOCK, 0U); }
            } else { ++c_bus_err; ++me->fails; }
            PROBE(PIN_SENSOR, false);
            perf_add(ST_SENSOR, time_us() - me->t0);
            return (me->fails >= 3U) ? Q_TRAN(&Sensor_lost) : Q_HANDLED();
        }
        default: return Q_SUPER(&Sensor_watching);
    }
}
static QState Sensor_lost(Sensor * const me, QEvt const * const e) {
    switch (e->sig) {
        case Q_ENTRY_SIG:
            me->skip = 0U;
            if (!me->was_lost) { me->was_lost = true; incident(EV_SENSOR_LOST, 0U); }
            return Q_HANDLED();
        case TICK_SIG: return (++me->skip >= 10U) ? Q_TRAN(&Sensor_starting) : Q_HANDLED();  /* 100 ms */
        default: return Q_SUPER(&Sensor_watching);
    }
}
