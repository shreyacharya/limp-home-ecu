/**
 * @file rtos_hooks.c
 * @brief FreeRTOS hooks and the static memory of the idle and timer tasks.
 */
#include "bsp.h"
#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"

void bsp_fatal(void) __attribute__((noreturn));

void vApplicationStackOverflowHook(TaskHandle_t task, char *task_name)
{
    (void)task;
    bsp_log("fatal: stack overflow in %s", task_name);
    bsp_fatal();
}

void vApplicationGetIdleTaskMemory(StaticTask_t **tcb, StackType_t **stack, configSTACK_DEPTH_TYPE *stack_words)
{
    static StaticTask_t idle_tcb;
    static StackType_t  idle_stack[configMINIMAL_STACK_SIZE];
    *tcb = &idle_tcb;
    *stack = idle_stack;
    *stack_words = configMINIMAL_STACK_SIZE;
}

void vApplicationGetTimerTaskMemory(StaticTask_t **tcb, StackType_t **stack, configSTACK_DEPTH_TYPE *stack_words)
{
    static StaticTask_t timer_tcb;
    static StackType_t  timer_stack[configTIMER_TASK_STACK_DEPTH];
    *tcb = &timer_tcb;
    *stack = timer_stack;
    *stack_words = configTIMER_TASK_STACK_DEPTH;
}
