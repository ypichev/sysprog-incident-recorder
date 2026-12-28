#include "aos.h"
#include "app.h"
#include "board.h"
#include "perf.h"
#ifndef BIG_POOL
#define BIG_POOL 8U
#endif
#ifndef STK_LOGGER
#define STK_LOGGER 150U
#endif
void bsp_register(QActive *ao, char const *name, uint8_t len);
uint32_t calib0;
static QF_MPOOL_EL(NoteEvt) smallSto[20];
static QF_MPOOL_EL(BusReq)  bigSto[BIG_POOL];
uint8_t const bsp_pool_len[2] = { Q_DIM(smallSto), Q_DIM(bigSto) };
#define AO_START(ao_, prio_, qlen_, words_) do { \
    static QEvtPtr qs[qlen_]; static StackType_t stk[words_]; \
    QActive_setAttr(AO_##ao_, TASK_NAME_ATTR, #ao_); \
    QActive_start(AO_##ao_, (prio_), qs, (qlen_), stk, sizeof(stk), NULL); \
    bsp_register(AO_##ao_, #ao_, (qlen_)); } while (false)

int main(void) {
    stack_paint();
    board_init();
    NVIC_EnableIRQ(USART2_IRQn);
    banner("lab5");
    calib0 = cpu_calib_us();
    (void)jr_boot_scan();
    perf_reset();
    QF_init();
    QF_poolInit(smallSto, sizeof(smallSto), sizeof(smallSto[0]));
    QF_poolInit(bigSto, sizeof(bigSto), sizeof(bigSto[0]));
    Bus_ctor(); Sensor_ctor(); Controller_ctor(); Console_ctor(); Logger_ctor(); Capture_ctor();
    AO_START(Bus,        PR_BUS,        8U, 145U);
    AO_START(Sensor,     PR_SENSOR,     4U, 130U);
    AO_START(Controller, PR_CONTROLLER, 8U, 140U);
    AO_START(Console,    PR_CONSOLE,    8U, 215U);
    AO_START(Logger,     PR_LOGGER,     8U, STK_LOGGER);
    AO_START(Capture,    PR_CAPTURE,    4U, 130U);
    return QF_run();
}
