/**
 * @file tasks.c
 * @brief The RTOS tasks of spec §8 (static allocation) and the boot order.
 *
 * Boot: only Nvm and Stats are created before the scheduler starts. Nvm loads the
 * DTCs (this may erase flash, so it needs the scheduler), binds the ECU objects,
 * starts FDCAN1 and then creates CanRx, Ctrl, Com, Diag and finally Wdg, which
 * starts the IWDG.
 *
 * Built with -DECU_LOOPBACK_DEMO=ON, only the Task 5 FDCAN loopback experiments run.
 * Built with -DECU_ONBOARD_PEER=ON, FDCAN2 also plays the peer node (wire J7 to J8).
 */
#include "bsp.h"
#include "bsp_fdcan.h"
#include "bsp_flash.h"
#include "bsp_system.h"
#include "ecu.h"
#include "loopback_demo.h"
#include "peer_node.h"
#include "tasks.h"
#include "stm32h7xx_hal.h"

#define WDG_PERIOD_MS    100u
#define CTRL_PERIOD      CTRL_PERIOD_MS
#define DIAG_PERIOD      DIAG_TICK_MS
#define CANRX_IDLE_MS    50u      /* wake without frames, to check in with the watchdog */
#define NVM_IDLE_MS      100u     /* also picks up the save queued by a UDS 0x14 */
#define RESET_DELAY_MS   20u      /* let the 0x11 response leave before resetting */
#define STATS_PERIOD_MS  10000u

/** Everything xTaskCreateStatic needs for one task. */
typedef struct {
    TaskFunction_t  run;
    uint16_t        stack_words;
    UBaseType_t     priority;
    StackType_t    *stack;
    StaticTask_t   *tcb;
} task_def_t;

static void wdg_task(void *arg);
static void canrx_task(void *arg);
static void ctrl_task(void *arg);
static void com_task(void *arg);
static void diag_task(void *arg);
static void nvm_task(void *arg);

static StackType_t  wdg_stack[256], canrx_stack[512], ctrl_stack[512], com_stack[512], diag_stack[1024],
                    nvm_stack[512];
static StaticTask_t tcbs[ECU_TASK_COUNT];

/* Spec §8: priority, stack size. */
static const task_def_t task_defs[ECU_TASK_COUNT] = {
    [ECU_TASK_WDG]   = { wdg_task,   256u,  6u, wdg_stack,   &tcbs[ECU_TASK_WDG] },
    [ECU_TASK_CANRX] = { canrx_task, 512u,  5u, canrx_stack, &tcbs[ECU_TASK_CANRX] },
    [ECU_TASK_CTRL]  = { ctrl_task,  512u,  4u, ctrl_stack,  &tcbs[ECU_TASK_CTRL] },
    [ECU_TASK_COM]   = { com_task,   512u,  4u, com_stack,   &tcbs[ECU_TASK_COM] },
    [ECU_TASK_DIAG]  = { diag_task,  1024u, 3u, diag_stack,  &tcbs[ECU_TASK_DIAG] },
    [ECU_TASK_NVM]   = { nvm_task,   512u,  2u, nvm_stack,   &tcbs[ECU_TASK_NVM] },
};

static void create_task(ecu_task_id_t id)
{
    const task_def_t *def = &task_defs[id];
    ecu.tasks[id] = xTaskCreateStatic(def->run, ecu_task_names[id], def->stack_words, NULL, def->priority,
                                      def->stack, def->tcb);
}

/* ---------- execution time ---------- */

static uint32_t work_start(void)
{
    return bsp_cycles();
}

static void work_done(ecu_task_id_t id, uint32_t start)
{
    rt_stats_record(&ecu.stats, (uint8_t)id, bsp_cycles_to_us(bsp_cycles() - start));
}

/* ---------- Wdg: feed the IWDG only when every task checked in ---------- */

static void wdg_task(void *arg)
{
    (void)arg;
    bool stopped = false;
    bsp_iwdg_start();
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(WDG_PERIOD_MS));
        uint32_t start = work_start();
        if (!stopped && wdg_sup_should_feed(&ecu.wdg)) {
            bsp_iwdg_feed();
        } else if (!stopped) {
            /* Stop feeding for good: the IWDG resets the chip within 500 ms. */
            stopped = true;
            uint8_t missing = (uint8_t)wdg_sup_missing(&ecu.wdg);
            bsp_record_missing_alive(missing);
            bsp_log("wdg: missing=0x%02x, reset follows", missing);
        }
        work_done(ECU_TASK_WDG, start);
    }
}

/* ---------- CanRx: drain both Rx FIFOs when the interrupt says so ---------- */

static void canrx_task(void *arg)
{
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(CANRX_IDLE_MS));
        wdg_sup_checkin(&ecu.wdg, WDG_TASK_CANRX);
        uint32_t start = work_start();
        uint32_t frames = 0;
        can_frame_t frame;
        while (bsp_fdcan_read(BSP_FDCAN_ECU, CAN_FIFO_CONTROL, &frame) ||
               bsp_fdcan_read(BSP_FDCAN_ECU, CAN_FIFO_DIAGNOSTIC, &frame)) {
            ecu_lock();
            app_can_on_rx_frame(&ecu.can, &frame, bsp_millis());
            ecu_unlock();
            frames++;
        }
        if (frames > 0u) {
            work_done(ECU_TASK_CANRX, start);
        }
    }
}

/* ---------- Ctrl: supervision, bus-off manager, FSM, output, DTC monitors ---------- */

static void log_bus_change(const can_bus_status_t *status, bool *was_bus_off)
{
    if (status->bus_off && !*was_bus_off) {
        bsp_log("can: BUS-OFF tec=%u", status->tec);
    } else if (!status->bus_off && *was_bus_off) {
        bsp_log("can: recovered");
    }
    *was_bus_off = status->bus_off;
}

static void ctrl_task(void *arg)
{
    (void)arg;
    bool was_bus_off = false;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(CTRL_PERIOD));
        uint32_t start = work_start();
        can_bus_status_t status;
        bsp_fdcan_get_status(BSP_FDCAN_ECU, &status);
        log_bus_change(&status, &was_bus_off);
        ctrl_bus_t bus = {
            .bus_off = status.bus_off,
            .error_passive = status.error_passive,
            .tec = status.tec,
            .rec = status.rec,
        };
        ecu_lock();
        app_ctrl_step(&ecu.ctrl, &bus, bsp_millis());
        ecu_unlock();
        wdg_sup_checkin(&ecu.wdg, WDG_TASK_CTRL);
        work_done(ECU_TASK_CTRL, start);
    }
}

/* ---------- Com: cyclic and event frames ---------- */

static void com_task(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(APP_CAN_TICK_MS));
        uint32_t start = work_start();
        ecu_lock();
        app_can_com_tick(&ecu.can, bsp_millis());
        ecu_unlock();
        wdg_sup_checkin(&ecu.wdg, WDG_TASK_COM);
        work_done(ECU_TASK_COM, start);
    }
}

/* ---------- Diag: ISO-TP and UDS ---------- */

static void diag_task(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(DIAG_PERIOD));
        uint32_t start = work_start();
        ecu_lock();
        diag_link_tick(&ecu.diag, bsp_millis());
        bool reset = ecu.reset_requested;
        ecu_unlock();
        wdg_sup_checkin(&ecu.wdg, WDG_TASK_DIAG);
        work_done(ECU_TASK_DIAG, start);
        if (reset) {
            bsp_log("uds: ecu reset");
            vTaskDelay(pdMS_TO_TICKS(RESET_DELAY_MS));
            NVIC_SystemReset();
        }
    }
}

/* ---------- Nvm: boot, then flash saves ---------- */

static void nvm_checkin(void)
{
    wdg_sup_checkin(&ecu.wdg, WDG_TASK_NVM);
}

static void log_nvm_boot(void)
{
    const nvm_load_report_t *report = &ecu.store.boot_report;
    bsp_log("nvm: copy A state=%u seq=%lu, copy B state=%u seq=%lu, used=%d", report->state[0],
            (unsigned long)report->seq[0], report->state[1], (unsigned long)report->seq[1], report->used);
}

static void boot_ecu(void)
{
    diag_store_boot(&ecu.store, bsp_flash_nvm_ops(), bsp_millis());
    log_nvm_boot();
    ecu_glue_init(bsp_millis());
    if (!ecu_can_start()) {
        bsp_log("can: FDCAN1 start FAILED");
    } else if (ECU_ONBOARD_PEER) {
        peer_node_start();
    }
    bsp_flash_set_wait_hook(nvm_checkin);
    create_task(ECU_TASK_CANRX);
    create_task(ECU_TASK_CTRL);
    create_task(ECU_TASK_COM);
    create_task(ECU_TASK_DIAG);
    create_task(ECU_TASK_WDG);   /* last: starts the IWDG once every task exists */
    bsp_log("boot: tasks running");
}

static void run_one_save(void)
{
    diag_save_job_t job;
    ecu_lock();
    bool due = diag_store_begin_save(&ecu.store, &job);
    ecu_unlock();
    if (!due) {
        return;
    }
    uint32_t start = work_start();
    bool saved = diag_store_write(&ecu.store, &job);   /* slow: erases flash, lock not held */
    ecu_lock();
    diag_store_end_save(&ecu.store, &job, saved);
    ecu_unlock();
    work_done(ECU_TASK_NVM, start);
    if (!saved) {
        bsp_log("nvm: save FAILED");
    }
}

static void nvm_task(void *arg)
{
    (void)arg;
    boot_ecu();
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(NVM_IDLE_MS));
        nvm_checkin();
        run_one_save();
    }
}

/* ---------- Stats: one log line per task every 10 s (lowest priority) ---------- */

static void stats_task(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(STATS_PERIOD_MS));
        for (uint8_t id = 0; id < ECU_TASK_COUNT; id++) {
            TaskHandle_t handle = ecu.tasks[id];
            bsp_log("stats: %-5s max=%uus avg=%luus hwm=%luw", ecu_task_names[id],
                    rt_stats_max_us(&ecu.stats, id), (unsigned long)rt_stats_avg_us(&ecu.stats, id),
                    handle != NULL ? (unsigned long)uxTaskGetStackHighWaterMark(handle) : 0ul);
        }
    }
}

void tasks_start(void)
{
    static StaticTask_t stats_tcb;
    static StackType_t  stats_stack[384];
    if (ECU_LOOPBACK_DEMO) {
        loopback_demo_start();
    } else {
        ecu_glue_create();
        create_task(ECU_TASK_NVM);
        (void)xTaskCreateStatic(stats_task, "stats", 384u, NULL, 1u, stats_stack, &stats_tcb);
    }
    vTaskStartScheduler();
}
