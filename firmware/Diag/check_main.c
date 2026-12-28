#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "stm32c0xx_hal.h"
#include "qpc.h"

Q_DEFINE_THIS_MODULE("check")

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
Q_NORETURN Q_onError(char const * const module, int_t const id) {
    __disable_irq();
    uart_printf("FATAL qp %s:%d\r\n", module, id);
    for (;;) { }
}
void vApplicationStackOverflowHook(TaskHandle_t t, char *name) {
    (void)t;
    __disable_irq();
    uart_printf("FATAL stack overflow in %s\r\n", name);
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
static int adc_read(void) {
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

enum { TICK_SIG = Q_USER_SIG, BUTTON_SIG, CHAR_SIG, REPORT_SIG };
typedef struct { QEvt super; uint8_t ch; } CharEvt;
typedef struct { QEvt super; uint32_t ticks; } ReportEvt;

typedef struct { QActive super; QTimeEvt tick; uint32_t n; } Blinky;
typedef struct { QActive super; uint32_t presses; } Console;
static Blinky  l_blinky;
static Console l_console;
#define AO_Blinky  (&l_blinky.super)
#define AO_Console (&l_console.super)

static QState Blinky_run(Blinky *me, QEvt const *e) {
    switch (e->sig) {
    case Q_ENTRY_SIG:
        QTimeEvt_armX(&me->tick, 500U, 500U);
        return Q_HANDLED();
    case TICK_SIG:
        HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_5);
        if ((++me->n % 4U) == 0U) {
            ReportEvt * const r = Q_NEW(ReportEvt, REPORT_SIG);
            r->ticks = me->n;
            QACTIVE_POST(AO_Console, &r->super, &me->super);
        }
        return Q_HANDLED();
    default:
        return Q_SUPER(&QHsm_top);
    }
}
static QState Blinky_initial(Blinky *me, void const *par) {
    (void)me; (void)par;
    return Q_TRAN(&Blinky_run);
}
static QState Console_run(Console *me, QEvt const *e) {
    switch (e->sig) {
    case Q_ENTRY_SIG:
        uart_printf("CHECK name=qpc_freertos status=OK\r\n"
                    "READY press the button or type a character\r\n");
        return Q_HANDLED();
    case REPORT_SIG:
        uart_printf("ALIVE t_ms=%lu blinks=%lu stack_free_words=%lu\r\n",
            (unsigned long)(time_us() / 1000U),
            (unsigned long)Q_EVT_CAST(ReportEvt)->ticks,
            (unsigned long)uxTaskGetStackHighWaterMark(NULL));
        return Q_HANDLED();
    case BUTTON_SIG:
        uart_printf("BUTTON n=%lu\r\n", (unsigned long)++me->presses);
        return Q_HANDLED();
    case CHAR_SIG:
        uart_printf("RX code=%u\r\n", (unsigned)Q_EVT_CAST(CharEvt)->ch);
        return Q_HANDLED();
    default:
        return Q_SUPER(&QHsm_top);
    }
}
static QState Console_initial(Console *me, void const *par) {
    (void)me; (void)par;
    return Q_TRAN(&Console_run);
}

static QEvt const buttonEvt = QEVT_INITIALIZER(BUTTON_SIG);

void EXTI4_15_IRQHandler(void) {
    BaseType_t woken = pdFALSE;
    __HAL_GPIO_EXTI_CLEAR_IT(GPIO_PIN_10);
    QACTIVE_POST_X_FROM_ISR(AO_Console, &buttonEvt, 1U, &woken, (void *)0);
    portYIELD_FROM_ISR(woken);
}
void USART2_IRQHandler(void) {
    BaseType_t woken = pdFALSE;
    USART2->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF;
    while ((USART2->ISR & USART_ISR_RXNE_RXFNE) != 0U) {
        uint8_t const c = (uint8_t)USART2->RDR;
        CharEvt *ce;
        Q_NEW_X_FROM_ISR(ce, CharEvt, 1U, CHAR_SIG);
        if (ce != (CharEvt *)0) {
            ce->ch = c;
            QACTIVE_POST_X_FROM_ISR(AO_Console, &ce->super, 1U, &woken, (void *)0);
        }
    }
    portYIELD_FROM_ISR(woken);
}
void vApplicationTickHook(void) {
    BaseType_t woken = pdFALSE;
    QTIMEEVT_TICK_FROM_ISR(0U, &woken, (void *)0);
    portYIELD_FROM_ISR(woken);
}
void QF_onStartup(void) {
    NVIC_SetPriority(EXTI4_15_IRQn, 2U);
    NVIC_EnableIRQ(EXTI4_15_IRQn);
    NVIC_SetPriority(USART2_IRQn, 1U);
    USART2->CR1 |= USART_CR1_RXNEIE_RXFNEIE;
    NVIC_EnableIRQ(USART2_IRQn);
}
void QF_onCleanup(void) { }

static void report(char const *name, int ok, long value) {
    uart_printf("CHECK name=%s status=%s value=%ld\r\n", name, ok ? "OK" : "FAIL", value);
}

int main(void) {
    static QF_MPOOL_EL(ReportEvt) poolSto[8];
    static QEvtPtr blinkyQ[4], consoleQ[8];
    static StackType_t blinkyStk[128], consoleStk[224];
    uint8_t b[8] = {0};

    time_init();
    HAL_Init();
    clock_init();
    SystemCoreClockUpdate();
    time_init();
    gpio_init();
    uart_init();
    uart_printf("\r\nBANNER fw=check build=%s\r\n", FW_VERSION);
    report("clock", SystemCoreClock == 48000000U, (long)SystemCoreClock);

    uint32_t t0 = time_us();
    HAL_Delay(100U);
    long dt = (long)(time_us() - t0);
    report("timer_us", dt >= 100000 && dt < 103000, dt);

    report("i2c_init", i2c_init() == HAL_OK, 0);
    HAL_StatusTypeDef st = HAL_I2C_Mem_Read(&hi2c1, MPU_ADDR, 0x75U, 1U, b, 1U, 20U);
    report("mpu6050_id", st == HAL_OK && b[0] == 0x68U, b[0]);
    b[0] = 0U;  /* PWR_MGMT_1 */
    (void)HAL_I2C_Mem_Write(&hi2c1, MPU_ADDR, 0x6BU, 1U, b, 1U, 20U);
    t0 = time_us();
    st = HAL_I2C_Mem_Read(&hi2c1, MPU_ADDR, 0x3BU, 1U, b, 6U, 20U);
    dt = (long)(time_us() - t0);
    report("mpu6050_az", st == HAL_OK, (int16_t)(((uint16_t)b[4] << 8) | b[5]));
    report("i2c_read6_us", st == HAL_OK, dt);
    b[0] = 0xA5U; b[1] = 0x5AU;
    st = HAL_I2C_Mem_Write(&hi2c1, RTC_ADDR, 0x08U, 1U, b, 2U, 20U);
    b[0] = b[1] = 0U;
    if (st == HAL_OK) { st = HAL_I2C_Mem_Read(&hi2c1, RTC_ADDR, 0x08U, 1U, b, 2U, 20U); }
    report("ds1307_ram", st == HAL_OK && b[0] == 0xA5U && b[1] == 0x5AU, b[0]);
    int const adc = adc_read();
    report("adc_pot", adc >= 0, adc);

    QF_init();
    QF_poolInit(poolSto, sizeof(poolSto), sizeof(poolSto[0]));
    QActive_ctor(AO_Blinky, Q_STATE_CAST(&Blinky_initial));
    QTimeEvt_ctorX(&l_blinky.tick, AO_Blinky, TICK_SIG, 0U);
    QActive_ctor(AO_Console, Q_STATE_CAST(&Console_initial));
    QActive_setAttr(AO_Blinky, TASK_NAME_ATTR, "Blinky");
    QActive_setAttr(AO_Console, TASK_NAME_ATTR, "Console");
    QActive_start(AO_Console, 2U, consoleQ, Q_DIM(consoleQ), consoleStk, sizeof(consoleStk), (void *)0);
    QActive_start(AO_Blinky, 1U, blinkyQ, Q_DIM(blinkyQ), blinkyStk, sizeof(blinkyStk), (void *)0);
    return QF_run();
}
