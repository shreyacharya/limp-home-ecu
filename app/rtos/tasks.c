/**
 * @file tasks.c
 * @brief Creates the RTOS tasks (static allocation) and starts the scheduler.
 *
 * Bring-up stage: one alive task. The Wdg, CanRx, Ctrl, Com, Diag and Nvm tasks
 * of spec §8 are added here as their drivers are wired to the board.
 */
#include "bsp.h"
#include "loopback_demo.h"
#include "tasks.h"
#include "FreeRTOS.h"
#include "task.h"

#define ALIVE_PERIOD_MS   1000u
#define ALIVE_STACK_WORDS 256u
#define ALIVE_PRIORITY    1u

static StaticTask_t alive_tcb;
static StackType_t  alive_stack[ALIVE_STACK_WORDS];

static void alive_task(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    uint32_t count = 0;
    bool led_on = false;
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(ALIVE_PERIOD_MS));
        led_on = !led_on;
        bsp_led_set(BSP_LED_LIMP, led_on);
        bsp_log("alive %lu t=%lu ms", (unsigned long)++count, (unsigned long)bsp_millis());
    }
}

void tasks_start(void)
{
    (void)xTaskCreateStatic(alive_task, "Alive", ALIVE_STACK_WORDS, NULL, ALIVE_PRIORITY, alive_stack, &alive_tcb);
    loopback_demo_start();
    vTaskStartScheduler();
}
