#ifndef APP_H
#define APP_H
#include <stdbool.h>
#include <stdint.h>
#define SENSOR_PERIOD_MS 10U
#define SENSOR_PERIOD_US (SENSOR_PERIOD_MS * 1000U)
#define LIGHT_DIV        10U
#define MPU_ADDR7        0x69U
#define RTC_ADDR7        0x68U
#define JR_SLOTS         5U
#define JR_BASE          0x18U  /* cell 0x12 does not work in Wokwi */
#define OP_BINS          192U  /* 3 axes x 64 frequencies */

typedef struct { int16_t a[3]; } sample_t;
enum { EV_BUTTON = 1, EV_SHOCK, EV_LIGHT, EV_SPECTRUM, EV_SENSOR_LOST, EV_SENSOR_OK, EV_TEST };
typedef struct __attribute__((packed)) { uint32_t t_ms; uint8_t seq, code, arg, crc; } rec_t;
_Static_assert(sizeof(rec_t) == 8, "journal record");

bool     mpu_start(void);
sample_t mpu_parse(uint8_t const raw[6]);
extern uint8_t const mpu_reg_accel;

uint8_t  detect_shock(sample_t const *s);
uint8_t  detect_light(uint16_t v);
bool     mode_set(char const *name);
char const *mode_name(void);

void     win_push(sample_t const *s);
void     op_begin(void);  /* snapshot of the window */
void     op_step(uint16_t bin);
uint8_t  op_result(void);

void     rec_seal(rec_t *r, uint8_t code, uint8_t arg);
bool     rec_valid(rec_t const *r);
uint8_t  jr_slot(rec_t const *r);
bool     jr_boot_scan(void);
extern uint8_t jr_seq;

void     scen_start(char which, uint32_t seconds);
void     scen_burst(uint32_t events);
extern volatile bool scen_op_loop;
void     banner(char const *lab);
#endif
