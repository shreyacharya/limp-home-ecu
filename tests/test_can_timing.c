#include "unity.h"
#include "can_timing.h"

#define KERNEL_CLOCK_HZ 80000000u

void setUp(void) {}
void tearDown(void) {}

static void assert_timing(uint16_t prescaler, uint16_t seg1, uint8_t seg2, uint8_t sjw,
                          const can_timing_t *actual)
{
    TEST_ASSERT_EQUAL_UINT16(prescaler, actual->prescaler);
    TEST_ASSERT_EQUAL_UINT16(seg1, actual->seg1);
    TEST_ASSERT_EQUAL_UINT8(seg2, actual->seg2);
    TEST_ASSERT_EQUAL_UINT8(sjw, actual->sjw);
}

static void test_nominal_500k_80_percent(void)
{
    can_timing_t timing;
    TEST_ASSERT_TRUE(can_timing_calc(KERNEL_CLOCK_HZ, 500000u, 800u, &CAN_LIMITS_NOMINAL, &timing));
    assert_timing(1, 127, 32, 32, &timing);
}

static void test_data_2m_80_percent(void)
{
    can_timing_t timing;
    TEST_ASSERT_TRUE(can_timing_calc(KERNEL_CLOCK_HZ, 2000000u, 800u, &CAN_LIMITS_DATA, &timing));
    assert_timing(1, 31, 8, 8, &timing);
}

static void test_nominal_1m_87_5_percent(void)
{
    can_timing_t timing;
    TEST_ASSERT_TRUE(can_timing_calc(KERNEL_CLOCK_HZ, 1000000u, 875u, &CAN_LIMITS_NOMINAL, &timing));
    assert_timing(1, 69, 10, 10, &timing);
}

static void test_data_3m_is_impossible(void)
{
    can_timing_t timing;
    TEST_ASSERT_FALSE(can_timing_calc(KERNEL_CLOCK_HZ, 3000000u, 800u, &CAN_LIMITS_DATA, &timing));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_nominal_500k_80_percent);
    RUN_TEST(test_data_2m_80_percent);
    RUN_TEST(test_nominal_1m_87_5_percent);
    RUN_TEST(test_data_3m_is_impossible);
    return UNITY_END();
}
