/**
 * @file loopback_demo.c
 * @brief Task 5 experiments on FDCAN1 in internal loopback (no transceiver or bus needed).
 *
 * A: classic 8-byte frame passes the 0x123 filter; 0x124 is rejected in hardware.
 * B: FD + BRS 64-byte frame comes back intact; a 13-byte frame is padded to 16 with 0xCC.
 * C: register dump, to decode NBTP/DBTP by hand.
 * Temporary: replaced by the CanRx and Com tasks in Task 9.
 */
#include <string.h>

#include "bsp.h"
#include "bsp_fdcan.h"
#include "loopback_demo.h"
#include "FreeRTOS.h"
#include "task.h"

#define DEMO_ID        0x123u
#define DEMO_OTHER_ID  0x124u
#define RX_WAIT_MS     20u

static const bsp_fdcan_filter_t demo_filters[] = { { DEMO_ID, 0u } };

static bool wait_for_frame(can_frame_t *frame)
{
    for (uint32_t waited = 0; waited < RX_WAIT_MS; waited++) {
        if (bsp_fdcan_read(BSP_FDCAN_ECU, 0u, frame)) {
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return false;
}

static void log_frame(const can_frame_t *frame)
{
    bsp_log("rx id=0x%03lx len=%u fd=%u brs=%u data=%02x %02x %02x %02x .. last=%02x",
            (unsigned long)frame->id, frame->len, (frame->flags & CAN_FLAG_FD) != 0u,
            (frame->flags & CAN_FLAG_BRS) != 0u, frame->data[0], frame->data[1], frame->data[2],
            frame->data[3], frame->data[frame->len - 1u]);
}

static bool check(const char *what, bool ok)
{
    bsp_log("loopback: %-34s %s", what, ok ? "PASS" : "FAIL");
    return ok;
}

/* Send one frame and return what came back (false = nothing within RX_WAIT_MS). */
static bool round_trip(uint32_t id, uint8_t len, uint8_t flags, can_frame_t *received)
{
    can_frame_t frame = { .id = id, .len = len, .flags = flags };
    for (uint8_t i = 0; i < len; i++) {
        frame.data[i] = i;
    }
    if (!bsp_fdcan_send(BSP_FDCAN_ECU, &frame)) {
        bsp_log("loopback: send id=0x%03lx failed", (unsigned long)id);
        return false;
    }
    bool got = wait_for_frame(received);
    if (got) {
        log_frame(received);
    }
    return got;
}

static bool experiment_a_classic_and_filter(void)
{
    can_frame_t rx;
    bool ok = check("A classic 8 bytes received",
                    round_trip(DEMO_ID, 8u, 0u, &rx) && rx.len == 8u && rx.flags == 0u);
    ok &= check("A id 0x124 rejected by the filter", !round_trip(DEMO_OTHER_ID, 8u, 0u, &rx));
    return ok;
}

static bool experiment_b_fd_brs(void)
{
    can_frame_t rx;
    uint8_t expected[CAN_MAX_LEN];
    for (uint8_t i = 0; i < CAN_MAX_LEN; i++) {
        expected[i] = i;
    }
    bool ok = check("B FD+BRS 64 bytes intact",
                    round_trip(DEMO_ID, 64u, CAN_FLAG_FD | CAN_FLAG_BRS, &rx) && rx.len == 64u &&
                    rx.flags == (CAN_FLAG_FD | CAN_FLAG_BRS) && memcmp(rx.data, expected, 64u) == 0);
    ok &= check("B 13 bytes padded to 16 with 0xCC",
                round_trip(DEMO_ID, 13u, CAN_FLAG_FD | CAN_FLAG_BRS, &rx) && rx.len == 16u &&
                rx.data[12] == 12u && rx.data[13] == BSP_FDCAN_PADDING && rx.data[15] == BSP_FDCAN_PADDING);
    return ok;
}

static void loopback_demo_task(void *arg)
{
    (void)arg;
    bsp_fdcan_cfg_t cfg = {
        .mode = BSP_FDCAN_INTERNAL_LOOPBACK,
        .filters = demo_filters,
        .filter_count = 1u,
    };
    bool ok = bsp_fdcan_default_timing(&cfg);
    bsp_log("fdcan timing: nominal presc=%u seg1=%u seg2=%u sjw=%u | data presc=%u seg1=%u seg2=%u sjw=%u",
            cfg.nominal.prescaler, cfg.nominal.seg1, cfg.nominal.seg2, cfg.nominal.sjw,
            cfg.data.prescaler, cfg.data.seg1, cfg.data.seg2, cfg.data.sjw);
    ok = ok && check("init FDCAN1 internal loopback", bsp_fdcan_init(BSP_FDCAN_ECU, &cfg));
    if (ok) {
        ok &= experiment_a_classic_and_filter();
        ok &= experiment_b_fd_brs();
        bsp_fdcan_dump_regs(BSP_FDCAN_ECU);
    }
    bsp_log("loopback: %s", ok ? "ALL PASS" : "FAILED");
    vTaskSuspend(NULL);
}

void loopback_demo_start(void)
{
    static StaticTask_t tcb;
    static StackType_t  stack[512];
    (void)xTaskCreateStatic(loopback_demo_task, "Loopback", 512u, NULL, 2u, stack, &tcb);
}
