#include <string.h>

#include "unity.h"
#include "app_can.h"

/* ---- spies ----------------------------------------------------------- */

static can_frame_t sent[64];
static int         sent_count;

static bool spy_send(const can_frame_t *frame, void *ctx)
{
    (void)ctx;
    if (sent_count < 64) {
        sent[sent_count] = *frame;
    }
    sent_count++;
    return true;
}

static void ignore_output(uint16_t output_pm, void *ctx) { (void)output_pm; (void)ctx; }
static void ignore_change(const ctrl_transition_t *change, void *ctx) { (void)change; (void)ctx; }
static void ignore_event(void *ctx) { (void)ctx; }

static const ctrl_io_t quiet_io = {
    .set_output = ignore_output,
    .state_changed = ignore_change,
    .start_busoff_recovery = ignore_event,
    .request_nvm_save = ignore_event,
};

static uds_clear_status_t clear_ok(void *ctx) { (void)ctx; return UDS_CLEAR_OK; }
static bool start_clear(void *ctx) { (void)ctx; return true; }
static void reset(uint8_t type, void *ctx) { (void)type; (void)ctx; }

/* ---- fixture --------------------------------------------------------- */

static app_can_t   can;
static app_ctrl_t  ctrl;
static diag_link_t diag;
static dtc_mgr_t   dtcs;
static uint32_t    now;

void setUp(void)
{
    sent_count = 0;
    now = 0;
    dtc_init(&dtcs);
    app_ctrl_init(&ctrl, &quiet_io, &dtcs, now);
    uds_cfg_t uds_cfg = { .dtc = &dtcs, .request_reset = reset, .start_clear = start_clear,
                          .clear_status = clear_ok };
    diag_link_init(&diag, &uds_cfg, spy_send, NULL, now);
    app_can_init(&can, &ctrl, &diag, spy_send, NULL, now);
}

void tearDown(void) {}

static void receive(uint32_t id, const uint8_t *bytes, uint8_t len)
{
    can_frame_t frame = { .id = id, .len = len };
    memcpy(frame.data, bytes, len);
    app_can_on_rx_frame(&can, &frame, now);
}

#define RECEIVE(id, ...) do { const uint8_t b_[] = { __VA_ARGS__ }; receive(id, b_, sizeof b_); } while (0)

static void run_com_for(uint32_t duration_ms)
{
    uint32_t end = now + duration_ms;
    while (now != end) {
        now += APP_CAN_TICK_MS;
        app_can_com_tick(&can, now);
    }
}

static int count_sent(uint32_t id)
{
    int count = 0;
    for (int i = 0; i < sent_count && i < 64; i++) {
        count += sent[i].id == id;
    }
    return count;
}

static const can_frame_t *last_sent(uint32_t id)
{
    for (int i = (sent_count < 64 ? sent_count : 64) - 1; i >= 0; i--) {
        if (sent[i].id == id) {
            return &sent[i];
        }
    }
    TEST_FAIL_MESSAGE("frame not sent");
    return NULL;
}

/* ---- tests ----------------------------------------------------------- */

static void test_filter_table_matches_the_message_map(void)
{
    uint8_t count = 0;
    const app_can_filter_t *filters = app_can_filters(&count);
    TEST_ASSERT_EQUAL_UINT8(4, count);
    TEST_ASSERT_EQUAL_HEX32(MSG_ID_PEER_HB, filters[0].id);
    TEST_ASSERT_EQUAL(CAN_FIFO_CONTROL, filters[0].fifo);
    TEST_ASSERT_EQUAL_HEX32(MSG_ID_CMD_SETPOINT, filters[1].id);
    TEST_ASSERT_EQUAL(CAN_FIFO_CONTROL, filters[1].fifo);
    TEST_ASSERT_EQUAL_HEX32(DIAG_ID_FUNCTIONAL, filters[2].id);
    TEST_ASSERT_EQUAL(CAN_FIFO_DIAGNOSTIC, filters[2].fifo);
    TEST_ASSERT_EQUAL_HEX32(DIAG_ID_PHYSICAL, filters[3].id);
    TEST_ASSERT_EQUAL(CAN_FIFO_DIAGNOSTIC, filters[3].fifo);
}

static void test_peer_heartbeat_reaches_the_monitor(void)
{
    RECEIVE(MSG_ID_PEER_HB, 7, 0, 0, 0, 0, 0, 0, 0);
    TEST_ASSERT_TRUE(ctrl.heartbeat.seen);
    TEST_ASSERT_EQUAL_UINT8(7, ctrl.heartbeat.last_counter);
}

static void test_setpoint_frame_sets_the_setpoint(void)
{
    RECEIVE(MSG_ID_CMD_SETPOINT, 0xF4, 0x01, 1, 0, 0, 0, 0, 0);   /* 500 per mille */
    TEST_ASSERT_EQUAL_UINT16(500, ctrl.setpoint_pm);
}

static void test_too_short_setpoint_frame_is_ignored(void)
{
    RECEIVE(MSG_ID_CMD_SETPOINT, 0xF4);
    TEST_ASSERT_EQUAL_UINT16(0, ctrl.setpoint_pm);
    TEST_ASSERT_FALSE(ctrl.setpoint_implausible);
}

static void test_uds_request_reaches_the_diag_link(void)
{
    RECEIVE(DIAG_ID_PHYSICAL, 0x02, 0x3E, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC);
    TEST_ASSERT_TRUE(diag.physical.rx.done);
}

static void test_unknown_id_is_counted_as_unrouted(void)
{
    RECEIVE(0x555, 1, 2, 3);
    TEST_ASSERT_EQUAL_UINT32(1, can.router.unrouted_count);
}

static void test_heartbeat_every_100ms_and_status_every_20ms(void)
{
    run_com_for(200);
    TEST_ASSERT_EQUAL(3, count_sent(MSG_ID_ECU_HB));        /* due at 0, 100, 200 */
    TEST_ASSERT_EQUAL(10, count_sent(MSG_ID_ECU_STATUS));   /* due at 5, 25, ... 185 */
    TEST_ASSERT_EQUAL(0, count_sent(MSG_ID_ECU_EVENT));

    const can_frame_t *hb = last_sent(MSG_ID_ECU_HB);
    TEST_ASSERT_EQUAL_UINT8(MSG_LEN_ECU_HB, hb->len);
    TEST_ASSERT_EQUAL_HEX8(CAN_FLAG_FD, hb->flags);
    const can_frame_t *status = last_sent(MSG_ID_ECU_STATUS);
    TEST_ASSERT_EQUAL_UINT8(MSG_LEN_ECU_STATUS, status->len);
    TEST_ASSERT_EQUAL_HEX8(CAN_FLAG_FD | CAN_FLAG_BRS, status->flags);
}

static void test_counters_roll_once_per_frame(void)
{
    run_com_for(200);
    TEST_ASSERT_EQUAL_UINT8(2, last_sent(MSG_ID_ECU_HB)->data[0]);       /* 0, 1, 2 */
    TEST_ASSERT_EQUAL_UINT8(9, last_sent(MSG_ID_ECU_STATUS)->data[1]);   /* 0 .. 9 */
}

static void test_status_carries_the_control_state(void)
{
    RECEIVE(MSG_ID_CMD_SETPOINT, 0x20, 0x03, 1, 0, 0, 0, 0, 0);   /* 800 per mille */
    RECEIVE(MSG_ID_PEER_HB, 1, 0, 0, 0, 0, 0, 0, 0);
    ctrl_bus_t bus = { .tec = 9 };
    app_ctrl_step(&ctrl, &bus, 10);
    run_com_for(20);

    const can_frame_t *status = last_sent(MSG_ID_ECU_STATUS);
    TEST_ASSERT_EQUAL_UINT8(ECU_NORMAL, status->data[0]);
    TEST_ASSERT_EQUAL_UINT8(0x20, status->data[2]);   /* output 800, little-endian */
    TEST_ASSERT_EQUAL_UINT8(0x03, status->data[3]);
    TEST_ASSERT_EQUAL_UINT8(9, status->data[6]);
}

static void test_state_change_sends_one_event_frame(void)
{
    ctrl_transition_t change = { .from = ECU_NORMAL, .to = ECU_LIMP,
                                 .fault_bits = FAULT_PEER_TIMEOUT, .time_ms = 0x01020304 };
    app_can_report_change(&can, &change);
    run_com_for(10);
    TEST_ASSERT_EQUAL(1, count_sent(MSG_ID_ECU_EVENT));
    const can_frame_t *event = last_sent(MSG_ID_ECU_EVENT);
    TEST_ASSERT_EQUAL_UINT8(MSG_LEN_ECU_EVENT, event->len);
    const uint8_t expected[] = { ECU_NORMAL, ECU_LIMP, FAULT_PEER_TIMEOUT, 0, 0x04, 0x03, 0x02, 0x01 };
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, event->data, sizeof expected);

    run_com_for(100);
    TEST_ASSERT_EQUAL(1, count_sent(MSG_ID_ECU_EVENT));
}

static void fake_task_stats(uint16_t max_exec_us[RT_TASK_COUNT], uint16_t stack_hwm[RT_TASK_COUNT], void *ctx)
{
    (void)ctx;
    for (uint8_t task = 0; task < RT_TASK_COUNT; task++) {
        max_exec_us[task] = (uint16_t)(0x0100u + task);
        stack_hwm[task] = (uint16_t)(0x0200u + task);
    }
}

static void test_status_carries_task_stats_from_the_source(void)
{
    app_can_set_stats_source(&can, fake_task_stats, NULL);
    run_com_for(20);
    const can_frame_t *status = last_sent(MSG_ID_ECU_STATUS);
    const uint8_t first_task[] = { 0x00, 0x01, 0x00, 0x02 };        /* max 0x0100, hwm 0x0200, LE */
    TEST_ASSERT_EQUAL_HEX8_ARRAY(first_task, &status->data[10], sizeof first_task);
    const uint8_t last_task[] = { 0x05, 0x01, 0x05, 0x02 };
    TEST_ASSERT_EQUAL_HEX8_ARRAY(last_task, &status->data[30], sizeof last_task);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_filter_table_matches_the_message_map);
    RUN_TEST(test_peer_heartbeat_reaches_the_monitor);
    RUN_TEST(test_setpoint_frame_sets_the_setpoint);
    RUN_TEST(test_too_short_setpoint_frame_is_ignored);
    RUN_TEST(test_uds_request_reaches_the_diag_link);
    RUN_TEST(test_unknown_id_is_counted_as_unrouted);
    RUN_TEST(test_heartbeat_every_100ms_and_status_every_20ms);
    RUN_TEST(test_counters_roll_once_per_frame);
    RUN_TEST(test_status_carries_the_control_state);
    RUN_TEST(test_state_change_sends_one_event_frame);
    RUN_TEST(test_status_carries_task_stats_from_the_source);
    return UNITY_END();
}
