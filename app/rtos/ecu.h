/**
 * @file ecu.h
 * @brief The ECU objects shared by the RTOS tasks, and the glue that binds them to the board.
 *
 * One mutex (ecu_lock) guards every object below except wdg and stats, which are
 * written with atomic or per-task operations. Tasks hold it only for one step.
 */
#ifndef ECU_H
#define ECU_H

#include <stdbool.h>
#include <stdint.h>

#include "FreeRTOS.h"
#include "semphr.h"
#include "task.h"

#include "app_can.h"
#include "app_ctrl.h"
#include "diag_link.h"
#include "diag_store.h"
#include "rt_stats.h"
#include "wdg_supervisor.h"

/** Task order of spec §8; also the order of the per-task figures in ECU_STATUS and DIDs 0x0102/0x0103. */
typedef enum {
    ECU_TASK_WDG = 0,
    ECU_TASK_CANRX,
    ECU_TASK_CTRL,
    ECU_TASK_COM,
    ECU_TASK_DIAG,
    ECU_TASK_NVM,
    ECU_TASK_COUNT
} ecu_task_id_t;

/** What the Ctrl step wants logged; printed after the lock is released (UART is slow). */
typedef struct {
    bool              state_changed;
    ctrl_transition_t change;
    bool              recovery_started;
} ctrl_notes_t;

typedef struct {
    SemaphoreHandle_t lock;
    StaticSemaphore_t lock_buffer;
    diag_store_t      store;
    app_ctrl_t        ctrl;
    app_can_t         can;
    diag_link_t       diag;
    uds_cfg_t         uds_cfg;
    wdg_sup_t         wdg;
    rt_stats_t        stats;
    TaskHandle_t      tasks[ECU_TASK_COUNT];
    bool              reset_requested;   /**< UDS 0x11 answered; the Diag task resets. */
    ctrl_notes_t      ctrl_notes;        /**< Written and read by the Ctrl task only. */
} ecu_t;

extern ecu_t ecu;

extern const char *const ecu_task_names[ECU_TASK_COUNT];

void ecu_lock(void);
void ecu_unlock(void);

/** Create the mutex. Call before anything else in this file. */
void ecu_glue_create(void);

/** Bind control, CAN and diagnostics together, after diag_store_boot(). */
void ecu_glue_init(uint32_t now_ms);

/** Log what the last Ctrl step noted. Call from the Ctrl task without the lock. */
void ecu_log_ctrl_notes(void);

/** Start FDCAN1 in normal mode with the app filter table. */
bool ecu_can_start(void);

#endif /* ECU_H */
