#include "unity.h"
#include "busoff_mgr.h"

static busoff_mgr_t mgr;

void setUp(void)
{
    bo_init(&mgr);
}

void tearDown(void) {}

/* One complete bus-off: starts at start_ms, recovered 200 ms later. */
static void busoff_event(uint32_t start_ms)
{
    bo_poll(&mgr, true, start_ms);
    bo_poll(&mgr, true, start_ms + 199u);
    bo_poll(&mgr, false, start_ms + 200u);
}

static void test_recovery_after_100ms(void)
{
    TEST_ASSERT_EQUAL(BO_NONE, bo_poll(&mgr, true, 0u));
    TEST_ASSERT_EQUAL(BO_NONE, bo_poll(&mgr, true, 99u));
    TEST_ASSERT_EQUAL(BO_START_RECOVERY, bo_poll(&mgr, true, 100u));
    TEST_ASSERT_EQUAL(BO_NONE, bo_poll(&mgr, true, 150u)); /* asked only once */
}

/* Bench, CAN_H shorted to CAN_L: the rejoin finished and the node went bus-off again
 * between two polls, so the flag never read false. It must be asked to rejoin again. */
static void test_still_busoff_after_recovery_timeout_asks_again(void)
{
    TEST_ASSERT_EQUAL(BO_NONE, bo_poll(&mgr, true, 0u));
    TEST_ASSERT_EQUAL(BO_START_RECOVERY, bo_poll(&mgr, true, 100u));
    TEST_ASSERT_EQUAL(BO_NONE, bo_poll(&mgr, true, 100u + BO_RECOVERY_TIMEOUT_MS - 1u));
    TEST_ASSERT_EQUAL(BO_NONE, bo_poll(&mgr, true, 100u + BO_RECOVERY_TIMEOUT_MS));      /* new bus-off, back-off */
    TEST_ASSERT_EQUAL(2u, bo_total(&mgr));
    TEST_ASSERT_EQUAL(BO_START_RECOVERY, bo_poll(&mgr, true, 200u + BO_RECOVERY_TIMEOUT_MS));
}

static void test_bus_off_that_never_clears_escalates(void)
{
    uint32_t now = 0u;
    unsigned requests = 0u;
    for (; now <= 3000u; now += 10u) {
        if (bo_poll(&mgr, true, now) == BO_START_RECOVERY) {
            requests++;
        }
    }
    TEST_ASSERT_TRUE(bo_escalated(&mgr, now));
    TEST_ASSERT_TRUE(requests >= 3u);
}

static void test_no_action_without_busoff(void)
{
    TEST_ASSERT_EQUAL(BO_NONE, bo_poll(&mgr, false, 1000u));
    TEST_ASSERT_FALSE(bo_escalated(&mgr, 1000u));
}

static void test_third_busoff_within_60s_escalates_and_backoff_1000ms(void)
{
    busoff_event(0u);
    busoff_event(10000u);
    TEST_ASSERT_FALSE(bo_escalated(&mgr, 10300u));

    TEST_ASSERT_EQUAL(BO_NONE, bo_poll(&mgr, true, 20000u));
    TEST_ASSERT_TRUE(bo_escalated(&mgr, 20000u));
    TEST_ASSERT_EQUAL(BO_NONE, bo_poll(&mgr, true, 20999u));
    TEST_ASSERT_EQUAL(BO_START_RECOVERY, bo_poll(&mgr, true, 21000u));
}

static void test_busoffs_spread_over_61s_do_not_escalate(void)
{
    busoff_event(0u);
    busoff_event(30500u);
    busoff_event(61000u);
    TEST_ASSERT_FALSE(bo_escalated(&mgr, 61300u));
}

static void test_escalation_clears_60s_after_last_busoff(void)
{
    busoff_event(0u);
    busoff_event(10000u);
    busoff_event(20000u);
    TEST_ASSERT_TRUE(bo_escalated(&mgr, 79999u));
    TEST_ASSERT_FALSE(bo_escalated(&mgr, 80000u));
}

static void test_single_busoff_long_after_escalation_does_not_escalate(void)
{
    busoff_event(0u);
    busoff_event(10000u);
    busoff_event(20000u);
    busoff_event(200000u);
    TEST_ASSERT_FALSE(bo_escalated(&mgr, 200100u));
}

static void test_escalation_does_not_return_after_u32_wrap(void)
{
    busoff_event(1000u);
    busoff_event(2000u);
    busoff_event(3000u);
    bo_poll(&mgr, false, 3000u + BO_WINDOW_MS + 1000u); /* periodic poll on a healthy bus */
    TEST_ASSERT_FALSE(bo_escalated(&mgr, 3000u + 500u)); /* 2^32 ms later: same low bits */
}

static void test_stale_history_does_not_escalate_after_u32_wrap(void)
{
    busoff_event(0u);
    busoff_event(1000u);
    bo_poll(&mgr, false, 70000u);
    busoff_event(2000u); /* 2^32 ms after day 0: aliases into the old window */
    TEST_ASSERT_FALSE(bo_escalated(&mgr, 2300u));
}

static void test_total_counts_all(void)
{
    busoff_event(0u);
    busoff_event(100000u);
    busoff_event(200000u);
    busoff_event(300000u);
    TEST_ASSERT_EQUAL_UINT8(4, bo_total(&mgr));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_recovery_after_100ms);
    RUN_TEST(test_still_busoff_after_recovery_timeout_asks_again);
    RUN_TEST(test_bus_off_that_never_clears_escalates);
    RUN_TEST(test_no_action_without_busoff);
    RUN_TEST(test_third_busoff_within_60s_escalates_and_backoff_1000ms);
    RUN_TEST(test_busoffs_spread_over_61s_do_not_escalate);
    RUN_TEST(test_escalation_clears_60s_after_last_busoff);
    RUN_TEST(test_single_busoff_long_after_escalation_does_not_escalate);
    RUN_TEST(test_escalation_does_not_return_after_u32_wrap);
    RUN_TEST(test_stale_history_does_not_escalate_after_u32_wrap);
    RUN_TEST(test_total_counts_all);
    return UNITY_END();
}
