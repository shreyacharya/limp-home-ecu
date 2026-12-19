#include "unity.h"
#include "rt_stats.h"

static rt_stats_t stats;

void setUp(void)
{
    rt_stats_init(&stats);
}

void tearDown(void) {}

static void record_many(uint8_t task, uint32_t exec_us, int count)
{
    for (int i = 0; i < count; i++) {
        rt_stats_record(&stats, task, exec_us);
    }
}

static void test_max_tracks_peak(void)
{
    rt_stats_record(&stats, 2, 100);
    rt_stats_record(&stats, 2, 350);
    rt_stats_record(&stats, 2, 120);
    TEST_ASSERT_EQUAL_UINT16(350, rt_stats_max_us(&stats, 2));
    TEST_ASSERT_EQUAL_UINT16(0, rt_stats_max_us(&stats, 3));
}

static void test_avg_of_fewer_than_64_samples(void)
{
    rt_stats_record(&stats, 0, 10);
    rt_stats_record(&stats, 0, 20);
    TEST_ASSERT_EQUAL_UINT32(15, rt_stats_avg_us(&stats, 0));
}

static void test_avg_is_running_mean_of_last_64(void)
{
    record_many(1, 10, 64);
    record_many(1, 30, 32);
    TEST_ASSERT_EQUAL_UINT32(20, rt_stats_avg_us(&stats, 1));
    record_many(1, 30, 32);
    TEST_ASSERT_EQUAL_UINT32(30, rt_stats_avg_us(&stats, 1));
}

static void test_saturates_at_0xFFFF(void)
{
    rt_stats_record(&stats, 0, 70000);
    TEST_ASSERT_EQUAL_UINT16(0xFFFF, rt_stats_max_us(&stats, 0));
}

static void test_reset_max(void)
{
    rt_stats_record(&stats, 0, 500);
    rt_stats_reset_max(&stats);
    rt_stats_record(&stats, 0, 40);
    TEST_ASSERT_EQUAL_UINT16(40, rt_stats_max_us(&stats, 0));
}

static void test_out_of_range_task_ignored(void)
{
    rt_stats_record(&stats, RT_STATS_TASKS, 500);
    TEST_ASSERT_EQUAL_UINT16(0, rt_stats_max_us(&stats, RT_STATS_TASKS));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_max_tracks_peak);
    RUN_TEST(test_avg_of_fewer_than_64_samples);
    RUN_TEST(test_avg_is_running_mean_of_last_64);
    RUN_TEST(test_saturates_at_0xFFFF);
    RUN_TEST(test_reset_max);
    RUN_TEST(test_out_of_range_task_ignored);
    return UNITY_END();
}
