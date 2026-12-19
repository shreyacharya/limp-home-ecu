#include "unity.h"
#include "wdg_supervisor.h"

static wdg_sup_t sup;

void setUp(void)
{
    wdg_sup_init(&sup, WDG_ALL_TASKS_MASK);
}

void tearDown(void) {}

static void check_in_all_except(int skipped)
{
    for (int task = 0; task < WDG_TASK_COUNT; task++) {
        if (task != skipped) {
            wdg_sup_checkin(&sup, (wdg_task_t)task);
        }
    }
}

static void test_feed_when_all_checked_in(void)
{
    check_in_all_except(-1);
    TEST_ASSERT_TRUE(wdg_sup_should_feed(&sup));
}

static void test_no_feed_when_one_missing_and_missing_mask_reported(void)
{
    check_in_all_except(WDG_TASK_COM);
    TEST_ASSERT_FALSE(wdg_sup_should_feed(&sup));
    TEST_ASSERT_EQUAL_HEX32(1u << WDG_TASK_COM, wdg_sup_missing(&sup));
}

static void test_bits_cleared_after_feed_so_next_window_needs_fresh_checkins(void)
{
    check_in_all_except(-1);
    TEST_ASSERT_TRUE(wdg_sup_should_feed(&sup));
    TEST_ASSERT_FALSE(wdg_sup_should_feed(&sup));
    TEST_ASSERT_EQUAL_HEX32(WDG_ALL_TASKS_MASK, wdg_sup_missing(&sup));
}

static void test_unexpected_bits_ignored(void)
{
    wdg_sup_init(&sup, (1u << WDG_TASK_CTRL) | (1u << WDG_TASK_COM));
    wdg_sup_checkin(&sup, WDG_TASK_CTRL);
    wdg_sup_checkin(&sup, WDG_TASK_COM);
    wdg_sup_checkin(&sup, WDG_TASK_NVM); /* not supervised */
    TEST_ASSERT_TRUE(wdg_sup_should_feed(&sup));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_feed_when_all_checked_in);
    RUN_TEST(test_no_feed_when_one_missing_and_missing_mask_reported);
    RUN_TEST(test_bits_cleared_after_feed_so_next_window_needs_fresh_checkins);
    RUN_TEST(test_unexpected_bits_ignored);
    return UNITY_END();
}
