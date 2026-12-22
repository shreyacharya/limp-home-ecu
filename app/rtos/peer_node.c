/**
 * @file peer_node.c
 * @brief Runs peer_sim on FDCAN2, logs the ECU_EVENT frames it hears and, every
 *        10 s, the count, period, length and BRS flag of the ECU's cyclic frames.
 *
 * Press the user button (SW3) to step the heartbeat: running -> stopped -> frozen -> running.
 * After a bus-off (e.g. CAN_H shorted to CAN_L) the peer rejoins on its own, so the ECU's
 * bus-off test is not mixed up with a lost peer heartbeat.
 * Note: PB12/PB13 also reach the USB3320 PHY through R53/R54 (0 ohm); remove those if
 * FDCAN2 sees no traffic.
 */
#include "app_signals.h"
#include "bsp.h"
#include "bus_monitor.h"
#include "bsp_fdcan.h"
#include "peer_node.h"
#include "peer_sim.h"
#include "FreeRTOS.h"
#include "task.h"

#define PEER_STEP_MS        10u
#define PEER_SETPOINT_PM    500u
#define PEER_STACK_WORDS    384u
#define PEER_PRIORITY       2u
#define EVENT_FROM          0u     /* ECU_EVENT byte offsets (spec §5) */
#define EVENT_TO            1u
#define EVENT_FAULTS        2u
#define MONITOR_FIFO        1u     /* cyclic ECU frames, timestamped in the interrupt */
#define MONITOR_WINDOW_MS   10000u

static const bsp_fdcan_filter_t peer_filters[] = {
    { MSG_ID_ECU_EVENT, 0u },
    { MSG_ID_ECU_HB, MONITOR_FIFO },
    { MSG_ID_ECU_STATUS, MONITOR_FIFO },
};
static const uint32_t monitored_ids[] = { MSG_ID_ECU_HB, MSG_ID_ECU_STATUS };
static bus_monitor_t monitor;
static volatile uint32_t event_rx_ms;     /* arrival of the latest ECU_EVENT (interrupt) */
static uint32_t last_fresh_hb_ms;         /* last PEER_HB sent with a new counter */
static const char *const ecu_state_names[] = { "NORMAL", "LIMP", "SAFE_OFF", "?" };

static const char *state_name(uint8_t state)
{
    return ecu_state_names[state < 3u ? state : 3u];
}

/* The gap shows the supervision delay: LIMP is due 300 ms after the last fresh heartbeat. */
static void log_ecu_events(void)
{
    can_frame_t frame;
    while (bsp_fdcan_read(BSP_FDCAN_PEER, 0u, &frame)) {
        bsp_log("peer: ECU_EVENT %s -> %s faults=0x%02x, %u ms after the last fresh PEER_HB",
                state_name(frame.data[EVENT_FROM]), state_name(frame.data[EVENT_TO]), frame.data[EVENT_FAULTS],
                (unsigned)(event_rx_ms - last_fresh_hb_ms));
    }
}

/* FDCAN2 interrupt: take the frame's arrival time here, not at the next 10 ms poll. */
static void peer_event_hook(bsp_fdcan_port_t port, uint32_t events)
{
    uint32_t now_ms = (uint32_t)xTaskGetTickCountFromISR();
    if ((events & BSP_FDCAN_EV_RX0) != 0u) {
        event_rx_ms = now_ms;
    }
    if ((events & BSP_FDCAN_EV_RX1) == 0u) {
        return;
    }
    can_frame_t frame;
    while (bsp_fdcan_read(port, MONITOR_FIFO, &frame)) {
        bus_monitor_record(&monitor, &frame, now_ms);
    }
}

static void log_monitor(void)
{
    bus_monitor_t window;
    taskENTER_CRITICAL();
    window = monitor;
    bus_monitor_new_window(&monitor);
    taskEXIT_CRITICAL();
    for (uint8_t i = 0; i < bus_monitor_count(&window); i++) {
        const bus_monitor_entry_t *e = bus_monitor_entry(&window, i);
        bsp_log("peer: rx 0x%03x n=%u len=%u %s brs=%u period=%u..%u ms", (unsigned)e->id,
                (unsigned)e->frames, (unsigned)e->len, (e->flags & CAN_FLAG_FD) != 0u ? "FD" : "classic",
                (e->flags & CAN_FLAG_BRS) != 0u ? 1u : 0u, e->has_period ? (unsigned)e->min_period_ms : 0u,
                (unsigned)e->max_period_ms);
    }
}

static void rejoin_after_bus_off(bool *was_bus_off)
{
    can_bus_status_t status;
    bsp_fdcan_get_status(BSP_FDCAN_PEER, &status);
    if (status.bus_off) {
        if (!*was_bus_off) {
            bsp_log("peer: bus-off, rejoining");
        }
        bsp_fdcan_recover(BSP_FDCAN_PEER);
    }
    *was_bus_off = status.bus_off;
}

static void peer_task(void *arg)
{
    (void)arg;
    peer_sim_t peer;
    peer_sim_init(&peer, PEER_SETPOINT_PM, bsp_millis());
    peer_hb_mode_t shown = peer.mode;
    int16_t last_counter = -1;
    bool was_bus_off = false;
    TickType_t wake = xTaskGetTickCount();
    uint32_t next_monitor_ms = bsp_millis() + MONITOR_WINDOW_MS;
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(PEER_STEP_MS));
        can_frame_t out[PEER_SIM_MAX_FRAMES];
        uint8_t count = peer_sim_step(&peer, bsp_button_pressed(), bsp_millis(), out);
        for (uint8_t i = 0; i < count; i++) {
            if (bsp_fdcan_send(BSP_FDCAN_PEER, &out[i]) && out[i].id == MSG_ID_PEER_HB &&
                out[i].data[0] != last_counter) {
                last_counter = out[i].data[0];
                last_fresh_hb_ms = bsp_millis();
            }
        }
        if (peer.mode != shown) {
            shown = peer.mode;
            bsp_log("peer: heartbeat %s", peer_sim_mode_name(shown));
        }
        rejoin_after_bus_off(&was_bus_off);
        log_ecu_events();
        if ((int32_t)(bsp_millis() - next_monitor_ms) >= 0) {
            next_monitor_ms += MONITOR_WINDOW_MS;
            log_monitor();
        }
    }
}

void peer_node_start(void)
{
    static StaticTask_t tcb;
    static StackType_t  stack[PEER_STACK_WORDS];
    bsp_fdcan_cfg_t cfg = {
        .mode = BSP_FDCAN_NORMAL,
        .filters = peer_filters,
        .filter_count = (uint8_t)(sizeof(peer_filters) / sizeof(peer_filters[0])),
        .event_hook = peer_event_hook,
    };
    bus_monitor_init(&monitor, monitored_ids, (uint8_t)(sizeof(monitored_ids) / sizeof(monitored_ids[0])));
    if (!bsp_fdcan_default_timing(&cfg) || !bsp_fdcan_init(BSP_FDCAN_PEER, &cfg)) {
        bsp_log("peer: FDCAN2 start FAILED");
        return;
    }
    (void)xTaskCreateStatic(peer_task, "peer", PEER_STACK_WORDS, NULL, PEER_PRIORITY, stack, &tcb);
    bsp_log("peer: on-board peer running on FDCAN2 (press SW3 to inject faults)");
}
