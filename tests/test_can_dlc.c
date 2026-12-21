#include "unity.h"
#include "can_dlc.h"

void setUp(void) {}
void tearDown(void) {}

/* Expected payload length for every DLC code 0..15. */
static const uint8_t expected_len_for_dlc[16] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64
};

static void test_dlc_to_len_all_codes(void)
{
    for (uint8_t dlc = 0; dlc < 16; dlc++) {
        TEST_ASSERT_EQUAL_UINT8_MESSAGE(expected_len_for_dlc[dlc], can_dlc_to_len(dlc), "dlc code");
    }
}

static void test_len_to_dlc_all_valid_lengths(void)
{
    for (uint8_t dlc = 0; dlc < 16; dlc++) {
        TEST_ASSERT_EQUAL_UINT8(dlc, can_len_to_dlc(expected_len_for_dlc[dlc]));
    }
}

static void test_dlc_above_15_is_invalid(void)
{
    TEST_ASSERT_EQUAL_UINT8(CAN_DLC_INVALID, can_dlc_to_len(16));
}

static void test_len_13_has_no_dlc(void)
{
    TEST_ASSERT_EQUAL_UINT8(CAN_DLC_INVALID, can_len_to_dlc(13));
}

static void test_round_up_13_is_16(void)
{
    TEST_ASSERT_EQUAL_UINT8(16, can_round_up_len(13));
}

static void test_round_up_49_is_64(void)
{
    TEST_ASSERT_EQUAL_UINT8(64, can_round_up_len(49));
}

static void test_round_up_exact_length_unchanged(void)
{
    TEST_ASSERT_EQUAL_UINT8(8, can_round_up_len(8));
    TEST_ASSERT_EQUAL_UINT8(0, can_round_up_len(0));
}

static void test_round_up_65_is_invalid(void)
{
    TEST_ASSERT_EQUAL_UINT8(CAN_DLC_INVALID, can_round_up_len(65));
}

static void test_rx_len_classic_dlc_above_8_means_8_bytes(void)
{
    for (uint8_t dlc = 9u; dlc <= 15u; dlc++) {
        TEST_ASSERT_EQUAL_UINT8(8, can_rx_len(dlc, false));
    }
}

static void test_rx_len_fd_uses_the_dlc_table(void)
{
    TEST_ASSERT_EQUAL_UINT8(12, can_rx_len(9u, true));
    TEST_ASSERT_EQUAL_UINT8(64, can_rx_len(15u, true));
    TEST_ASSERT_EQUAL_UINT8(5, can_rx_len(5u, false));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_dlc_to_len_all_codes);
    RUN_TEST(test_rx_len_classic_dlc_above_8_means_8_bytes);
    RUN_TEST(test_rx_len_fd_uses_the_dlc_table);
    RUN_TEST(test_len_to_dlc_all_valid_lengths);
    RUN_TEST(test_dlc_above_15_is_invalid);
    RUN_TEST(test_len_13_has_no_dlc);
    RUN_TEST(test_round_up_13_is_16);
    RUN_TEST(test_round_up_49_is_64);
    RUN_TEST(test_round_up_exact_length_unchanged);
    RUN_TEST(test_round_up_65_is_invalid);
    return UNITY_END();
}
