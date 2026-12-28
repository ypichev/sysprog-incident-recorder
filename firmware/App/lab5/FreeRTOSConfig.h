#ifndef FREERTOS_CONFIG_H
#define FREERTOS_CONFIG_H
#include <stdint.h>
#ifndef SIM_MASK
#define SIM_MASK 1  /* 1: Wokwi, 0: board */
#endif
extern uint32_t SystemCoreClock;
uint32_t time_us(void);
void rtos_assert(char const *file, int line);
void trace_switch(char name, uint32_t prio);

#ifndef CFG_TICK
#define CFG_TICK 1000U
#endif
#ifndef CFG_STKCHK
#define CFG_STKCHK 2
#endif
#define configCPU_CLOCK_HZ                  (SystemCoreClock)
#define configTICK_RATE_HZ                  CFG_TICK
#define configTICK_TYPE_WIDTH_IN_BITS       TICK_TYPE_WIDTH_32_BITS
#define configUSE_PREEMPTION                1
#define configUSE_TIME_SLICING              1
#define configMAX_PRIORITIES                8  /* >= QF_MAX_ACTIVE */
#define configMINIMAL_STACK_SIZE            64  /* words */
#define configMAX_TASK_NAME_LEN             8
#define configUSE_IDLE_HOOK                 0
#define configUSE_TICK_HOOK                 1  /* QP time events */
#define configSUPPORT_STATIC_ALLOCATION     1
#define configKERNEL_PROVIDED_STATIC_MEMORY 1
#define configSUPPORT_DYNAMIC_ALLOCATION    0
#define configCHECK_FOR_STACK_OVERFLOW      CFG_STKCHK
#define configUSE_TIMERS                    0
#define configTIMER_TASK_STACK_DEPTH        configMINIMAL_STACK_SIZE
#define configUSE_MUTEXES                   0
#define configUSE_COUNTING_SEMAPHORES       0
#define configUSE_TASK_NOTIFICATIONS        1
#define configENABLE_MPU                    0
#define configUSE_TRACE_FACILITY            1
#define configGENERATE_RUN_TIME_STATS       1
#define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS()
#define portGET_RUN_TIME_COUNTER_VALUE()    time_us()
#define INCLUDE_vTaskDelay                  1
#define INCLUDE_xTaskDelayUntil             1
#define INCLUDE_vTaskPrioritySet            1
#define INCLUDE_uxTaskPriorityGet           1
#define INCLUDE_vTaskSuspend                1
#define INCLUDE_uxTaskGetStackHighWaterMark 1
#define INCLUDE_xTaskGetSchedulerState      1
#define INCLUDE_xTaskGetCurrentTaskHandle   1
#define configASSERT(x) do { if (!(x)) { rtos_assert(__FILE__, __LINE__); } } while (0)
void trace_queue_rx(void const *q, uint32_t waiting);

#define traceQUEUE_RECEIVE(pxQueue) trace_queue_rx((pxQueue), (pxQueue)->uxMessagesWaiting)
#define traceTASK_SWITCHED_IN() trace_switch(pxCurrentTCB->pcTaskName[0], pxCurrentTCB->uxPriority)
#define vPortSVCHandler     SVC_Handler
#define xPortPendSVHandler  PendSV_Handler
#define xPortSysTickHandler SysTick_Handler
#endif
