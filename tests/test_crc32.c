#include <string.h>

#include "unity.h"
#include "crc32.h"

static const uint8_t check_input[] = "123456789";
#define CHECK_INPUT_LEN 9u
#define CHECK_VALUE     0xCBF43926u

void setUp(void) {}
void tearDown(void) {}

static void test_check_value(void)
{
    TEST_ASSERT_EQUAL_HEX32(CHECK_VALUE, crc32_compute(check_input, CHECK_INPUT_LEN));
}

static void test_empty_is_zero(void)
{
    TEST_ASSERT_EQUAL_HEX32(0x00000000u, crc32_compute(NULL, 0));
}

static void test_incremental_equals_oneshot(void)
{
    uint32_t crc = CRC32_INITIAL_VALUE;
    crc = crc32_update(crc, &check_input[0], 4);
    crc = crc32_update(crc, &check_input[4], 5);
    TEST_ASSERT_EQUAL_HEX32(CHECK_VALUE, crc ^ CRC32_FINAL_XOR);
}

static void test_single_bit_flip_changes_crc(void)
{
    uint8_t corrupted[CHECK_INPUT_LEN];
    memcpy(corrupted, check_input, CHECK_INPUT_LEN);
    corrupted[4] ^= (uint8_t)(1u << 3);
    TEST_ASSERT_NOT_EQUAL(CHECK_VALUE, crc32_compute(corrupted, CHECK_INPUT_LEN));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_check_value);
    RUN_TEST(test_empty_is_zero);
    RUN_TEST(test_incremental_equals_oneshot);
    RUN_TEST(test_single_bit_flip_changes_crc);
    return UNITY_END();
}
