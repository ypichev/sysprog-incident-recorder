#ifndef PERF_H
#define PERF_H
#include <stdint.h>
#include <stdbool.h>
enum { ST_LOOP, ST_SENSOR, ST_JITTER, ST_BUSWAIT, ST_BTN, ST_CMD, ST_OP, ST_LOG, ST_N };
typedef struct { uint32_t n, min, max; uint64_t sum; } perf_t;
extern perf_t perf[ST_N];
extern volatile uint32_t c_missed, c_rxlost, c_loglost, c_bus_err, c_busy_us, c_logs, c_ops, c_btn, c_btn_sent, c_cmd_sent;
void perf_add(unsigned id, uint32_t us);
void perf_reset(void);
void app_stats_reset(void);
bool perf_line(unsigned i);
void jitter_mark(void);
void jitter_restart(void);
extern volatile uint32_t boot_first_us, c_window;
#endif
