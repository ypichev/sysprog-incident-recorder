#include "perf.h"
#include "board.h"
#include "app.h"
#include <string.h>
perf_t perf[ST_N];
volatile uint32_t c_missed, c_rxlost, c_loglost, c_bus_err, c_busy_us, c_logs, c_ops, c_btn, c_btn_sent, c_cmd_sent, boot_first_us, c_window;
static uint32_t t_reset, t_prev;
static char const *const nm[ST_N] = { "loop", "sensor", "sensor_jitter", "bus_wait", "btn_latency", "cmd_latency", "op_c", "log_write" };
void perf_add(unsigned id, uint32_t us) {
    perf_t *const s = &perf[id];
    if ((s->n == 0U) || (us < s->min)) { s->min = us; }
    if (us > s->max) { s->max = us; }
    s->sum += us;
    ++s->n;
}
__attribute__((weak)) void app_stats_reset(void) { }
void perf_reset(void) {
    memset(perf, 0, sizeof(perf));
    c_missed = c_rxlost = c_loglost = c_bus_err = c_busy_us = c_logs = c_ops = c_btn = c_btn_sent = c_cmd_sent = 0U;
    t_prev = 0U;
    c_window = 0U;
    app_stats_reset();
    t_reset = time_us();
}
void jitter_restart(void) { t_prev = 0U; }
void jitter_mark(void) {
    uint32_t const now = time_us();
    if (t_prev != 0U) {
        int32_t const j = (int32_t)(now - t_prev) - (int32_t)SENSOR_PERIOD_US;
        perf_add(ST_JITTER, (uint32_t)((j < 0) ? -j : j));
        if ((now - t_prev) > (2U * SENSOR_PERIOD_US)) { c_missed += (now - t_prev) / SENSOR_PERIOD_US - 1U; }
    }
    t_prev = now;
}
bool perf_line(unsigned i) {
    if (i < ST_N) {
        perf_t const *const s = &perf[i];
        if (s->n != 0U) {
            uart_printf("STAT name=%s n=%lu min_us=%lu avg_us=%lu max_us=%lu\r\n", nm[i], (unsigned long)s->n,
                (unsigned long)s->min, (unsigned long)(s->sum / s->n), (unsigned long)s->max);
        }
        return true;
    }
    if (i == ST_N) {
        uart_printf("COUNT missed=%lu rx_lost=%lu log_lost=%lu bus_err=%lu logs=%lu ops=%lu btn=%lu/%lu ping=%lu\r\n",
            (unsigned long)c_missed, (unsigned long)c_rxlost, (unsigned long)c_loglost, (unsigned long)c_bus_err,
            (unsigned long)c_logs, (unsigned long)c_ops, (unsigned long)c_btn, (unsigned long)c_btn_sent, (unsigned long)c_cmd_sent);
        return true;
    }
    if (i == ST_N + 1U) {
        uint32_t const w = time_us() - t_reset;
        uart_printf("WINDOW us=%lu busy_us=%lu first_sample_us=%lu msp_used=%lu msp_size=%lu\r\n", (unsigned long)w,
            (unsigned long)c_busy_us, (unsigned long)boot_first_us, (unsigned long)stack_used(), (unsigned long)stack_reserved());
    }
    return false;
}
