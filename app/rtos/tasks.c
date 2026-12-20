/**
 * @file tasks.c
 * @brief The RTOS tasks of spec §8 (static allocation) and the boot order.
 *
 * Boot: only Nvm and Stats are created before the scheduler starts. Nvm starts the
 * IWDG, loads the DTCs (reads only), binds the ECU objects, starts FDCAN1 and then
 * creates CanRx, Ctrl, Com, Diag and finally Wdg, which feeds the IWDG from then on.
 *
 * Execution times are measured while the task holds the ECU lock (the time spent
 * waiting for it is excluded); preemption by higher-priority tasks is still included.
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
#define NVM_IDLE_MS      50u      /* also picks up the save queued by a UDS 0x14 */
#define NVM_RETRY_MS     1000u    /* gap after a failed save before the next attempt */
#define RESET_DELAY_MS   20u      /* let the 0x11 response leave before resetting */
#define RESET_SAVE_WAIT_MS 5000u  /* a 0x11 reset first lets a pending DTC save finish */
#define RESET_POLL_MS    10u
#define STATS_PERIOD_MS  10000u

/* Every supervised task must check in at least twice per Wdg period, so that one late
 * wake-up or a log line cannot leave a whole window without its bit. */
_Static_assert(2u * CANRX_IDLE_MS <= WDG_PERIOD_MS, "CanRx checks in too rarely");
_Static_assert(2u * NVM_IDLE_MS <= WDG_PERIOD_MS, "Nvm checks in too rarely");
_Static_assert(2u * BSP_FLASH_WAIT_STEP_MS <= WDG_PERIOD_MS, "erase wait hook runs too rarely");
_Static_assert(2u * CTRL_PERIOD <= WDG_PERIOD_MS && 2u * APP_CAN_TICK_MS <= WDG_PERIOD_MS &&
               2u * DIAG_PERIOD <= WDG_PERIOD_MS, "a periodic task checks in too rarely");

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

static uint32_t work_cycles(uint32_t start)
{
    return bsp_cycles() - start;
}

static void record_cycles(ecu_task_id_t id, uint32_t cycles)
{
    rt_stats_record(&ecu.stats, (uint8_t)id, bsp_cycles_to_us(cycles));
}

static void work_done(ecu_task_id_t id, uint32_t start)
{
    record_cycles(id, work_cycles(start));
}

/* Take the lock, then start the clock: the wait for the lock is not execution time. */
static uint32_t lock_and_start(void)
{
    ecu_lock();
    return work_start();
}

/* ---------- Wdg: feed the IWDG only when every task checked in ---------- */

static void wdg_task(void *arg)
{
    (void)arg;
    bool stopped = false;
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
        uint32_t busy = 0;
        uint32_t frames = 0;
        can_frame_t frame;
        while (bsp_fdcan_read(BSP_FDCAN_ECU, CAN_FIFO_CONTROL, &frame) ||
               bsp_fdcan_read(BSP_FDCAN_ECU, CAN_FIFO_DIAGNOSTIC, &frame)) {
            uint32_t start = lock_and_start();
            app_can_on_rx_frame(&ecu.can, &frame, bsp_millis());
            busy += work_cycles(start);
            ecu_unlock();
            frames++;
        }
        if (frames > 0u) {
            record_cycles(ECU_TASK_CANRX, busy);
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
        can_bus_status_t status;
        bsp_fdcan_get_status(BSP_FDCAN_ECU, &status);
        log_bus_change(&status, &was_bus_off);
        ctrl_bus_t bus = {
            .bus_off = status.bus_off,
            .error_passive = status.error_passive,
            .tec = status.tec,
            .rec = status.rec,
        };
        uint32_t start = lock_and_start();
        app_ctrl_step(&ecu.ctrl, &bus, bsp_millis());
        uint32_t cycles = work_cycles(start);
        ecu_unlock();
        record_cycles(ECU_TASK_CTRL, cycles);
        ecu_log_ctrl_notes();   /* UART lines only after the lock is free */
        wdg_sup_checkin(&ecu.wdg, WDG_TASK_CTRL);
    }
}

/* ---------- Com: cyclic and event frames ---------- */

static void com_task(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(APP_CAN_TICK_MS));
        uint32_t start = lock_and_start();
        app_can_com_tick(&ecu.can, bsp_millis());
        uint32_t cycles = work_cycles(start);
        ecu_unlock();
        record_cycles(ECU_TASK_COM, cycles);
        wdg_sup_checkin(&ecu.wdg, WDG_TASK_COM);
    }
}

/* ---------- Diag: ISO-TP and UDS ---------- */

/* A 0x11 reset must not lose a DTC whose save is queued or still erasing flash. */
static void wait_for_dtc_save(void)
{
    if (ecu.tasks[ECU_TASK_NVM] != NULL) {
        xTaskNotifyGive(ecu.tasks[ECU_TASK_NVM]);
    }
    for (uint32_t waited = 0; waited < RESET_SAVE_WAIT_MS; waited += RESET_POLL_MS) {
        ecu_lock();
        bool idle = diag_store_idle(&ecu.store);
        ecu_unlock();
        if (idle) {
            return;
        }
        wdg_sup_checkin(&ecu.wdg, WDG_TASK_DIAG);
        vTaskDelay(pdMS_TO_TICKS(RESET_POLL_MS));
    }
    bsp_log("uds: reset without the pending DTC save (timeout)");
}

static void diag_task(void *arg)
{
    (void)arg;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(DIAG_PERIOD));
        uint32_t start = lock_and_start();
        diag_link_tick(&ecu.diag, bsp_millis());
        bool reset = ecu.reset_requested;
        uint32_t cycles = work_cycles(start);
        ecu_unlock();
        record_cycles(ECU_TASK_DIAG, cycles);
        wdg_sup_checkin(&ecu.wdg, WDG_TASK_DIAG);
        if (reset) {
            vTaskDelay(pdMS_TO_TICKS(RESET_DELAY_MS));   /* the 0x11 response leaves first */
            wait_for_dtc_save();
            bsp_log("uds: ecu reset");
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
    bsp_iwdg_start();   /* from here on a hang resets the chip; Wdg feeds it once created */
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

/* Returns false only if a save ran and failed (it is then queued again). */
static bool run_one_save(void)
{
    diag_save_job_t job;
    ecu_lock();
    bool due = diag_store_begin_save(&ecu.store, &job);
    ecu_unlock();
    if (!due) {
        return true;
    }
    uint32_t start = work_start();
    bool saved = diag_store_write(&ecu.store, &job);   /* slow: erases flash, lock not held */
    ecu_lock();
    diag_store_end_save(&ecu.store, &job, saved);
    ecu_unlock();
    work_done(ECU_TASK_NVM, start);
    if (!saved) {
        bsp_log("nvm: save FAILED, retry in %u ms", (unsigned)NVM_RETRY_MS);
    }
    return saved;
}

static void nvm_task(void *arg)
{
    (void)arg;
    boot_ecu();
    TickType_t retry_at = 0;
    bool waiting_to_retry = false;
    for (;;) {
        nvm_checkin();   /* before blocking: the first Wdg window must see this bit */
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(NVM_IDLE_MS));
        nvm_checkin();
        if (waiting_to_retry && (int32_t)(xTaskGetTickCount() - retry_at) < 0) {
            continue;
        }
        waiting_to_retry = !run_one_save();
        retry_at = xTaskGetTickCount() + pdMS_TO_TICKS(NVM_RETRY_MS);
        nvm_checkin();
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
