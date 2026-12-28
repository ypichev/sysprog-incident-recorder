#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H
#include <stdint.h>
extern uint32_t SystemCoreClock;
void assert_failed_rtos(const char *file, int line);

#define configCPU_CLOCK_HZ                  (SystemCoreClock)
#define configTICK_RATE_HZ                  1000U
#define configTICK_TYPE_WIDTH_IN_BITS       TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION                1
#define configUSE_TIME_SLICING              1
#define configMAX_PRIORITIES                8  /* >= QF_MAX_ACTIVE */
#define configMINIMAL_STACK_SIZE            64  /* words */
#define configMAX_TASK_NAME_LEN             8
#define configUSE_IDLE_HOOK                 0
#define configUSE_TICK_HOOK                 1  /* QP time events */
#define configSUPPORT_STATIC_ALLOCATION     1  /* required by the QP port */
#define configSUPPORT_DYNAMIC_ALLOCATION    0
#define configKERNEL_PROVIDED_STATIC_MEMORY 1
#define configCHECK_FOR_STACK_OVERFLOW      2
#define configUSE_TIMERS                    0
#define configTIMER_TASK_STACK_DEPTH        configMINIMAL_STACK_SIZE /* not used, needed to compile */
#define configUSE_MUTEXES                   0
#define configENABLE_MPU                    0
#define configCHECK_HANDLER_INSTALLATION    1

#define INCLUDE_vTaskDelay                  1
#define INCLUDE_vTaskSuspend                1
#define INCLUDE_uxTaskGetStackHighWaterMark 1

#define configASSERT(x) do { if (!(x)) assert_failed_rtos(__FILE__, __LINE__); } while (0)

#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
#define xPortSysTickHandler SysTick_Handler
#endif
