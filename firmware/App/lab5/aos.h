#ifndef AOS_H
#define AOS_H
#include "qpc.h"
#include <stdbool.h>
#include <stdint.h>
enum {
    TICK_SIG = Q_USER_SIG,
    BUS_REQ_SIG, BUS_OK_SIG, BUS_ERR_SIG,
    BUS_DONE_SIG,
    LIGHT_SIG,
    BUTTON_SIG, INCIDENT_SIG, CAPTURE_SIG, OP_DONE_SIG, OP_TIMEOUT_SIG,  /* to Controller */
    OP_START_SIG, OP_STEP_SIG, OP_CANCEL_SIG,  /* to Capture */
    LOG_SIG,  /* to Logger */
    RX_SIG, EVT_SIG, NEXT_SIG, TXWAIT_SIG,  /* to Console */
    WORK_SIG, FLOOD_SIG, ECHO_SIG,  /* experiments */
    MAX_SIG
};
typedef struct { QEvt super; QActive *from; uint32_t t_req; uint8_t addr, ntx, nrx, tx[9]; } BusReq;
typedef struct { QEvt super; bool ok; uint8_t rx[8]; } BusDone;
typedef struct { QEvt super; uint8_t code, arg; } NoteEvt;
typedef struct { QEvt super; uint32_t t; } TimeEvt;

enum { PR_CAPTURE = 1, PR_LOGGER, PR_CONSOLE, PR_CONTROLLER, PR_SENSOR, PR_BUS };
extern QActive * const AO_Bus, * const AO_Sensor, * const AO_Controller, * const AO_Console, * const AO_Logger, * const AO_Capture;
void Bus_ctor(void); void Sensor_ctor(void); void Controller_ctor(void);
void Console_ctor(void); void Logger_ctor(void); void Capture_ctor(void);
uint32_t Logger_deferMin(void);

void bus_request(QActive *from, uint8_t addr, uint8_t const *tx, uint8_t ntx, uint8_t nrx);
bool note(QActive *to, enum_t sig, uint8_t code, uint8_t arg, uint8_t margin);

#define MS(ms_) ((uint32_t)((((ms_) * BSP_TICKS) + 999U) / 1000U))
#define BSP_TICKS configTICK_RATE_HZ
bool     bsp_rx_get(char *c);
void     bsp_rx_rearm(void);
uint32_t bsp_nl_time(void);
uint32_t bsp_btn_time(void);
bool     bsp_task_line(unsigned i);
bool     bsp_queue_line(unsigned i);
void     bsp_trace(bool arm);
bool     bsp_trace_line(unsigned i);
void     bsp_tick_cost(void);
void     bsp_block(uint32_t ms);
void     bsp_spin(uint32_t us);
extern volatile uint32_t bsp_lost_btn, bsp_lost_lines, bsp_late, bsp_timeouts, bsp_cancel_max;
/* BAD n, bit mask */
enum { BAD_LOGGER_BLOCKS = 1, BAD_CTRL_BUSY = 2, BAD_ONE_STEP = 4, BAD_SHORT_TIMEOUT = 8, BAD_BUS_WAITS = 16 };
extern volatile uint8_t bad;
extern volatile bool test_inv;
#endif
