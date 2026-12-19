#include <string.h>

#include "unity.h"
#include "dtc.h"

static dtc_mgr_t mgr;

static freeze_frame_t make_snapshot(uint32_t timestamp_ms)
{
    freeze_frame_t ff = {
        .timestamp_ms = timestamp_ms, .ecu_state = 1, .setpoint_pm = 800,
        .output_pm = 300, .tec = 4, .rec = 5, .busoff_count = 6,
    };
    return ff;
}

static void report_fails(dtc_idx_t idx, int count, const freeze_frame_t *snapshot)
{
    for (int i = 0; i < count; i++) {
        dtc_report(&mgr, idx, true, snapshot);
    }
}

static void report_passes(dtc_idx_t idx, int count)
{
    for (int i = 0; i < count; i++) {
        dtc_report(&mgr, idx, false, NULL);
    }
}

void setUp(void)
{
    dtc_init(&mgr);
}

void tearDown(void) {}

static void test_three_fails_not_failed_fourth_sets_tf_pdtc_cdtc(void)
{
    report_fails(DTC_IDX_PEER_TIMEOUT, 3, NULL);
    TEST_ASSERT_EQUAL_HEX8(0x00, dtc_status(&mgr, DTC_IDX_PEER_TIMEOUT));

    report_fails(DTC_IDX_PEER_TIMEOUT, 1, NULL);
    TEST_ASSERT_EQUAL_HEX8(DTC_ST_TF | DTC_ST_PDTC | DTC_ST_CDTC, dtc_status(&mgr, DTC_IDX_PEER_TIMEOUT));
}

static void test_pass_steps_down_by_8_and_tf_clears_at_minus_128(void)
{
    report_fails(DTC_IDX_PEER_TIMEOUT, 4, NULL); /* fdc = 127 */
    report_passes(DTC_IDX_PEER_TIMEOUT, 31);     /* 127 - 248 = -121 */
    TEST_ASSERT_EQUAL_HEX8(DTC_ST_TF, dtc_status(&mgr, DTC_IDX_PEER_TIMEOUT) & DTC_ST_TF);

    report_passes(DTC_IDX_PEER_TIMEOUT, 1);      /* -129 -> -128 */
    TEST_ASSERT_EQUAL_HEX8(DTC_ST_PDTC | DTC_ST_CDTC, dtc_status(&mgr, DTC_IDX_PEER_TIMEOUT));
}

static void test_ff_captured_once_on_first_confirm(void)
{
    freeze_frame_t first = make_snapshot(1000u);
    freeze_frame_t later = make_snapshot(9000u);
    freeze_frame_t stored;

    TEST_ASSERT_FALSE(dtc_get_ff(&mgr, DTC_IDX_BUS_OFF, &stored));
    report_fails(DTC_IDX_BUS_OFF, 4, &first);
    report_passes(DTC_IDX_BUS_OFF, 32);
    report_fails(DTC_IDX_BUS_OFF, 4, &later);  /* confirms again: ff must not change */

    TEST_ASSERT_TRUE(dtc_get_ff(&mgr, DTC_IDX_BUS_OFF, &stored));
    TEST_ASSERT_EQUAL_UINT32(1000u, stored.timestamp_ms);
}

static void test_dirty_set_on_confirm_and_on_clear_not_on_fdc_change(void)
{
    report_fails(DTC_IDX_PEER_TIMEOUT, 3, NULL);
    TEST_ASSERT_FALSE(dtc_take_dirty(&mgr));

    report_fails(DTC_IDX_PEER_TIMEOUT, 1, NULL);
    TEST_ASSERT_TRUE(dtc_take_dirty(&mgr));
    TEST_ASSERT_FALSE(dtc_take_dirty(&mgr));

    report_passes(DTC_IDX_PEER_TIMEOUT, 32); /* only TF clears: not persisted */
    TEST_ASSERT_FALSE(dtc_take_dirty(&mgr));

    dtc_clear_all(&mgr);
    TEST_ASSERT_TRUE(dtc_take_dirty(&mgr));
    TEST_ASSERT_EQUAL_HEX8(0x00, dtc_status(&mgr, DTC_IDX_PEER_TIMEOUT));
}

static void test_serialize_roundtrip_exact_bytes(void)
{
    freeze_frame_t snapshot = make_snapshot(0x12345678u);
    uint8_t buf[DTC_PERSIST_SIZE];
    dtc_mgr_t restored;
    freeze_frame_t restored_ff;

    report_fails(DTC_IDX_PEER_TIMEOUT, 4, &snapshot);
    TEST_ASSERT_EQUAL_size_t(DTC_PERSIST_SIZE, dtc_serialize(&mgr, buf, sizeof buf));

    TEST_ASSERT_EQUAL_HEX8(DTC_ST_PDTC | DTC_ST_CDTC, buf[0]); /* TF is not persisted */
    TEST_ASSERT_EQUAL_HEX8(1, buf[1]);
    const uint8_t timestamp_le[4] = { 0x78, 0x56, 0x34, 0x12 };
    TEST_ASSERT_EQUAL_HEX8_ARRAY(timestamp_le, &buf[2], 4);

    TEST_ASSERT_TRUE(dtc_deserialize(&restored, buf, sizeof buf));
    TEST_ASSERT_EQUAL_HEX8(DTC_ST_PDTC | DTC_ST_CDTC, dtc_status(&restored, DTC_IDX_PEER_TIMEOUT));
    TEST_ASSERT_TRUE(dtc_get_ff(&restored, DTC_IDX_PEER_TIMEOUT, &restored_ff));
    uint8_t expected_bytes[FREEZE_FRAME_SIZE];
    uint8_t restored_bytes[FREEZE_FRAME_SIZE];
    ff_serialize(&snapshot, expected_bytes);
    ff_serialize(&restored_ff, restored_bytes); /* compare fields, not struct padding */
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected_bytes, restored_bytes, FREEZE_FRAME_SIZE);
}

static void test_serialize_too_small_buffer_returns_0(void)
{
    uint8_t buf[DTC_PERSIST_SIZE - 1u];
    TEST_ASSERT_EQUAL_size_t(0, dtc_serialize(&mgr, buf, sizeof buf));
}

static void test_deserialize_wrong_len_fails(void)
{
    uint8_t buf[DTC_PERSIST_SIZE] = { 0 };
    TEST_ASSERT_FALSE(dtc_deserialize(&mgr, buf, sizeof buf - 1u));
}

static void test_ff_serialize_layout(void)
{
    freeze_frame_t snapshot = make_snapshot(0x01020304u);
    uint8_t out[FREEZE_FRAME_SIZE];
    const uint8_t expected[FREEZE_FRAME_SIZE] = { 0x04, 0x03, 0x02, 0x01, 1, 0x20, 0x03, 0x2C, 0x01, 4, 5, 6 };
    TEST_ASSERT_EQUAL_size_t(FREEZE_FRAME_SIZE, ff_serialize(&snapshot, out));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, out, FREEZE_FRAME_SIZE);
}

static void test_codes_and_find(void)
{
    dtc_idx_t idx;
    TEST_ASSERT_EQUAL_HEX32(0xC10000u, dtc_code(DTC_IDX_PEER_TIMEOUT));
    TEST_ASSERT_EQUAL_HEX32(0xC07388u, dtc_code(DTC_IDX_BUS_OFF));
    TEST_ASSERT_EQUAL_HEX32(0x9A0064u, dtc_code(DTC_IDX_SETPOINT_IMPLAUSIBLE));
    TEST_ASSERT_EQUAL_HEX32(0x9A0146u, dtc_code(DTC_IDX_NVM_INVALID));
    TEST_ASSERT_TRUE(dtc_find(0xC10000u, &idx));
    TEST_ASSERT_EQUAL(DTC_IDX_PEER_TIMEOUT, idx);
    TEST_ASSERT_FALSE(dtc_find(0x123456u, &idx));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_three_fails_not_failed_fourth_sets_tf_pdtc_cdtc);
    RUN_TEST(test_pass_steps_down_by_8_and_tf_clears_at_minus_128);
    RUN_TEST(test_ff_captured_once_on_first_confirm);
    RUN_TEST(test_dirty_set_on_confirm_and_on_clear_not_on_fdc_change);
    RUN_TEST(test_serialize_roundtrip_exact_bytes);
    RUN_TEST(test_serialize_too_small_buffer_returns_0);
    RUN_TEST(test_deserialize_wrong_len_fails);
    RUN_TEST(test_ff_serialize_layout);
    RUN_TEST(test_codes_and_find);
    return UNITY_END();
}
