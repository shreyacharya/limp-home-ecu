/**
 * @file peer_node.c
 * @brief Runs peer_sim on FDCAN2 and logs the ECU_EVENT frames it hears.
 *
 * Press the user button (SW3) to step the heartbeat: running -> stopped -> frozen -> running.
 * Note: PB12/PB13 also reach the USB3320 PHY through R53/R54 (0 ohm); remove those if
 * FDCAN2 sees no traffic.
 */
#include "app_signals.h"
#include "bsp.h"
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

static const bsp_fdcan_filter_t peer_filters[] = { { MSG_ID_ECU_EVENT, 0u } };
static const char *const ecu_state_names[] = { "NORMAL", "LIMP", "SAFE_OFF", "?" };

static const char *state_name(uint8_t state)
{
    return ecu_state_names[state < 3u ? state : 3u];
}

static void log_ecu_events(void)
{
    can_frame_t frame;
    while (bsp_fdcan_read(BSP_FDCAN_PEER, 0u, &frame)) {
        bsp_log("peer: ECU_EVENT %s -> %s faults=0x%02x", state_name(frame.data[EVENT_FROM]),
                state_name(frame.data[EVENT_TO]), frame.data[EVENT_FAULTS]);
    }
}

static void peer_task(void *arg)
{
    (void)arg;
    peer_sim_t peer;
    peer_sim_init(&peer, PEER_SETPOINT_PM, bsp_millis());
    peer_hb_mode_t shown = peer.mode;
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(PEER_STEP_MS));
        can_frame_t out[PEER_SIM_MAX_FRAMES];
        uint8_t count = peer_sim_step(&peer, bsp_button_pressed(), bsp_millis(), out);
        for (uint8_t i = 0; i < count; i++) {
            (void)bsp_fdcan_send(BSP_FDCAN_PEER, &out[i]);
        }
        if (peer.mode != shown) {
            shown = peer.mode;
            bsp_log("peer: heartbeat %s", peer_sim_mode_name(shown));
        }
        log_ecu_events();
    }
}

void peer_node_start(void)
{
    static StaticTask_t tcb;
    static StackType_t  stack[PEER_STACK_WORDS];
    bsp_fdcan_cfg_t cfg = {
        .mode = BSP_FDCAN_NORMAL,
        .filters = peer_filters,
        .filter_count = 1u,
        .event_hook = NULL,
    };
    if (!bsp_fdcan_default_timing(&cfg) || !bsp_fdcan_init(BSP_FDCAN_PEER, &cfg)) {
        bsp_log("peer: FDCAN2 start FAILED");
        return;
    }
    (void)xTaskCreateStatic(peer_task, "peer", PEER_STACK_WORDS, NULL, PEER_PRIORITY, stack, &tcb);
    bsp_log("peer: on-board peer running on FDCAN2 (press SW3 to inject faults)");
}
