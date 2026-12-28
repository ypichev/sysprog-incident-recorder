#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "stm32c0xx_hal.h"
#include "FreeRTOS.h"
#include "task.h"

#define MPU_ADDR  (0x69U << 1)  /* AD0 = 3V3 */
#define RTC_ADDR  (0x68U << 1)

static UART_HandleTypeDef huart2;
static I2C_HandleTypeDef  hi2c1;
static ADC_HandleTypeDef  hadc1;

static volatile uint32_t us_high;

static void time_init(void) {
    __HAL_RCC_TIM14_CLK_ENABLE();
    TIM14->CR1 = 0U;
    TIM14->PSC = SystemCoreClock / 1000000U - 1U;
    TIM14->ARR = 0xFFFFU;
    TIM14->EGR = TIM_EGR_UG;
    TIM14->SR = 0U;
    TIM14->DIER = TIM_DIER_UIE;
    TIM14->CR1 = TIM_CR1_CEN;
    NVIC_SetPriority(TIM14_IRQn, 0U);
    NVIC_EnableIRQ(TIM14_IRQn);
}
void TIM14_IRQHandler(void) {
    if ((TIM14->SR & TIM_SR_UIF) != 0U) {
        TIM14->SR = ~TIM_SR_UIF;
        us_high += 0x10000U;
    }
}
static uint32_t time_us(void) {
    uint32_t const primask = __get_PRIMASK();
    __disable_irq();
    uint32_t hi = us_high;
    uint32_t lo = TIM14->CNT;
    if ((TIM14->SR & TIM_SR_UIF) != 0U) {  /* overflow not serviced yet */
        lo = TIM14->CNT;
        hi += 0x10000U;
    }
    __set_PRIMASK(primask);
    return hi + lo;
}

HAL_StatusTypeDef HAL_InitTick(uint32_t prio) { (void)prio; return HAL_OK; }
uint32_t HAL_GetTick(void) { return time_us() / 1000U; }

static void uart_printf(char const *fmt, ...) {
    char buf[96];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(buf) - 1) { n = (int)sizeof(buf) - 1; }
    HAL_UART_Transmit(&huart2, (uint8_t *)buf, (uint16_t)n, 100U);
}

void assert_failed_rtos(const char *file, int line) {
    __disable_irq();
    uart_printf("FATAL rtos assert %s:%d\r\n", file, line);
    for (;;) { }
}
void HardFault_Handler(void) {
    uart_printf("FATAL hardfault\r\n");
    for (;;) { }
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
}
static void gpio_init(void) {
    GPIO_InitTypeDef g = {0};
    __HAL_RCC_GPIOA_CLK_ENABLE();
    __HAL_RCC_GPIOB_CLK_ENABLE();
    g.Pin = GPIO_PIN_5; g.Mode = GPIO_MODE_OUTPUT_PP;  /* LED LD4 */
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_2 | GPIO_PIN_3; g.Mode = GPIO_MODE_AF_PP; /* USART2 */
    g.Pull = GPIO_PULLUP; g.Speed = GPIO_SPEED_FREQ_HIGH; g.Alternate = GPIO_AF1_USART2;
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_8 | GPIO_PIN_9; g.Mode = GPIO_MODE_AF_OD; /* I2C1 */
    g.Pull = GPIO_PULLUP; g.Alternate = GPIO_AF6_I2C1;
    HAL_GPIO_Init(GPIOB, &g);
    g.Pin = GPIO_PIN_0; g.Mode = GPIO_MODE_ANALOG; g.Pull = GPIO_NOPULL; /* A0 */
    HAL_GPIO_Init(GPIOA, &g);
    g.Pin = GPIO_PIN_10; g.Mode = GPIO_MODE_IT_FALLING; g.Pull = GPIO_PULLUP; /* D2 */
    HAL_GPIO_Init(GPIOA, &g);
}
static void uart_init(void) {
    __HAL_RCC_USART2_CLK_ENABLE();
    huart2.Instance = USART2;
    huart2.Init.BaudRate = 115200;
    huart2.Init.Mode = UART_MODE_TX_RX;
    (void)HAL_UART_Init(&huart2);
}
static HAL_StatusTypeDef i2c_init(void) {
    __HAL_RCC_I2C1_CLK_ENABLE();
    hi2c1.Instance = I2C1;
    hi2c1.Init.Timing = 0x20303E5DU;  /* 100 kHz */
    hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    return HAL_I2C_Init(&hi2c1);
}
__attribute__((unused)) static int adc_read(void) {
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
    if (HAL_ADC_Init(&hadc1) != HAL_OK) {
        uart_printf("INFO adc_init error=0x%lx CR=0x%lx CFGR1=0x%lx\r\n",
            (unsigned long)hadc1.ErrorCode, (unsigned long)ADC1->CR, (unsigned long)ADC1->CFGR1);
        return -1;
    }
    ch.Channel = ADC_CHANNEL_0;
    ch.Rank = ADC_RANK_CHANNEL_NUMBER;
    ch.SamplingTime = ADC_SAMPLINGTIME_COMMON_1;
    if (HAL_ADC_ConfigChannel(&hadc1, &ch) != HAL_OK) { return -2; }
    if (HAL_ADC_Start(&hadc1) != HAL_OK) { return -3; }
    if (HAL_ADC_PollForConversion(&hadc1, 20U) != HAL_OK) { return -4; }
    return (int)HAL_ADC_GetValue(&hadc1);
}

#define TR 14
static uint32_t trI[TR], trT[TR], trC[TR]; static unsigned trN;
static void note(uint32_t t0) {
    uint32_t const i = I2C1->ISR;
    if ((trN < TR) && ((trN == 0U) || (trI[trN - 1U] != i))) { trI[trN] = i; trC[trN] = I2C1->CR2; trT[trN++] = time_us() - t0; }
}
static void dump(char const *n, int r) {
    uart_printf("%s r=%d", n, r);
    for (unsigned k = 0U; k < trN; ++k) { uart_printf(" %lu:%lx/%lx", (unsigned long)trT[k], (unsigned long)trI[k], (unsigned long)trC[k]); }
    uart_printf("\r\n"); trN = 0U;
}
static void rst(uint32_t timing, uint32_t cr1) {
    __HAL_RCC_I2C1_FORCE_RESET(); __HAL_RCC_I2C1_RELEASE_RESET();
    I2C1->CR1 = 0U; I2C1->TIMINGR = timing; I2C1->CR1 = cr1 | I2C_CR1_PE;
}

static int xfer(uint16_t a, uint8_t *d, uint32_t n, uint32_t fl, uint32_t end, uint32_t dly) {
    uint32_t const t0 = time_us();
    I2C1->ICR = 0x3F38U;
    I2C1->CR2 = a | (n << 16) | fl | I2C_CR2_START;
    uint32_t i = 0U;
    while (time_us() - t0 < 3000U) {
        note(t0);
        uint32_t const q = I2C1->ISR;
        if ((q & I2C_ISR_NACKF) != 0U) { return -1; }
        if ((fl & I2C_CR2_RD_WRN) != 0U) { if ((q & I2C_ISR_RXNE) && i < n) { d[i++] = (uint8_t)I2C1->RXDR; } }
        else if ((q & I2C_ISR_TXIS) && i < n) { if (dly) { uint32_t const w = time_us(); while (time_us() - w < dly) { } } I2C1->TXDR = d[i++]; }
        if ((i >= n) && ((I2C1->ISR & end) != 0U)) { note(t0); I2C1->ICR = I2C_ICR_STOPCF; return (int)i; }
    }
    return -100 - (int)i;
}
#define AE I2C_CR2_AUTOEND
#define RD I2C_CR2_RD_WRN
int main(void) {
    static uint8_t b[24];
    time_init(); HAL_Init(); clock_init(); SystemCoreClockUpdate(); time_init();
    gpio_init(); uart_init(); (void)i2c_init();
    uart_printf("\r\nBANNER fw=i2c_diag3\r\n");
    static uint32_t const tim[] = {0x20303E5DU, 0x10805D88U, 0x00602173U};
    for (unsigned k = 0U; k < 3U; ++k) {
        uint32_t const T = tim[k];
        uart_printf("TIMING %lx\r\n", (unsigned long)T);
        rst(T, 0U); b[0] = 0x75U; dump("W1", xfer(MPU_ADDR, b, 1U, AE, I2C_ISR_STOPF, 0U));
        b[0] = 0U; dump("R1", xfer(MPU_ADDR, b, 1U, AE | RD, I2C_ISR_STOPF, 0U)); uart_printf(" id=%x\r\n", b[0]);
        b[0] = 0x3BU; (void)xfer(MPU_ADDR, b, 1U, AE, I2C_ISR_STOPF, 0U); trN = 0U;
        dump("R6", xfer(MPU_ADDR, b, 6U, AE | RD, I2C_ISR_STOPF, 0U)); uart_printf(" az=%02x%02x\r\n", b[4], b[5]);
        rst(T, 0U); b[0] = 8U; b[1] = 0xA5U; b[2] = 0x5AU; dump("W3", xfer(RTC_ADDR, b, 3U, AE, I2C_ISR_STOPF, 0U));
        rst(T, 0U); dump("W3slow", xfer(RTC_ADDR, b, 3U, AE, I2C_ISR_STOPF, 150U));
        rst(T, 0U); dump("W3soft", xfer(RTC_ADDR, b, 3U, 0U, I2C_ISR_TC, 0U)); I2C1->CR2 |= I2C_CR2_STOP; HAL_Delay(1U); note(0U); dump(" stop", 0);
        rst(T, 0U); b[0] = 0x75U; int r = xfer(MPU_ADDR, b, 1U, 0U, I2C_ISR_TC, 0U); dump("W1soft", r);
        dump(" restart R1", xfer(MPU_ADDR, b, 1U, AE | RD, I2C_ISR_STOPF, 0U)); uart_printf(" id=%x\r\n", b[0]);
        rst(T, 0U); b[0] = 8U; r = xfer(RTC_ADDR, b, 1U, AE, I2C_ISR_STOPF, 0U); b[0] = b[1] = 0U; trN = 0U;
        dump("RTC R2", xfer(RTC_ADDR, b, 2U, AE | RD, I2C_ISR_STOPF, 0U)); uart_printf(" ptr=%d ram=%02x%02x\r\n", r, b[0], b[1]);
        rst(T, 0U); b[0] = 8U; b[1] = 0x77U; r = xfer(RTC_ADDR, b, 1U, I2C_CR2_RELOAD, I2C_ISR_TCR, 0U); dump("RELOAD1", r);
        I2C1->CR2 = (I2C1->CR2 & ~(I2C_CR2_NBYTES | I2C_CR2_RELOAD)) | (1UL << 16) | AE; HAL_Delay(1U); I2C1->TXDR = 0x77U; HAL_Delay(1U); note(0U); dump(" cont", 0);
    }
    uart_printf("DIAG3 DONE adc=%d\r\n", adc_read());
    for (;;) { }
}
