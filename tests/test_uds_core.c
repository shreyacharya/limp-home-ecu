#include "uds_test_support.h"

void setUp(void)
{
    uds_cfg_t cfg;
    memset(&cfg, 0, sizeof cfg);
    uds_init(&server, &cfg, 0u);
}

void tearDown(void) {}

static void test_10_03_positive_with_timing(void)
{
    REQUEST(0u, 0x10, 0x03);
    EXPECT_RESPONSE(0x50, 0x03, 0x00, 0x32, 0x01, 0xF4);
    TEST_ASSERT_EQUAL(UDS_SESSION_EXTENDED, server.session);
}

static void test_10_83_suppressed_but_session_changes(void)
{
    REQUEST(0u, 0x10, 0x83);
    EXPECT_NO_RESPONSE();
    TEST_ASSERT_EQUAL(UDS_SESSION_EXTENDED, server.session);
}

static void test_10_05_nrc_12(void)
{
    REQUEST(0u, 0x10, 0x05);
    EXPECT_NRC(0x10, 0x12);
}

static void test_10_no_subfn_nrc_13(void)
{
    REQUEST(0u, 0x10);
    EXPECT_NRC(0x10, 0x13);
}

static void test_3E_00_positive_7E_00(void)
{
    REQUEST(0u, 0x3E, 0x00);
    EXPECT_RESPONSE(0x7E, 0x00);
}

static void test_3E_80_suppressed(void)
{
    REQUEST(0u, 0x3E, 0x80);
    EXPECT_NO_RESPONSE();
}

static void test_3E_00_extra_byte_nrc_13(void)
{
    REQUEST(0u, 0x3E, 0x00, 0x00);
    EXPECT_NRC(0x3E, 0x13);
}

static void test_unknown_sid_0x85_nrc_11(void)
{
    REQUEST(0u, 0x85, 0x01);
    EXPECT_NRC(0x85, 0x11);
}

static void test_unknown_sid_functional_no_response(void)
{
    REQUEST_FUNCTIONAL(0u, 0x85, 0x01);
    EXPECT_NO_RESPONSE();
}

static void test_wrong_length_functional_still_answered(void)
{
    REQUEST_FUNCTIONAL(0u, 0x3E, 0x00, 0x00);
    EXPECT_NRC(0x3E, 0x13);
}

static void test_zero_length_no_response(void)
{
    response_len = uds_process(&server, NULL, 0, false, response, sizeof response, 0u);
    EXPECT_NO_RESPONSE();
}

static void test_s3_expiry_returns_to_default_after_5000ms(void)
{
    REQUEST(1000u, 0x10, 0x03);
    uds_poll(&server, 5999u, response, sizeof response);
    TEST_ASSERT_EQUAL(UDS_SESSION_EXTENDED, server.session);
    uds_poll(&server, 6000u, response, sizeof response);
    TEST_ASSERT_EQUAL(UDS_SESSION_DEFAULT, server.session);
}

static void test_3E_resets_s3(void)
{
    REQUEST(0u, 0x10, 0x03);
    REQUEST(4000u, 0x3E, 0x80);
    uds_poll(&server, 8999u, response, sizeof response);
    TEST_ASSERT_EQUAL(UDS_SESSION_EXTENDED, server.session);
    uds_poll(&server, 9000u, response, sizeof response);
    TEST_ASSERT_EQUAL(UDS_SESSION_DEFAULT, server.session);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_10_03_positive_with_timing);
    RUN_TEST(test_10_83_suppressed_but_session_changes);
    RUN_TEST(test_10_05_nrc_12);
    RUN_TEST(test_10_no_subfn_nrc_13);
    RUN_TEST(test_3E_00_positive_7E_00);
    RUN_TEST(test_3E_80_suppressed);
    RUN_TEST(test_3E_00_extra_byte_nrc_13);
    RUN_TEST(test_unknown_sid_0x85_nrc_11);
    RUN_TEST(test_unknown_sid_functional_no_response);
    RUN_TEST(test_wrong_length_functional_still_answered);
    RUN_TEST(test_zero_length_no_response);
    RUN_TEST(test_s3_expiry_returns_to_default_after_5000ms);
    RUN_TEST(test_3E_resets_s3);
    return UNITY_END();
}
