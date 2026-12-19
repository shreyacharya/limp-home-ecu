#include "uds_test_support.h"

static dtc_mgr_t dtcs;
static freeze_frame_t snapshot = {
    .timestamp_ms = 0x00001388u, .ecu_state = 1, .setpoint_pm = 800, .output_pm = 300,
    .tec = 0, .rec = 0, .busoff_count = 0,
};

/* ---- fake NVM clear ---- */
static uds_clear_status_t save_status;
static int clear_calls;

static bool fake_start_clear(void *ctx)
{
    (void)ctx;
    clear_calls++;
    dtc_clear_all(&dtcs);
    save_status = UDS_CLEAR_PENDING;
    return true;
}

static uds_clear_status_t fake_clear_status(void *ctx)
{
    (void)ctx;
    return save_status;
}

static void confirm_peer_timeout(void)
{
    for (int i = 0; i < 4; i++) {
        dtc_report(&dtcs, DTC_IDX_PEER_TIMEOUT, true, &snapshot);
    }
}

void setUp(void)
{
    uds_cfg_t cfg;
    memset(&cfg, 0, sizeof cfg);
    dtc_init(&dtcs);
    cfg.dtc = &dtcs;
    cfg.start_clear = fake_start_clear;
    cfg.clear_status = fake_clear_status;
    uds_init(&server, &cfg, 0u);
    save_status = UDS_CLEAR_PENDING;
    clear_calls = 0;
}

void tearDown(void) {}

static void test_19_01_counts_matching_dtcs(void)
{
    confirm_peer_timeout();
    REQUEST(0u, 0x19, 0x01, 0x08);
    EXPECT_RESPONSE(0x59, 0x01, 0x0D, 0x01, 0x00, 0x01);
}

static void test_19_02_mask_0D_while_failing(void)
{
    confirm_peer_timeout();
    REQUEST(0u, 0x19, 0x02, 0x0D);
    EXPECT_RESPONSE(0x59, 0x02, 0x0D, 0xC1, 0x00, 0x00, 0x0D);
}

static void test_19_02_after_heal_status_0C(void)
{
    confirm_peer_timeout();
    for (int i = 0; i < 32; i++) {
        dtc_report(&dtcs, DTC_IDX_PEER_TIMEOUT, false, NULL);
    }
    REQUEST(0u, 0x19, 0x02, 0x0D);
    EXPECT_RESPONSE(0x59, 0x02, 0x0D, 0xC1, 0x00, 0x00, 0x0C);
}

static void test_19_02_no_match_has_no_records(void)
{
    REQUEST(0u, 0x19, 0x02, 0x0D);
    EXPECT_RESPONSE(0x59, 0x02, 0x0D);
}

static void test_19_04_C10000_01_returns_freeze_frame(void)
{
    confirm_peer_timeout();
    REQUEST(0u, 0x19, 0x04, 0xC1, 0x00, 0x00, 0x01);
    EXPECT_RESPONSE(0x59, 0x04, 0xC1, 0x00, 0x00, 0x0D, 0x01, 0x01, 0x02, 0x00,
                    0x88, 0x13, 0x00, 0x00, 0x01, 0x20, 0x03, 0x2C, 0x01, 0x00, 0x00, 0x00);
}

static void test_19_04_without_freeze_frame_has_no_record(void)
{
    REQUEST(0u, 0x19, 0x04, 0xC1, 0x00, 0x00, 0xFF);
    EXPECT_RESPONSE(0x59, 0x04, 0xC1, 0x00, 0x00, 0x00);
}

static void test_19_04_unknown_dtc_nrc_31(void)
{
    REQUEST(0u, 0x19, 0x04, 0x12, 0x34, 0x56, 0x01);
    EXPECT_NRC(0x19, 0x31);
}

static void test_19_04_record_02_nrc_31(void)
{
    REQUEST(0u, 0x19, 0x04, 0xC1, 0x00, 0x00, 0x02);
    EXPECT_NRC(0x19, 0x31);
}

static void test_19_0A_lists_all_4_with_status(void)
{
    confirm_peer_timeout();
    REQUEST(0u, 0x19, 0x0A);
    EXPECT_RESPONSE(0x59, 0x0A, 0x0D,
                    0xC1, 0x00, 0x00, 0x0D,
                    0xC0, 0x73, 0x88, 0x00,
                    0x9A, 0x00, 0x64, 0x00,
                    0x9A, 0x01, 0x46, 0x00);
}

static void test_19_03_nrc_12(void)
{
    REQUEST(0u, 0x19, 0x03);
    EXPECT_NRC(0x19, 0x12);
}

static void test_19_02_wrong_length_nrc_13(void)
{
    REQUEST(0u, 0x19, 0x02);
    EXPECT_NRC(0x19, 0x13);
}

static void test_14_FFFFFF_returns_78_then_poll_returns_54_when_done(void)
{
    confirm_peer_timeout();
    REQUEST(0u, 0x14, 0xFF, 0xFF, 0xFF);
    EXPECT_NRC(0x14, 0x78);
    TEST_ASSERT_EQUAL_INT(1, clear_calls);
    TEST_ASSERT_EQUAL_HEX8(0x00, dtc_status(&dtcs, DTC_IDX_PEER_TIMEOUT));

    response_len = uds_poll(&server, 100u, response, sizeof response);
    EXPECT_NO_RESPONSE();

    save_status = UDS_CLEAR_OK;
    response_len = uds_poll(&server, 200u, response, sizeof response);
    EXPECT_RESPONSE(0x54);
    response_len = uds_poll(&server, 300u, response, sizeof response);
    EXPECT_NO_RESPONSE();
}

static void test_14_pending_longer_than_4000ms_repeats_78(void)
{
    REQUEST(0u, 0x14, 0xFF, 0xFF, 0xFF);
    response_len = uds_poll(&server, 3999u, response, sizeof response);
    EXPECT_NO_RESPONSE();
    response_len = uds_poll(&server, 4000u, response, sizeof response);
    EXPECT_NRC(0x14, 0x78);
}

static void test_14_while_pending_nrc_22(void)
{
    REQUEST(0u, 0x14, 0xFF, 0xFF, 0xFF);
    REQUEST(10u, 0x14, 0xFF, 0xFF, 0xFF);
    EXPECT_NRC(0x14, 0x22);
    TEST_ASSERT_EQUAL_INT(1, clear_calls);
}

static void test_14_failed_save_returns_nrc_72_and_allows_a_new_clear(void)
{
    REQUEST(0u, 0x14, 0xFF, 0xFF, 0xFF);
    save_status = UDS_CLEAR_FAILED;
    response_len = uds_poll(&server, 100u, response, sizeof response);
    EXPECT_NRC(0x14, 0x72);

    REQUEST(200u, 0x14, 0xFF, 0xFF, 0xFF);
    EXPECT_NRC(0x14, 0x78);
}

static void test_14_group_000001_nrc_31(void)
{
    REQUEST(0u, 0x14, 0x00, 0x00, 0x01);
    EXPECT_NRC(0x14, 0x31);
}

static void test_14_wrong_length_nrc_13(void)
{
    REQUEST(0u, 0x14, 0xFF, 0xFF);
    EXPECT_NRC(0x14, 0x13);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_19_01_counts_matching_dtcs);
    RUN_TEST(test_19_02_mask_0D_while_failing);
    RUN_TEST(test_19_02_after_heal_status_0C);
    RUN_TEST(test_19_02_no_match_has_no_records);
    RUN_TEST(test_19_04_C10000_01_returns_freeze_frame);
    RUN_TEST(test_19_04_without_freeze_frame_has_no_record);
    RUN_TEST(test_19_04_unknown_dtc_nrc_31);
    RUN_TEST(test_19_04_record_02_nrc_31);
    RUN_TEST(test_19_0A_lists_all_4_with_status);
    RUN_TEST(test_19_03_nrc_12);
    RUN_TEST(test_19_02_wrong_length_nrc_13);
    RUN_TEST(test_14_FFFFFF_returns_78_then_poll_returns_54_when_done);
    RUN_TEST(test_14_pending_longer_than_4000ms_repeats_78);
    RUN_TEST(test_14_while_pending_nrc_22);
    RUN_TEST(test_14_failed_save_returns_nrc_72_and_allows_a_new_clear);
    RUN_TEST(test_14_group_000001_nrc_31);
    RUN_TEST(test_14_wrong_length_nrc_13);
    return UNITY_END();
}
