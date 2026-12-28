#include "aos.h"
#include "app.h"
#include "board.h"
#include "perf.h"
volatile uint32_t bsp_lost_btn, bsp_lost_lines, bsp_late, bsp_timeouts, bsp_cancel_max;
volatile uint8_t bad;
volatile bool test_inv;

bool note(QActive *to, enum_t sig, uint8_t code, uint8_t arg, uint8_t margin) {
    NoteEvt *n;
    if (margin == 0U) { n = Q_NEW(NoteEvt, sig); n->code = code; n->arg = arg; QACTIVE_POST(to, &n->super, NULL); return true; }
    n = Q_NEW_X(NoteEvt, 2U, sig);
    if (n == NULL) { return false; }
    n->code = code; n->arg = arg;
    return QACTIVE_POST_X(to, &n->super, margin, NULL);
}

static volatile uint32_t btn_t, nl_t[32];
static volatile uint8_t nl_h, rx_h, rx_t;
static uint8_t nl_i;
static volatile bool rx_posted;
static char rx_b[128];
uint32_t bsp_btn_time(void) { return btn_t; }
uint32_t bsp_nl_time(void) { return nl_t[nl_i++ & 31U]; }
void app_rx_isr(uint8_t c) {
    static QEvt const rxEvt = QEVT_INITIALIZER(RX_SIG);
    uint8_t const h = (uint8_t)((rx_h + 1U) & 127U);
    if (h == rx_t) { ++c_rxlost; return; }
    rx_b[rx_h] = (char)c; rx_h = h;
    if (c == '\n') { nl_t[nl_h & 31U] = time_us(); ++nl_h; }
    if (!rx_posted && (c == '\n')) {
        BaseType_t woken = pdFALSE;
        rx_posted = true;
        QACTIVE_POST_FROM_ISR(AO_Console, &rxEvt, &woken, NULL);
        portYIELD_FROM_ISR(woken);
    }
}
void bsp_rx_rearm(void) { rx_posted = false; }
bool bsp_rx_get(char *c) {
    if (rx_t == rx_h) { return false; }
    *c = rx_b[rx_t]; rx_t = (uint8_t)((rx_t + 1U) & 127U);
    return true;
}
static volatile bool trc_arm;
#define TRN 64U
static struct { uint32_t t; char c; } trc[TRN];
static volatile uint32_t trc_n = TRN;
void app_button_isr(void) {
    static QEvt const btnEvt = QEVT_INITIALIZER(BUTTON_SIG);
    BaseType_t woken = pdFALSE;
    btn_t = time_us();
    if (trc_arm) { trc_arm = false; trc_n = 0U; }
    if (!QACTIVE_POST_X_FROM_ISR(AO_Controller, &btnEvt, 1U, &woken, NULL)) { ++bsp_lost_btn; }
    portYIELD_FROM_ISR(woken);
}
void bus_done_isr(bool ok) {
    static QEvt const okEvt = QEVT_INITIALIZER(BUS_OK_SIG), errEvt = QEVT_INITIALIZER(BUS_ERR_SIG);
    BaseType_t woken = pdFALSE;
    if (AO_Bus->eQueue == NULL) { return; }
    QACTIVE_POST_FROM_ISR(AO_Bus, ok ? &okEvt : &errEvt, &woken, NULL);
    portYIELD_FROM_ISR(woken);
}

void vApplicationTickHook(void) {
    BaseType_t woken = pdFALSE;
    QTIMEEVT_TICK_FROM_ISR(0U, &woken, NULL);
    portEND_SWITCHING_ISR(woken);
}
void rtos_assert(char const *f, int l) { uart_panic("assert", f, l); }
void vApplicationStackOverflowHook(TaskHandle_t t, char *name) { (void)t; uart_panic("stack_overflow", name, 0); }
Q_NORETURN Q_onError(char const * const module, int_t const id) { uart_panic("qp_error", module, id); }
void uart_wait_space(void) { vTaskDelay(1U); }
void QF_onStartup(void) {
    USART2->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
    NVIC_EnableIRQ(USART2_IRQn);
    NVIC_EnableIRQ(EXTI4_15_IRQn);
}
void QF_onCleanup(void) { }

void bsp_block(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
void bsp_spin(uint32_t us) { uint32_t const t = time_us(); while ((time_us() - t) < us) { } }

static struct { char const *name; QActive *ao; uint8_t len, max; } q[6];
void trace_queue_rx(void const *h, uint32_t waiting) {
    for (unsigned i = 0U; i < 6U; ++i) { if ((q[i].ao != NULL) && (q[i].ao->eQueue == h)) { if (waiting > q[i].max) { q[i].max = (uint8_t)waiting; } return; } }
}
void bsp_register(QActive *ao, char const *name, uint8_t len) {
    static uint8_t n;
    q[n].name = name; q[n].len = len; q[n].ao = ao; ++n;
}
bool bsp_queue_line(unsigned i) {
    if (i < 6U) { uart_printf("QUEUE %s max_used=%u/%u\r\n", q[i].name, q[i].max, q[i].len); }
    else if (i == 6U) { uart_printf("DEFER Logger min_free=%lu/9\r\n", (unsigned long)Logger_deferMin()); }
    else if (i < 9U) { extern uint8_t const bsp_pool_len[2]; uart_printf("POOL %u min_free=%u/%u\r\n", i - 6U, QF_getPoolMin(i - 6U), bsp_pool_len[i - 7U]); }
    else if (i == 9U) { extern volatile uint32_t ulSimLost; uart_printf("LOST lines=%lu buttons=%lu sim_switch=%lu\r\n", (unsigned long)bsp_lost_lines, (unsigned long)bsp_lost_btn, (unsigned long)ulSimLost); }
    else if (i == 10U) { uart_printf("OPCTL timeouts=%lu late=%lu cancel_max_us=%lu\r\n", (unsigned long)bsp_timeouts, (unsigned long)bsp_late, (unsigned long)bsp_cancel_max); }
    else { return false; }
    return true;
}
#define NT 7U
static TaskStatus_t st[NT];
static struct { UBaseType_t id; uint32_t run; } base[NT];
static uint32_t base_t;
void app_stats_reset(void) {
    bsp_lost_btn = bsp_lost_lines = bsp_late = bsp_timeouts = bsp_cancel_max = 0U;
    for (unsigned i = 0U; i < 6U; ++i) { q[i].max = 0U; }
    if (xTaskGetSchedulerState() == taskSCHEDULER_NOT_STARTED) { return; }
    UBaseType_t const n = uxTaskGetSystemState(st, NT, NULL);
    for (UBaseType_t i = 0U; i < n; ++i) { base[i].id = st[i].xTaskNumber; base[i].run = st[i].ulRunTimeCounter; }
    base_t = time_us();
}
bool bsp_task_line(unsigned i) {
    static uint32_t w;
    if (i >= NT) { return false; }
    if (i == 0U) { (void)uxTaskGetSystemState(st, NT, NULL); w = time_us() - base_t; }
    uint32_t r = st[i].ulRunTimeCounter;
    for (unsigned k = 0U; k < NT; ++k) { if (base[k].id == st[i].xTaskNumber) { r -= base[k].run; } }
    uint32_t const pm = (uint32_t)(((uint64_t)r * 1000U) / w);
    uart_printf("TASK name=%s prio=%lu run_us=%lu pct=%lu.%lu stack_free_words=%u\r\n", st[i].pcTaskName, (unsigned long)st[i].uxCurrentPriority,
        (unsigned long)r, (unsigned long)(pm / 10U), (unsigned long)(pm % 10U), (unsigned)st[i].usStackHighWaterMark);
    return true;
}
void trace_switch(char c, uint32_t prio) {
    (void)c;
    /* masks must not overlap: BR wins over BS in Wokwi */
    GPIOB->BSRR = ((~prio & 7U) << 19) | ((prio & 7U) << 3);
    if (trc_n < TRN) { trc[trc_n].t = time_us(); trc[trc_n].c = (char)('0' + prio); ++trc_n; }
}
void bsp_trace(bool arm) { trc_arm = arm; }
bool bsp_trace_line(unsigned i) {
    static uint32_t n;
    if (i == 0U) { n = trc_n; trc_n = TRN; }
    if (i >= n) { return false; }
    uart_printf("SW t_us=%lu task=%c\r\n", (unsigned long)(trc[i].t - trc[0].t), trc[i].c);
    return true;
}
extern uint32_t calib0;
/* longer run overflows the Sensor queue */
void bsp_tick_cost(void) {
    UBaseType_t const p = uxTaskPriorityGet(NULL);
    vTaskPrioritySet(NULL, configMAX_PRIORITIES - 1U);
    uint32_t const k0 = xTaskGetTickCount(), t0 = time_us();
    for (unsigned i = 0U; i < 2U; ++i) { (void)cpu_calib_us(); }
    uint32_t const d = time_us() - t0, k = xTaskGetTickCount() - k0;
    vTaskPrioritySet(NULL, p);
    uart_printf("COST loop_us=%lu clean_us=%lu ticks=%lu tick_cost_us=%lu\r\n", (unsigned long)d, (unsigned long)(2U * calib0), (unsigned long)k, (unsigned long)((d - 2U * calib0) / ((k != 0U) ? k : 1U)));
}
