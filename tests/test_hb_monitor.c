#include "unity.h"
#include "hb_monitor.h"

static hb_monitor_t monitor;

void setUp(void)
{
    hb_init(&monitor, HB_TIMEOUT_MS, HB_GRACE_MS, 0u);
}

void tearDown(void) {}

static void test_waiting_during_grace(void)
{
    TEST_ASSERT_EQUAL(HB_WAITING, hb_poll(&monitor, 999u));
    TEST_ASSERT_EQUAL(HB_TIMEOUT, hb_poll(&monitor, 1000u));
}

static void test_ok_after_first_frame(void)
{
    hb_on_rx(&monitor, 1, 50u);
    TEST_ASSERT_EQUAL(HB_OK, hb_poll(&monitor, 60u));
}

static void test_timeout_at_300ms(void)
{
    hb_on_rx(&monitor, 1, 100u);
    TEST_ASSERT_EQUAL(HB_OK, hb_poll(&monitor, 399u));
    TEST_ASSERT_EQUAL(HB_TIMEOUT, hb_poll(&monitor, 400u));
}

static void test_frozen_counter_times_out(void)
{
    hb_on_rx(&monitor, 5, 0u);
    hb_on_rx(&monitor, 5, 100u);
    hb_on_rx(&monitor, 5, 200u);
    TEST_ASSERT_EQUAL(HB_OK, hb_poll(&monitor, 299u));
    TEST_ASSERT_EQUAL(HB_TIMEOUT, hb_poll(&monitor, 300u));
}

static void test_counter_wrap_255_to_0_is_fresh(void)
{
    hb_on_rx(&monitor, 255, 0u);
    hb_on_rx(&monitor, 0, 200u);
    TEST_ASSERT_EQUAL(HB_OK, hb_poll(&monitor, 450u));
}

static void test_recovers_to_ok_on_fresh_frame(void)
{
    hb_on_rx(&monitor, 1, 0u);
    TEST_ASSERT_EQUAL(HB_TIMEOUT, hb_poll(&monitor, 500u));
    hb_on_rx(&monitor, 2, 510u);
    TEST_ASSERT_EQUAL(HB_OK, hb_poll(&monitor, 520u));
}

static void test_works_across_u32_wrap(void)
{
    const uint32_t start = 0xFFFFFF00u;
    hb_init(&monitor, HB_TIMEOUT_MS, HB_GRACE_MS, start);
    TEST_ASSERT_EQUAL(HB_WAITING, hb_poll(&monitor, start + 999u));

    hb_on_rx(&monitor, 1, start + 0x80u);
    TEST_ASSERT_EQUAL(HB_OK, hb_poll(&monitor, start + 0x80u + 299u));
    TEST_ASSERT_EQUAL(HB_TIMEOUT, hb_poll(&monitor, start + 0x80u + 300u));
}

static void test_timeout_stays_latched_after_u32_wrap(void)
{
    hb_on_rx(&monitor, 1, 5000u);
    TEST_ASSERT_EQUAL(HB_TIMEOUT, hb_poll(&monitor, 5300u));
    TEST_ASSERT_EQUAL(HB_TIMEOUT, hb_poll(&monitor, 5000u + 100u)); /* 2^32 ms of silence later */
}

static void test_never_seen_timeout_stays_latched_after_u32_wrap(void)
{
    TEST_ASSERT_EQUAL(HB_TIMEOUT, hb_poll(&monitor, 1000u));
    TEST_ASSERT_EQUAL(HB_TIMEOUT, hb_poll(&monitor, 500u)); /* wrapped back into the grace time */
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_waiting_during_grace);
    RUN_TEST(test_ok_after_first_frame);
    RUN_TEST(test_timeout_at_300ms);
    RUN_TEST(test_frozen_counter_times_out);
    RUN_TEST(test_counter_wrap_255_to_0_is_fresh);
    RUN_TEST(test_recovers_to_ok_on_fresh_frame);
    RUN_TEST(test_works_across_u32_wrap);
    RUN_TEST(test_timeout_stays_latched_after_u32_wrap);
    RUN_TEST(test_never_seen_timeout_stays_latched_after_u32_wrap);
    return UNITY_END();
}
