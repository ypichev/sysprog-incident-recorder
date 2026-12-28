/* Not part of FreeRTOS. Wokwi ignores PRIMASK, so interrupts are switched off in the NVIC
 * and SysTick/PendSV are postponed while ulSimMasked is set. Build with -D SIM_MASK=0 for a board. */
#include "FreeRTOS.h"
#include "task.h"
#if defined( SIM_MASK ) && ( SIM_MASK == 1 )
#include "stm32c0xx.h"
volatile uint32_t ulSimMasked, ulSimTick, ulSimSwitch;
/* lost PendSV requests, repeated by SysTick */
volatile uint32_t ulSimWant, ulSimLost;
void vSimSwitchContext( void ) { ulSimWant = 0U; vTaskSwitchContext(); }
static volatile uint32_t ulSaved;
uint32_t ulSimMask( void )
{
    __asm volatile ( "cpsid i" ::: "memory" );
    uint32_t const p = ulSimMasked;
    if( p == 0U )
    {
        ulSimMasked = 1U;
        ulSaved = NVIC->ISER[ 0 ];
        NVIC->ICER[ 0 ] = 0xFFFFFFFFU;
    }
    __asm volatile ( "" ::: "memory" );
    return p;
}
void vSimUnmask( uint32_t ulPrevious )
{
    __asm volatile ( "" ::: "memory" );
    if( ulPrevious != 0U ) { return; }
    if( ulSimMasked != 0U )
    {
        while( ulSimTick != 0U ) { ulSimTick--; if( xTaskIncrementTick() != pdFALSE ) { ulSimSwitch = 1U; } }
        NVIC->ISER[ 0 ] = ulSaved;
        ulSimMasked = 0U;
        if( ulSimSwitch != 0U ) { ulSimSwitch = 0U; ulSimWant = 1U; SCB->ICSR = SCB_ICSR_PENDSVSET_Msk; }
    }
    __asm volatile ( "cpsie i" ::: "memory" );
}
#endif
