#include <string.h>

#include "unity.h"
#include "app_signals.h"

static can_frame_t frame;

void setUp(void)
{
    memset(&frame, 0x5A, sizeof frame); /* garbage, so stale bytes would show */
}

void tearDown(void) {}

static ecu_status_sig_t make_status(void)
{
    ecu_status_sig_t status;
    memset(&status, 0, sizeof status);
    status.state = ECU_LIMP;
    status.counter = 7;
    status.output_pm = 0x0123;
    status.setpoint_pm = 0x03E8;
    status.tec = 9;
    status.rec = 3;
    status.busoff_count = 2;
    status.dtc_confirmed = 1;
    status.max_exec_us[0] = 0x0BB8;
    status.stack_hwm[0] = 0x0040;
    status.max_exec_us[5] = 0x1122;
    status.stack_hwm[5] = 0x3344;
    return status;
}

static void test_ecu_status_header_bytes(void)
{
    ecu_status_sig_t status = make_status();
    sig_pack_ecu_status(&status, &frame);

    TEST_ASSERT_EQUAL_HEX32(MSG_ID_ECU_STATUS, frame.id);
    TEST_ASSERT_EQUAL_UINT8(64, frame.len);
    TEST_ASSERT_EQUAL_HEX8(CAN_FLAG_FD | CAN_FLAG_BRS, frame.flags);
    const uint8_t expected[10] = { 1, 7, 0x23, 0x01, 0xE8, 0x03, 9, 3, 2, 1 };
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, frame.data, 10);
}

static void test_ecu_status_task_stats_layout(void)
{
    ecu_status_sig_t status = make_status();
    sig_pack_ecu_status(&status, &frame);

    TEST_ASSERT_EQUAL_HEX8(0xB8, frame.data[10]);
    TEST_ASSERT_EQUAL_HEX8(0x0B, frame.data[11]);
    TEST_ASSERT_EQUAL_HEX8(0x40, frame.data[12]);
    TEST_ASSERT_EQUAL_HEX8(0x00, frame.data[13]);
    /* task 5 occupies bytes 30..33 */
    const uint8_t task5[4] = { 0x22, 0x11, 0x44, 0x33 };
    TEST_ASSERT_EQUAL_HEX8_ARRAY(task5, &frame.data[30], 4);
}

static void test_ecu_status_reserved_bytes_are_zero(void)
{
    ecu_status_sig_t status = make_status();
    sig_pack_ecu_status(&status, &frame);

    for (size_t i = 34; i < 64; i++) {
        TEST_ASSERT_EQUAL_HEX8_MESSAGE(0, frame.data[i], "reserved byte not zero");
    }
}

static void test_ecu_hb_layout(void)
{
    sig_pack_ecu_hb(200, ECU_SAFE_OFF, &frame);

    TEST_ASSERT_EQUAL_HEX32(MSG_ID_ECU_HB, frame.id);
    TEST_ASSERT_EQUAL_UINT8(8, frame.len);
    TEST_ASSERT_EQUAL_HEX8(CAN_FLAG_FD, frame.flags);
    const uint8_t expected[8] = { 200, 2, 0, 0, 0, 0, 0, 0 };
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, frame.data, 8);
}

static void test_ecu_event_layout(void)
{
    sig_pack_ecu_event(ECU_NORMAL, ECU_LIMP, FAULT_PEER_TIMEOUT, 0x12345678u, &frame);

    TEST_ASSERT_EQUAL_HEX32(MSG_ID_ECU_EVENT, frame.id);
    TEST_ASSERT_EQUAL_UINT8(16, frame.len);
    TEST_ASSERT_EQUAL_HEX8(CAN_FLAG_FD | CAN_FLAG_BRS, frame.flags);
    const uint8_t expected[16] = { 0, 1, 0x01, 0, 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0, 0, 0, 0, 0 };
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, frame.data, 16);
}

static void test_unpack_peer_hb(void)
{
    uint8_t counter = 0;
    frame.len = 8;
    frame.data[0] = 42;
    TEST_ASSERT_TRUE(sig_unpack_peer_hb(&frame, &counter));
    TEST_ASSERT_EQUAL_UINT8(42, counter);
}

static void test_unpack_peer_hb_empty_frame_rejected(void)
{
    uint8_t counter = 0;
    frame.len = 0;
    TEST_ASSERT_FALSE(sig_unpack_peer_hb(&frame, &counter));
}

static void test_unpack_setpoint(void)
{
    uint16_t setpoint = 0;
    frame.len = 8;
    frame.data[0] = 0x20;
    frame.data[1] = 0x03;
    TEST_ASSERT_TRUE(sig_unpack_setpoint(&frame, &setpoint));
    TEST_ASSERT_EQUAL_UINT16(800, setpoint);
}

static void test_unpack_setpoint_short_frame_rejected(void)
{
    uint16_t setpoint = 0;
    frame.len = 1;
    TEST_ASSERT_FALSE(sig_unpack_setpoint(&frame, &setpoint));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_ecu_status_header_bytes);
    RUN_TEST(test_ecu_status_task_stats_layout);
    RUN_TEST(test_ecu_status_reserved_bytes_are_zero);
    RUN_TEST(test_ecu_hb_layout);
    RUN_TEST(test_ecu_event_layout);
    RUN_TEST(test_unpack_peer_hb);
    RUN_TEST(test_unpack_peer_hb_empty_frame_rejected);
    RUN_TEST(test_unpack_setpoint);
    RUN_TEST(test_unpack_setpoint_short_frame_rejected);
    return UNITY_END();
}
