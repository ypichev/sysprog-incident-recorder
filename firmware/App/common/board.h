#ifndef BOARD_H
#define BOARD_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "stm32c0xx_hal.h"

#define PIN_EVENT  GPIOA, GPIO_PIN_9  /* D8 */
#define PIN_REACT  GPIOA, GPIO_PIN_6  /* D12 */
#define PIN_SENSOR GPIOA, GPIO_PIN_7  /* D11 */
#define PIN_OP     GPIOB, GPIO_PIN_0  /* D10 */
#define PIN_LED    GPIOA, GPIO_PIN_5  /* LD4 */
/* PB3..PB5 (D3, D5, D6): task priority */
static inline void pin_put(GPIO_TypeDef *p, uint32_t m, bool v) { p->BSRR = v ? m : (m << 16); }
#define PROBE(pin, v) pin_put(pin, (v))

void     board_init(void);
uint32_t time_us(void);
uint32_t cpu_calib_us(void);

bool bus_xfer(uint8_t addr7, uint8_t const *tx, uint8_t ntx, uint8_t *rx, uint8_t nrx);

bool bus_start(uint8_t addr7, uint8_t const *tx, uint8_t ntx, uint8_t *rx, uint8_t nrx);
void bus_done_isr(bool ok);
void bus_wait_done(void);
void bus_spin_done(void);
void bus_recover(void);
extern volatile bool sim_sensor_off, sim_bus_fault;

uint16_t light_read(void);  /* ADC, 12 bit */

void     uart_printf(char const *fmt, ...) __attribute__((format(printf, 1, 2)));
uint32_t uart_tx_free(void);
void     uart_panic(char const *what, char const *name, int id) __attribute__((noreturn));
void     uart_lock(void);
void     uart_unlock(void);
void     uart_wait_space(void);

void app_rx_isr(uint8_t c);
void app_button_isr(void);
void sim_button(void);

void     stack_paint(void);
uint32_t stack_used(void);
uint32_t stack_reserved(void);
#endif
