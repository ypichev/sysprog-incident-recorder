#include "board.h"
#include "perf.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static UART_HandleTypeDef huart2;
static ADC_HandleTypeDef  hadc1;
volatile bool sim_sensor_off, sim_bus_fault;
static volatile bool sim_btn;

/* TIM14, 1 MHz, extended to 32 bits (no DWT on M0+) */
static void time_init(void) {
    __HAL_RCC_TIM14_CLK_ENABLE();
    TIM14->CR1 = 0U;
    TIM14->PSC = SystemCoreClock / 1000000U - 1U;
    TIM14->ARR = 0xFFFFU;
    TIM14->EGR = TIM_EGR_UG;
    TIM14->SR = 0U;
    TIM14->CR1 = TIM_CR1_CEN;
    __HAL_RCC_TIM17_CLK_ENABLE();
    TIM17->CR1 = 0U;
    TIM17->PSC = TIM14->PSC;
    TIM17->ARR = 15999U;
    TIM17->EGR = TIM_EGR_UG;
    TIM17->SR = 0U;
    TIM17->DIER = TIM_DIER_UIE;
    TIM17->CR1 = TIM_CR1_CEN;
    NVIC_SetPriority(TIM17_IRQn, 0U);
    NVIC_EnableIRQ(TIM17_IRQn);
}
/* TIM17 saves the full time every 16 ms, readers add the 16-bit difference */

volatile uint32_t time_snap;
uint32_t time_us(void) {
    uint32_t s;
    uint16_t d;
    do { s = time_snap; d = (uint16_t)((uint16_t)TIM14->CNT - (uint16_t)s); } while (s != time_snap);
    return (d < 0xF000U) ? (s + d) : s;
}
void TIM17_IRQHandler(void) { TIM17->SR = 0U; time_snap = time_us(); }
/* SysTick is used by FreeRTOS */
HAL_StatusTypeDef HAL_InitTick(uint32_t prio) { (void)prio; return HAL_OK; }
uint32_t HAL_GetTick(void) { return time_us() / 1000U; }

#define TXN 512U
static uint8_t txb[TXN];
static volatile uint16_t tx_h, tx_t;
uint32_t uart_tx_free(void) { return (uint32_t)(TXN - 1U) - (uint16_t)((tx_h - tx_t) & (TXN - 1U)); }

__attribute__((weak)) void uart_lock(void) { }
__attribute__((weak)) void uart_unlock(void) { }

void uart_printf(char const *fmt, ...) {
    char b[96];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(b) - 1) { n = (int)sizeof(b) - 1; }
    uart_lock();
    while (uart_tx_free() < (uint32_t)n) { uart_wait_space(); }
    for (int i = 0; i < n; ++i) { txb[tx_h] = (uint8_t)b[i]; tx_h = (tx_h + 1U) & (TXN - 1U); }
    uint32_t const pm = __get_PRIMASK();
    __disable_irq();
    USART2->CR1 |= USART_CR1_TXEIE_TXFNFIE;
    __set_PRIMASK(pm);
    uart_unlock();
}
static void raw_puts(char const *s) {
    while (*s != '\0') { while ((USART2->ISR & USART_ISR_TXE_TXFNF) == 0U) { } USART2->TDR = (uint8_t)*s++; }
}
void uart_panic(char const *what, char const *name, int id) {
    char d[12];
    __disable_irq();
    while (tx_t != tx_h) {
        while ((USART2->ISR & USART_ISR_TXE_TXFNF) == 0U) { }
        USART2->TDR = txb[tx_t]; tx_t = (tx_t + 1U) & (TXN - 1U);
    }
    raw_puts("\r\nFATAL "); raw_puts(what); raw_puts(" "); raw_puts(name); raw_puts(" ");
    int k = 11; d[k] = '\0';
    do { d[--k] = (char)('0' + id % 10); id /= 10; } while ((id != 0) && (k > 0));
    raw_puts(&d[k]); raw_puts("\r\n");
    for (;;) { }
}
void USART2_IRQHandler(void) {
    uint32_t const isr = USART2->ISR;
    if ((isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE)) != 0U) {
        ++c_rxlost;
        USART2->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF;
    }
    if (((isr & USART_ISR_TXE_TXFNF) != 0U) && ((USART2->CR1 & USART_CR1_TXEIE_TXFNFIE) != 0U)) {
        if (tx_t != tx_h) { USART2->TDR = txb[tx_t]; tx_t = (tx_t + 1U) & (TXN - 1U); }
        else { USART2->CR1 &= ~USART_CR1_TXEIE_TXFNFIE; }
    }
    if ((isr & USART_ISR_RXNE_RXFNE) != 0U) { app_rx_isr((uint8_t)USART2->RDR); }
}

void sim_button(void) { sim_btn = true; NVIC_SetPendingIRQ(EXTI4_15_IRQn); }
void EXTI4_15_IRQHandler(void) {
    static uint32_t last;
    uint32_t const now = time_us();
    bool const hw = __HAL_GPIO_EXTI_GET_IT(GPIO_PIN_10) != 0U;
    bool const sim = sim_btn;
    __HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_10);
    sim_btn = false;
    if (sim || (hw && ((now - last) > 50000U))) {  /* 50 ms debounce */
        if (hw) { last = now; }
        PROBE(PIN_EVENT, true);
        ++c_btn_sent;
        app_button_isr();
        PROBE(PIN_EVENT, false);
    }
}
void HardFault_Handler(void) { uart_panic("hardfault", "cpu", 0); }

static void i2c_setup(void) {
    __HAL_RCC_I2C1_FORCE_RESET();
    __HAL_RCC_I2C1_RELEASE_RESET();
    I2C1->CR1 = 0U;
    I2C1->TIMINGR = 0x20303E5DU;  /* 100 kHz at 48 MHz */
    I2C1->CR1 = I2C_CR1_PE;
}
void bus_recover(void) { i2c_setup(); }
/* interrupt driven: no clock stretching in Wokwi */

static struct { uint8_t const *tx; uint8_t *rx; uint8_t a, n, i, nrx; bool rd, nack; } bx;
static volatile bool bx_done, bx_ok;
static void bx_part(bool rd, uint8_t n) {
    bx.rd = rd; bx.n = n; bx.i = 0U; bx.nack = false;
    I2C1->ICR = I2C_ICR_STOPCF | I2C_ICR_NACKCF | I2C_ICR_BERRCF | I2C_ICR_ARLOCF;
    I2C1->CR2 = ((uint32_t)bx.a << 1) | (rd ? I2C_CR2_RD_WRN : 0U) | ((uint32_t)n << 16) | I2C_CR2_AUTOEND | I2C_CR2_START;
    I2C1->CR1 = I2C_CR1_PE | I2C_CR1_STOPIE | I2C_CR1_NACKIE | (rd ? I2C_CR1_RXIE : I2C_CR1_TXIE);
}
bool bus_start(uint8_t a, uint8_t const *tx, uint8_t ntx, uint8_t *rx, uint8_t nrx) {
    if (sim_bus_fault) { return false; }
    if (sim_sensor_off && (a == 0x69U)) { a = 0x50U; } /* NACK */
    bx_done = false; bx_ok = false;
    bx.a = a; bx.tx = tx; bx.rx = rx; bx.nrx = nrx;
    /* TXIS stays set in Wokwi after a write, reset clears it */

    i2c_setup();
    bx_part(ntx == 0U, (ntx == 0U) ? nrx : ntx);
    return true;
}
void I2C1_IRQHandler(void) {
    uint32_t const s = I2C1->ISR;
    if ((s & I2C_ISR_NACKF) != 0U) { bx.nack = true; I2C1->ICR = I2C_ICR_NACKCF; }
    if ((s & I2C_ISR_RXNE) != 0U) { uint8_t const v = (uint8_t)I2C1->RXDR; if (bx.rd && (bx.i < bx.n)) { bx.rx[bx.i++] = v; } }
    if (!bx.rd && ((s & I2C_ISR_TXIS) != 0U)) {
        if (bx.i < bx.n) { I2C1->TXDR = bx.tx[bx.i++]; }
        if (bx.i == bx.n) { I2C1->CR1 &= ~I2C_CR1_TXIE; }
    }
    if ((s & I2C_ISR_STOPF) != 0U) {
        bool const ok = !bx.nack && (bx.i == bx.n);
        I2C1->ICR = I2C_ICR_STOPCF;
        /* BUSY clears ~15 us after STOPF */
        for (unsigned k = 0U; (k < 200U) && ((I2C1->ISR & I2C_ISR_BUSY) != 0U); ++k) { }
        if (ok && !bx.rd && (bx.nrx != 0U)) { bx_part(true, bx.nrx); return; }
        I2C1->CR1 = I2C_CR1_PE;
        bx_ok = ok; bx_done = true;
        bus_done_isr(ok);
    }
}
__attribute__((weak)) void bus_done_isr(bool ok) { (void)ok; }

void bus_spin_done(void) {
    uint32_t const t0 = time_us();
    while (!bx_done && ((time_us() - t0) < 10000U)) { }
}
__attribute__((weak)) void bus_wait_done(void) { bus_spin_done(); }
bool bus_xfer(uint8_t a, uint8_t const *tx, uint8_t ntx, uint8_t *rx, uint8_t nrx) {
    if (!bus_start(a, tx, ntx, rx, nrx)) { return false; }
    bus_wait_done();
    if (!bx_done) { i2c_setup(); }
    return bx_done && bx_ok;
}

static void adc_setup(void) {
    ADC_ChannelConfTypeDef ch = {0};
    __HAL_RCC_ADC_CLK_ENABLE();
    hadc1.Instance = ADC1;
    hadc1.Init.ClockPrescaler = ADC_CLOCK_SYNC_PCLK_DIV2;
    hadc1.Init.Resolution = ADC_RESOLUTION_12B;
    hadc1.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    hadc1.Init.ScanConvMode = ADC_SCAN_SEQ_FIXED;
    hadc1.Init.EOCSelection = ADC_EOC_SINGLE_CONV;
    hadc1.Init.NbrOfConversion = 1U;
    hadc1.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    hadc1.Init.Overrun = ADC_OVR_DATA_PRESERVED;
    hadc1.Init.SamplingTimeCommon1 = ADC_SAMPLETIME_12CYCLES_5;
    (void)HAL_ADC_Init(&hadc1);
    ch.Channel = ADC_CHANNEL_0;
    ch.Rank = ADC_RANK_CHANNEL_NUMBER;
    ch.SamplingTime = ADC_SAMPLINGTIME_COMMON_1;
    (void)HAL_ADC_ConfigChannel(&hadc1, &ch);
}
uint16_t light_read(void) {
    uint16_t v = 0U;
    if (HAL_ADC_Start(&hadc1) == HAL_OK) {
        if (HAL_ADC_PollForConversion(&hadc1, 2U) == HAL_OK) { v = (uint16_t)HAL_ADC_GetValue(&hadc1); }
        (void)HAL_ADC_Stop(&hadc1);
    }
    return v;
}

static void clock_init(void) {
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI;
    osc.HSIState = RCC_HSI_ON;
    osc.HSIDiv = RCC_HSI_DIV1;  /* 48 MHz */
    osc.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    (void)HAL_RCC_OscConfig(&osc);
    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_HSI;
    clk.SYSCLKDivider = RCC_SYSCLK_DIV1;
    clk.AHBCLKDivider = RCC_HCLK_DIV1;
    clk.APB1CLKDivider = RCC_APB1_DIV1;
    (void)HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_1);
    SystemCoreClockUpdate();
}
static void gpio_init(void) {
    GPIO_InitTypeDef g = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    g.Mode = GPIO_MODE_OUTPUT_PP;
    g.Pin = GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7 | GPIO_PIN_9; HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_0 | GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5; HAL_GPIO_Init(GPIOB, &g);
    g.Pin = GPIO_PIN_2 | GPIO_PIN_3; g.Mode = GPIO_MODE_AF_PP;
    g.Pull = GPIO_PULLUP; g.Speed = GPIO_SPEED_FREQ_HIGH; g.Alternate = GPIO_AF1_USART2;
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_8 | GPIO_PIN_9; g.Mode = GPIO_MODE_AF_OD; g.Alternate = GPIO_AF6_I2C1;
    HAL_GPIO_Init(GPIOB, &g);
    g.Pin = GPIO_PIN_0; g.Mode = GPIO_MODE_ANALOG; g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_10; g.Mode = GPIO_MODE_IT_FALLING; g.Pull = GPIO_PULLUP;
    HAL_GPIO_Init(GPIOA, &g);
}
void board_init(void) {
    time_init();
    (void)HAL_Init();
    clock_init();
    time_init();
    gpio_init();
    __HAL_RCC_USART2_CLK_ENABLE();
    huart2.Instance = USART2;
    huart2.Init.BaudRate = 115200;
    huart2.Init.Mode = UART_MODE_TX_RX;
    (void)HAL_UART_Init(&huart2);
    __HAL_RCC_I2C1_CLK_ENABLE();
    i2c_setup();
    adc_setup();
    NVIC_SetPriority(I2C1_IRQn, 0U);
    NVIC_EnableIRQ(I2C1_IRQn);
    NVIC_SetPriority(EXTI4_15_IRQn, 1U);
    NVIC_SetPriority(USART2_IRQn, 1U);
    __HAL_RCC_TIM16_CLK_ENABLE();
    TIM16->PSC = 47U;
    TIM16->ARR = 999U;
    TIM16->EGR = TIM_EGR_UG;
    TIM16->SR = 0U;
    TIM16->DIER = TIM_DIER_UIE;
    NVIC_SetPriority(TIM16_IRQn, 2U);
}

/* 48000 cycles, 1000 us at 48 MHz */
uint32_t cpu_calib_us(void) {
    uint32_t n = 16000U;
    uint32_t const t0 = time_us();
    __asm volatile (".syntax unified\n.align 2\n1: subs %0, #1\n bne 1b" : "+l" (n) : : "cc");
    return time_us() - t0;
}

extern uint32_t _estack, _Min_Stack_Size, _end;
static uint32_t *stk_low(void) { return (uint32_t *)((uint32_t)&_estack - (uint32_t)&_Min_Stack_Size); }
void stack_paint(void) {
    uint32_t *p = stk_low(), *const sp = (uint32_t *)__get_MSP() - 16;
    while (p < sp) { *p++ = 0xDEADBEEFU; }
}
uint32_t stack_used(void) {
    uint32_t *p = stk_low();
    while ((p < &_estack) && (*p == 0xDEADBEEFU)) { ++p; }
    return (uint32_t)&_estack - (uint32_t)p;
}
uint32_t stack_reserved(void) { return (uint32_t)&_Min_Stack_Size; }
