#include "uds_test_support.h"
#include "uds_dids.h"

/* ---- fake live values ---- */
static uint8_t fake_ecu_state(void) { return 1u; }
static void fake_bus(uint8_t *tec, uint8_t *rec, uint8_t *busoff_count) { *tec = 9; *rec = 3; *busoff_count = 2; }
static void fake_stack(uint16_t out[UDS_DID_TASK_COUNT]) { for (int i = 0; i < 6; i++) out[i] = (uint16_t)(0x0100u + i); }
static void fake_exec(uint16_t out[UDS_DID_TASK_COUNT]) { for (int i = 0; i < 6; i++) out[i] = (uint16_t)(0x0200u + i); }
static void fake_reset(uint8_t *reason, uint8_t *missing) { *reason = 1; *missing = 0x04; }

static const uds_dids_src_t fake_src = {
    .ecu_state = fake_ecu_state, .bus = fake_bus, .stack_hwm = fake_stack,
    .max_exec = fake_exec, .reset_reason = fake_reset,
};

/* ---- reset spy ---- */
static int reset_calls;
static uint8_t reset_type_seen;
static void spy_reset(uint8_t type, void *ctx) { (void)ctx; reset_calls++; reset_type_seen = type; }

void setUp(void)
{
    uds_cfg_t cfg;
    memset(&cfg, 0, sizeof cfg);
    uds_dids_bind(&fake_src);
    cfg.dids = uds_dids_table(&cfg.did_count);
    cfg.request_reset = spy_reset;
    uds_init(&server, &cfg, 0u);
    reset_calls = 0;
    reset_type_seen = 0;
}

void tearDown(void) {}

static void test_22_F190_vin(void)
{
    REQUEST(0u, 0x22, 0xF1, 0x90);
    EXPECT_RESPONSE(0x62, 0xF1, 0x90, 'C', 'A', 'N', 'F', 'D', 'L', 'I', 'M', 'P', 'D', 'E', 'M', 'O',
                    '0', '0', '0', '1');
}

static void test_22_two_dids_concatenated(void)
{
    REQUEST(0u, 0x22, 0x01, 0x00, 0x01, 0x01);
    EXPECT_RESPONSE(0x62, 0x01, 0x00, 0x01, 0x01, 0x01, 9, 3, 2);
}

static void test_22_stack_hwm_big_endian(void)
{
    REQUEST(0u, 0x22, 0x01, 0x02);
    EXPECT_RESPONSE(0x62, 0x01, 0x02, 0x01, 0x00, 0x01, 0x01, 0x01, 0x02, 0x01, 0x03, 0x01, 0x04, 0x01, 0x05);
}

static void test_22_reset_reason(void)
{
    REQUEST(0u, 0x22, 0x01, 0x04);
    EXPECT_RESPONSE(0x62, 0x01, 0x04, 0x01, 0x04);
}

static void test_22_unknown_did_nrc_31(void)
{
    REQUEST(0u, 0x22, 0xFF, 0xFF);
    EXPECT_NRC(0x22, 0x31);
}

static void test_22_unknown_did_skipped_when_another_is_known(void)
{
    REQUEST(0u, 0x22, 0xFF, 0xFF, 0x01, 0x00);
    EXPECT_RESPONSE(0x62, 0x01, 0x00, 0x01);
}

static void test_22_odd_length_nrc_13(void)
{
    REQUEST(0u, 0x22, 0xF1);
    EXPECT_NRC(0x22, 0x13);
}

static void test_22_response_exceeding_cap_nrc_14(void)
{
    const uint8_t request[] = { 0x22, 0xF1, 0x90 };
    response_len = uds_process(&server, request, sizeof request, false, response, 10u, 0u);
    EXPECT_NRC(0x22, 0x14);
}

static void test_11_01_in_default_nrc_7F(void)
{
    REQUEST(0u, 0x11, 0x01);
    EXPECT_NRC(0x11, 0x7F);
    TEST_ASSERT_EQUAL_INT(0, reset_calls);
}

static void test_11_01_in_extended_positive_then_reset_only_after_response_sent(void)
{
    REQUEST(0u, 0x10, 0x03);
    REQUEST(0u, 0x11, 0x01);
    EXPECT_RESPONSE(0x51, 0x01);
    TEST_ASSERT_EQUAL_INT(0, reset_calls);

    uds_on_response_sent(&server);
    TEST_ASSERT_EQUAL_INT(1, reset_calls);
    TEST_ASSERT_EQUAL_HEX8(0x01, reset_type_seen);
}

static void test_11_81_suppressed_resets_immediately(void)
{
    REQUEST(0u, 0x10, 0x03);
    REQUEST(0u, 0x11, 0x81);
    EXPECT_NO_RESPONSE();
    TEST_ASSERT_EQUAL_INT(1, reset_calls);
}

static void test_11_02_nrc_12(void)
{
    REQUEST(0u, 0x10, 0x03);
    REQUEST(0u, 0x11, 0x02);
    EXPECT_NRC(0x11, 0x12);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_22_F190_vin);
    RUN_TEST(test_22_two_dids_concatenated);
    RUN_TEST(test_22_stack_hwm_big_endian);
    RUN_TEST(test_22_reset_reason);
    RUN_TEST(test_22_unknown_did_nrc_31);
    RUN_TEST(test_22_unknown_did_skipped_when_another_is_known);
    RUN_TEST(test_22_odd_length_nrc_13);
    RUN_TEST(test_22_response_exceeding_cap_nrc_14);
    RUN_TEST(test_11_01_in_default_nrc_7F);
    RUN_TEST(test_11_01_in_extended_positive_then_reset_only_after_response_sent);
    RUN_TEST(test_11_81_suppressed_resets_immediately);
    RUN_TEST(test_11_02_nrc_12);
    return UNITY_END();
}
