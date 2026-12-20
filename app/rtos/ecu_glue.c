/**
 * @file ecu_glue.c
 * @brief Callbacks that connect the portable ECU logic to the board and the RTOS.
 */
#include <string.h>

#include "bsp.h"
#include "bsp_fdcan.h"
#include "bsp_system.h"
#include "ecu.h"
#include "uds_dids.h"

ecu_t ecu;

const char *const ecu_task_names[ECU_TASK_COUNT] = { "wdg", "canrx", "ctrl", "com", "diag", "nvm" };

static const char *const state_names[] = { "NORMAL", "LIMP", "SAFE_OFF" };

void ecu_lock(void)
{
    (void)xSemaphoreTake(ecu.lock, portMAX_DELAY);
}

void ecu_unlock(void)
{
    (void)xSemaphoreGive(ecu.lock);
}

void ecu_glue_create(void)
{
    ecu.lock = xSemaphoreCreateMutexStatic(&ecu.lock_buffer);
}

/* ---------- control hooks (called from the Ctrl task, lock held) ---------- */

static void set_output(uint16_t output_pm, void *ctx)
{
    (void)ctx;
    bsp_output_set_permille(output_pm);
}

static void state_changed(const ctrl_transition_t *change, void *ctx)
{
    (void)ctx;
    bsp_led_set(BSP_LED_LIMP, change->to == ECU_LIMP);
    bsp_led_set(BSP_LED_SAFE, change->to == ECU_SAFE_OFF);
    app_can_report_change(&ecu.can, change);
    ecu.ctrl_notes.state_changed = true;
    ecu.ctrl_notes.change = *change;
}

static void start_busoff_recovery(void *ctx)
{
    (void)ctx;
    bsp_fdcan_recover(BSP_FDCAN_ECU);
    ecu.ctrl_notes.recovery_started = true;
}

static void request_nvm_save(void *ctx)
{
    (void)ctx;
    diag_store_request_save(&ecu.store);
    if (ecu.tasks[ECU_TASK_NVM] != NULL) {
        xTaskNotifyGive(ecu.tasks[ECU_TASK_NVM]);
    }
}

static const ctrl_io_t ctrl_io = {
    .set_output = set_output,
    .state_changed = state_changed,
    .start_busoff_recovery = start_busoff_recovery,
    .request_nvm_save = request_nvm_save,
    .ctx = NULL,
};

void ecu_log_ctrl_notes(void)
{
    ctrl_notes_t *notes = &ecu.ctrl_notes;
    if (notes->recovery_started) {
        bsp_log("can: recovery started");
    }
    if (notes->state_changed) {
        bsp_log("fsm: %s -> %s faults=0x%02x", state_names[notes->change.from],
                state_names[notes->change.to], notes->change.fault_bits);
    }
    notes->recovery_started = false;
    notes->state_changed = false;
}

/* ---------- per-task figures (ECU_STATUS, DIDs 0x0102 / 0x0103) ---------- */

static void read_stack_marks(uint16_t out[ECU_TASK_COUNT])
{
    for (uint8_t task = 0; task < ECU_TASK_COUNT; task++) {
        /* NULL would mean "the calling task": report 0 for a task not created yet. */
        TaskHandle_t handle = ecu.tasks[task];
        out[task] = handle != NULL ? (uint16_t)uxTaskGetStackHighWaterMark(handle) : 0u;
    }
}

static void read_max_exec(uint16_t out[ECU_TASK_COUNT])
{
    for (uint8_t task = 0; task < ECU_TASK_COUNT; task++) {
        out[task] = rt_stats_max_us(&ecu.stats, task);
    }
}

static void status_stats(uint16_t max_exec_us[RT_TASK_COUNT], uint16_t stack_hwm[RT_TASK_COUNT], void *ctx)
{
    (void)ctx;
    read_max_exec(max_exec_us);
    read_stack_marks(stack_hwm);
}

/* ---------- live values for the DIDs (Diag task, lock held) ---------- */

static uint8_t did_ecu_state(void)
{
    ecu_status_sig_t status;
    app_ctrl_get_status(&ecu.ctrl, &status);
    return (uint8_t)status.state;
}

static void did_bus(uint8_t *tec, uint8_t *rec, uint8_t *busoff_count)
{
    ecu_status_sig_t status;
    app_ctrl_get_status(&ecu.ctrl, &status);
    *tec = status.tec;
    *rec = status.rec;
    *busoff_count = status.busoff_count;
}

static void did_reset_reason(uint8_t *reason, uint8_t *missing_alive_bits)
{
    *reason = (uint8_t)bsp_reset_reason();
    *missing_alive_bits = bsp_reset_missing_alive();
}

static const uds_dids_src_t did_sources = {
    .ecu_state = did_ecu_state,
    .bus = did_bus,
    .stack_hwm = read_stack_marks,
    .max_exec = read_max_exec,
    .reset_reason = did_reset_reason,
};

static void request_reset(uint8_t reset_type, void *ctx)
{
    (void)reset_type;
    (void)ctx;
    ecu.reset_requested = true;
}

void ecu_glue_init(uint32_t now_ms)
{
    wdg_sup_init(&ecu.wdg, WDG_ALL_TASKS_MASK);
    rt_stats_init(&ecu.stats);
    app_ctrl_init(&ecu.ctrl, &ctrl_io, diag_store_dtcs(&ecu.store), now_ms);

    uds_dids_bind(&did_sources);
    ecu.uds_cfg.dids = uds_dids_table(&ecu.uds_cfg.did_count);
    ecu.uds_cfg.dtc = diag_store_dtcs(&ecu.store);
    ecu.uds_cfg.request_reset = request_reset;
    ecu.uds_cfg.start_clear = diag_store_start_clear;
    ecu.uds_cfg.clear_status = diag_store_clear_status;
    ecu.uds_cfg.ctx = &ecu.store;
    diag_link_init(&ecu.diag, &ecu.uds_cfg, bsp_fdcan_send_ctx, BSP_FDCAN_CTX(BSP_FDCAN_ECU), now_ms);

    app_can_init(&ecu.can, &ecu.ctrl, &ecu.diag, bsp_fdcan_send_ctx, BSP_FDCAN_CTX(BSP_FDCAN_ECU), now_ms);
    app_can_set_stats_source(&ecu.can, status_stats, NULL);
}

/* ---------- CAN ---------- */

static void can_events(bsp_fdcan_port_t port, uint32_t events)
{
    (void)port;
    BaseType_t woken = pdFALSE;
    if ((events & (BSP_FDCAN_EV_RX0 | BSP_FDCAN_EV_RX1)) != 0u && ecu.tasks[ECU_TASK_CANRX] != NULL) {
        vTaskNotifyGiveFromISR(ecu.tasks[ECU_TASK_CANRX], &woken);
    }
    portYIELD_FROM_ISR(woken);
}

bool ecu_can_start(void)
{
    static bsp_fdcan_filter_t filters[BSP_FDCAN_MAX_FILTERS];
    uint8_t count = 0;
    const app_can_filter_t *table = app_can_filters(&count);
    if (count > BSP_FDCAN_MAX_FILTERS) {
        return false;
    }
    for (uint8_t i = 0; i < count; i++) {
        filters[i].id = table[i].id;
        filters[i].fifo = (uint8_t)table[i].fifo;
    }
    bsp_fdcan_cfg_t cfg = {
        .mode = BSP_FDCAN_NORMAL,
        .filters = filters,
        .filter_count = count,
        .event_hook = can_events,
    };
    return bsp_fdcan_default_timing(&cfg) && bsp_fdcan_init(BSP_FDCAN_ECU, &cfg);
}
