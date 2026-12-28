/* Lab 4: FreeRTOS */
#include "app.h"
#include "board.h"
#include "cli.h"
#include "perf.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "stream_buffer.h"
#include <string.h>

#ifndef STK_LOGGER
#define STK_LOGGER 100U
#endif
enum { PR_OP = 1, PR_LOGGER, PR_CMD, PR_SENSOR, PR_EVENT };
typedef struct { uint8_t code, arg; } log_t;
static TaskHandle_t hEvent, hOp;
static QueueHandle_t qLog;
static SemaphoreHandle_t busMutex, busBinary, uartMutex;
static SemaphoreHandle_t volatile busLock;
static StreamBufferHandle_t sbRx;
static volatile uint32_t btn_t, nl_t[32], ctx_t0;
static volatile uint8_t nl_h;
static enum { T_NONE, T_STARVE, T_INV } volatile test;
static volatile bool started;
static uint32_t calib0;


void rtos_assert(char const *f, int l) { uart_panic("assert", f, l); }
void vApplicationStackOverflowHook(TaskHandle_t t, char *name) { (void)t; uart_panic("stack_overflow", name, 0); }
void vApplicationMallocFailedHook(void) { uart_panic("malloc_failed", "heap", (int)xPortGetFreeHeapSize()); }
void uart_lock(void) { if (started) { (void)xSemaphoreTake(uartMutex, portMAX_DELAY); } }
void uart_unlock(void) { if (started) { (void)xSemaphoreGive(uartMutex); } }
void uart_wait_space(void) { if (started) { vTaskDelay(1U); } }


static TaskHandle_t volatile hBus;
void bus_done_isr(bool ok) {
    BaseType_t woken = pdFALSE;
    (void)ok;
    if (hBus != NULL) { vTaskNotifyGiveIndexedFromISR(hBus, 1U, &woken); }
    portYIELD_FROM_ISR(woken);
}
void bus_wait_done(void) {
    if (!started) { bus_spin_done(); return; }
    (void)ulTaskNotifyTakeIndexed(1U, pdTRUE, pdMS_TO_TICKS(10U) + 1U);
}

static bool bus_take(TickType_t wait) {
    if (xSemaphoreTake(busLock, wait) != pdTRUE) { return false; }
    hBus = xTaskGetCurrentTaskHandle();
    (void)ulTaskNotifyTakeIndexed(1U, pdTRUE, 0U);
    return true;
}
static void bus_give(void) { (void)xSemaphoreGive(busLock); }


#define TRN 64U
static struct { uint32_t t; char c; } trc[TRN];
static volatile uint32_t trc_n = TRN;  /* TRN = stopped */
static volatile bool trc_arm;
static volatile uint32_t sw_n;
void trace_switch(char c, uint32_t prio) {
    ++sw_n;
    /* masks must not overlap: BR wins over BS in Wokwi */
    GPIOB->BSRR = ((~prio & 7U) << 19) | ((prio & 7U) << 3);
    if (trc_n < TRN) { trc[trc_n].t = time_us(); trc[trc_n].c = c; ++trc_n; }
}


void app_rx_isr(uint8_t c) {
    BaseType_t woken = pdFALSE;
    if (xStreamBufferSendFromISR(sbRx, &c, 1U, &woken) != 1U) { ++c_rxlost; }
    else if (c == '\n') { nl_t[nl_h & 31U] = time_us(); ++nl_h; }
    portYIELD_FROM_ISR(woken);
}
void app_button_isr(void) {
    BaseType_t woken = pdFALSE;
    btn_t = time_us();
    if (trc_arm) { trc_arm = false; trc_n = 0U; }
    vTaskNotifyGiveFromISR(hEvent, &woken);
    portYIELD_FROM_ISR(woken);
}
static bool log_put(uint8_t code, uint8_t arg) {
    log_t const l = { code, arg };
    if (xQueueSend(qLog, &l, 0U) != pdTRUE) { ++c_loglost; return false; }
    return true;
}
static void evt(char const *n) { uart_printf("EVT t_us=%lu name=%s\r\n", (unsigned long)time_us(), n); }


static void vEvent(void *arg) {
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (ctx_t0 != 0U) { uint32_t const d = time_us() - ctx_t0; ctx_t0 = 0U; perf_add(ST_LOOP, d); continue; }
        if (test == T_STARVE) { uint32_t const t = time_us(); while (time_us() - t < 2000000U) { } test = T_NONE; continue; }
        PROBE(PIN_REACT, true);
        perf_add(ST_BTN, time_us() - btn_t);
        ++c_btn;
        HAL_GPIO_TogglePin(PIN_LED);
        (void)log_put(EV_BUTTON, 0U);
        xTaskNotifyGive(hOp);
        PROBE(PIN_REACT, false);
    }
}

static bool locked_sample(uint8_t raw[6], bool ok) {
    uint32_t const t = time_us();
    if (!bus_take(pdMS_TO_TICKS(200U))) { return false; }
    perf_add(ST_BUSWAIT, time_us() - t);
    bool const r = (ok || mpu_start()) && bus_xfer(MPU_ADDR7, &mpu_reg_accel, 1U, raw, 6U);
    bus_give();
    return r;
}
static void vSensor(void *arg) {
    TickType_t last = xTaskGetTickCount();
    uint8_t fails = 0U, div = 0U;
    bool ok = false;
    (void)arg;
    for (;;) {
        uint8_t raw[6];
        vTaskDelayUntil(&last, pdMS_TO_TICKS(SENSOR_PERIOD_MS));
        uint32_t const now = time_us();
        jitter_mark();
        PROBE(PIN_SENSOR, true);
        if (locked_sample(raw, ok)) {
            sample_t const s = mpu_parse(raw);
            if (!ok) { ok = true; if (boot_first_us == 0U) { boot_first_us = time_us(); } else { evt("sensor_ok"); (void)log_put(EV_SENSOR_OK, 0U); } }
            fails = 0U;
            win_push(&s);
            if (detect_shock(&s) != 0U) { evt("shock"); (void)log_put(EV_SHOCK, 0U); xTaskNotifyGive(hOp); }
        } else {
            ++c_bus_err;
            if (fails < 3U) { if (++fails == 3U) { ok = false; evt("sensor_lost"); (void)log_put(EV_SENSOR_LOST, 0U); } }
        }
        if (++div >= LIGHT_DIV) {
            div = 0U;
            uint16_t const v = light_read();
            if (detect_light(v) != 0U) { evt("light"); (void)log_put(EV_LIGHT, (uint8_t)(v >> 4)); }
        }
        PROBE(PIN_SENSOR, false);
        perf_add(ST_SENSOR, time_us() - now);
    }
}

static void write_rec(uint8_t code, uint8_t arg) {
    rec_t r, v; uint8_t b[9];
    uint32_t const t0 = time_us();
    (void)bus_take(portMAX_DELAY);
    rec_seal(&r, code, arg);
    b[0] = jr_slot(&r); memcpy(&b[1], &r, 8U);
    bool const ok = bus_xfer(RTC_ADDR7, b, 9U, NULL, 0U) && bus_xfer(RTC_ADDR7, b, 1U, (uint8_t *)&v, 8U) && rec_valid(&v);
    bus_give();
    if (ok) { ++c_logs; } else { ++c_bus_err; }
    perf_add(ST_LOG, time_us() - t0);
}
static void vLogger(void *arg) {
    log_t l;
    (void)arg;
    for (;;) {
        if (xQueueReceive(qLog, &l, portMAX_DELAY) == pdTRUE) {
            do { write_rec(l.code, l.arg); if (test == T_INV) { vTaskDelay(1U); } } while (test == T_INV);
        }
    }
}

static void vOp(void *arg) {
    (void)arg;
    for (;;) {
        if ((ulTaskNotifyTake(pdTRUE, scen_op_loop ? 0U : pdMS_TO_TICKS(50U)) == 0U) && !scen_op_loop) { continue; }
        uint32_t const t0 = time_us();
        PROBE(PIN_OP, true);
        op_begin();
        for (uint16_t i = 0U; i < OP_BINS; ++i) { op_step(i); }
        PROBE(PIN_OP, false);
        ++c_ops;
        perf_add(ST_OP, time_us() - t0);
        (void)log_put(EV_SPECTRUM, op_result());
    }
}

#define NT 7U
static TaskStatus_t st[NT];
static struct { UBaseType_t id; uint32_t run; } base[NT];
static uint32_t base_t;
void app_stats_reset(void) {
    if (!started) { return; }
    UBaseType_t const n = uxTaskGetSystemState(st, NT, NULL);
    for (UBaseType_t i = 0U; i < n; ++i) { base[i].id = st[i].xTaskNumber; base[i].run = st[i].ulRunTimeCounter; }
    base_t = time_us();
}
static void tasks_report(void) {
    UBaseType_t const n = uxTaskGetSystemState(st, NT, NULL);
    uint32_t const w = time_us() - base_t;
    for (UBaseType_t i = 0U; i < n; ++i) {
        uint32_t r = st[i].ulRunTimeCounter;
        for (unsigned k = 0U; k < NT; ++k) { if (base[k].id == st[i].xTaskNumber) { r -= base[k].run; } }
        uint32_t const pm = (uint32_t)(((uint64_t)r * 1000U) / w);
        uart_printf("TASK name=%s prio=%lu run_us=%lu pct=%lu.%lu stack_free_words=%u\r\n", st[i].pcTaskName, (unsigned long)st[i].uxBasePriority,
            (unsigned long)r, (unsigned long)(pm / 10U), (unsigned long)(pm % 10U), (unsigned)st[i].usStackHighWaterMark);
    }
    extern volatile uint32_t ulSimLost;
    uart_printf("HEAP free=%u min_ever_free=%u total=%u sim_lost_switch=%lu\r\n", (unsigned)xPortGetFreeHeapSize(), (unsigned)xPortGetMinimumEverFreeHeapSize(), (unsigned)configTOTAL_HEAP_SIZE, (unsigned long)ulSimLost);
}
static void report(void) { for (unsigned i = 0U; perf_line(i); ++i) { } tasks_report(); }
static void run_test(char const *t) {
    perf_reset();
    if (strncmp(t, "INV", 3) == 0) {  /* INVM mutex, INVS binary semaphore */
        SemaphoreHandle_t const old = busLock;
        (void)xSemaphoreTake(old, portMAX_DELAY);
        busLock = (t[3] == 'S') ? busBinary : busMutex;
        (void)xSemaphoreGive(old);
        test = T_INV; (void)log_put(EV_TEST, 0U);
        for (unsigned i = 0U; i < 60U; ++i) { vTaskDelay(pdMS_TO_TICKS(7U)); uint32_t const x = time_us(); while (time_us() - x < 25000U) { } }
        test = T_NONE; vTaskDelay(pdMS_TO_TICKS(50U)); busLock = busMutex;
    }
    else if (strcmp(t, "STARVE") == 0) { test = T_STARVE; xTaskNotifyGive(hEvent); vTaskDelay(pdMS_TO_TICKS(500U)); }
    else if (strcmp(t, "QUEUE") == 0) { unsigned s = 0U; for (unsigned i = 0U; i < 50U; ++i) { s += log_put(EV_TEST, (uint8_t)i) ? 1U : 0U; } uart_printf("QUEUE sent=50 accepted=%u lost=%u len=8\r\n", s, 50U - s); vTaskDelay(pdMS_TO_TICKS(100U)); }
    else if (strncmp(t, "MASK", 4) == 0) {
        extern volatile uint32_t time_snap;
        unsigned tick = 0U, sw = 0U, irq = 0U, pend = 0U, pm = 0U;
        for (unsigned i = 0U; i < 1000U; ++i) {
            if (t[4] == 'K') { taskENTER_CRITICAL(); } else { __disable_irq(); }
            pm = __get_PRIMASK();
            uint32_t const a = xTaskGetTickCount(), b = sw_n, c = time_snap;
            for (unsigned k = 0U; k < 300U; ++k) { __NOP(); }
            tick += (a != xTaskGetTickCount()) ? 1U : 0U; sw += (b != sw_n) ? 1U : 0U; irq += (c != time_snap) ? 1U : 0U;
            uint32_t const e = sw_n;
            SCB->ICSR = SCB_ICSR_PENDSVSET_Msk; __DSB(); __ISB();
            __NOP(); __NOP(); __NOP();
            pend += (e != sw_n) ? 1U : 0U;
            if (t[4] == 'K') { taskEXIT_CRITICAL(); } else { __enable_irq(); }
        }
        uart_printf("MASK n=1000 systick_in=%u switch_in=%u nvic_in=%u pendsv_in=%u primask=%u\r\n", tick, sw, irq, pend, pm);
        return;
    }
    else if (strcmp(t, "COST") == 0) {
        for (unsigned i = 0U; i < 50U; ++i) { ctx_t0 = time_us(); xTaskNotifyGive(hEvent); vTaskDelay(1U); }
        uart_printf("COST switch_us min=%lu max=%lu\r\n", (unsigned long)perf[ST_LOOP].min, (unsigned long)perf[ST_LOOP].max);
        uint32_t c;
        vTaskPrioritySet(NULL, PR_EVENT);
        uint32_t const k0 = xTaskGetTickCount(), t0 = time_us();
        for (unsigned i = 0U; i < 20U; ++i) { (void)cpu_calib_us(); }
        uint32_t const d = time_us() - t0, k = xTaskGetTickCount() - k0;
        c = calib0;
        vTaskPrioritySet(NULL, PR_CMD);
        uart_printf("COST loop_us=%lu clean_us=%lu ticks=%lu tick_cost_us=%lu\r\n", (unsigned long)d, (unsigned long)(20U * c), (unsigned long)k, (unsigned long)((d - 20U * c) / ((k != 0U) ? k : 1U)));
        return;
    }
    report();
}
static void command(char const *l) {
    if (cli_common(l)) { return; }
    if (strcmp(l, "REPORT") == 0) { report(); uart_printf("END\r\n"); }
    else if ((strcmp(l, "TASKS") == 0) || (strcmp(l, "STACK") == 0) || (strcmp(l, "HEAP") == 0)) { tasks_report(); }
    else if (strncmp(l, "TEST ", 5) == 0) { run_test(l + 5); uart_printf("END\r\n"); }
    else if (strcmp(l, "TRACE ARM") == 0) { trc_arm = true; uart_printf("OK\r\n"); }
    else if (strcmp(l, "TRACE") == 0) {
        uint32_t const n = trc_n; trc_n = TRN;
        for (uint32_t i = 0U; (i < n) && (i < TRN); ++i) { uart_printf("SW t_us=%lu task=%c\r\n", (unsigned long)(trc[i].t - trc[0].t), trc[i].c); }
    }
    else if (strcmp(l, "CAPTURE") == 0) { xTaskNotifyGive(hOp); uart_printf("OK\r\n"); }
    else if (strcmp(l, "LOG") == 0) {
        for (uint8_t i = 0U; i < JR_SLOTS; ++i) {
            rec_t r; uint8_t const a = (uint8_t)(JR_BASE + 8U * i);
            (void)bus_take(portMAX_DELAY);
            bool const ok = bus_xfer(RTC_ADDR7, &a, 1U, (uint8_t *)&r, 8U);
            bus_give();
            if (ok) { uart_printf("REC seq=%u code=%u arg=%u t_ms=%lu crc=%s\r\n", r.seq, r.code, r.arg, (unsigned long)r.t_ms, rec_valid(&r) ? "ok" : "bad"); }
        }
    }
    else if (strcmp(l, "CRASH") == 0) {
        rec_t r; uint8_t b[5];
        (void)bus_take(portMAX_DELAY);
        rec_seal(&r, EV_TEST, 0U); b[0] = jr_slot(&r); memcpy(&b[1], &r, 4U);
        (void)bus_xfer(RTC_ADDR7, b, 5U, NULL, 0U);
        /* not reset by Wokwi */
        SysTick->CTRL = 0U; NVIC->ICER[0] = 0xFFFFFFFFU; SCB->ICSR = SCB_ICSR_PENDSVCLR_Msk | SCB_ICSR_PENDSTCLR_Msk;
        __set_CONTROL(0U); __ISB();
        NVIC_SystemReset();
    }
    else if (*l != '\0') { uart_printf("ERR unknown\r\n"); }
}
static void vCmd(void *arg) {
    static char line[32];
    uint8_t len = 0U, nl = 0U;
    (void)arg;
    for (;;) {
        char c;
        if (xStreamBufferReceive(sbRx, &c, 1U, portMAX_DELAY) != 1U) { continue; }
        if ((c == '\n') || (c == '\r')) {
            line[len] = '\0'; len = 0U;
            command(line);
            if (c == '\n') { if (strcmp(line, "PING") == 0) { perf_add(ST_CMD, time_us() - nl_t[nl & 31U]); } ++nl; }
        }
        else if (len < sizeof(line) - 1U) { line[len++] = c; }
    }
}

int main(void) {
    stack_paint();
    board_init();
    banner("lab4");
    calib0 = cpu_calib_us();
    NVIC_EnableIRQ(USART2_IRQn);
    (void)jr_boot_scan();
    NVIC_EnableIRQ(EXTI4_15_IRQn);
    qLog = xQueueCreate(8U, sizeof(log_t));
    busMutex = xSemaphoreCreateMutex();
    uartMutex = xSemaphoreCreateMutex();
    busBinary = xSemaphoreCreateBinary();
    sbRx = xStreamBufferCreate(128U, 1U);
    configASSERT(qLog && busMutex && uartMutex && busBinary && sbRx);
    (void)xSemaphoreGive(busBinary);
    busLock = busMutex;
    configASSERT(xTaskCreate(vEvent,  "event",  90U,  NULL, PR_EVENT,  &hEvent) == pdPASS);
    configASSERT(xTaskCreate(vSensor, "sensor", 200U, NULL, PR_SENSOR, NULL) == pdPASS);
    configASSERT(xTaskCreate(vCmd,    "cmd",    230U, NULL, PR_CMD,    NULL) == pdPASS);
    configASSERT(xTaskCreate(vLogger, "logger", STK_LOGGER, NULL, PR_LOGGER, NULL) == pdPASS);
    configASSERT(xTaskCreate(vOp,     "op",     90U, NULL, PR_OP,     &hOp) == pdPASS);
    USART2->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
    perf_reset();
    started = true;
    vTaskStartScheduler();
    uart_panic("scheduler", "returned", 0);
}
