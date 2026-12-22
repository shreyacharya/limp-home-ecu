/**
 * @file test_bus_monitor.c
 * @brief Per-ID frame statistics the on-board peer logs instead of a PC candump.
 */
#include <stdint.h>

#include "unity.h"
#include "bus_monitor.h"

static const uint32_t watched[] = { 0x081u, 0x100u };
static bus_monitor_t mon;

void setUp(void)
{
    bus_monitor_init(&mon, watched, 2u);
}

void tearDown(void) {}

static can_frame_t frame(uint32_t id, uint8_t len, uint8_t flags)
{
    can_frame_t f = { .id = id, .len = len, .flags = flags };
    return f;
}

static void test_init_lists_the_watched_ids_with_no_frames(void)
{
    TEST_ASSERT_EQUAL_UINT8(2u, bus_monitor_count(&mon));
    TEST_ASSERT_EQUAL_HEX32(0x081u, bus_monitor_entry(&mon, 0u)->id);
    TEST_ASSERT_EQUAL_HEX32(0x100u, bus_monitor_entry(&mon, 1u)->id);
    TEST_ASSERT_EQUAL_UINT32(0u, bus_monitor_entry(&mon, 0u)->frames);
}

static void test_first_frame_counts_but_has_no_period(void)
{
    can_frame_t f = frame(0x100u, 64u, CAN_FLAG_FD | CAN_FLAG_BRS);
    bus_monitor_record(&mon, &f, 1000u);
    const bus_monitor_entry_t *e = bus_monitor_entry(&mon, 1u);
    TEST_ASSERT_EQUAL_UINT32(1u, e->frames);
    TEST_ASSERT_EQUAL_UINT8(64u, e->len);
    TEST_ASSERT_EQUAL_HEX8(CAN_FLAG_FD | CAN_FLAG_BRS, e->flags);
    TEST_ASSERT_FALSE(e->has_period);
}

static void test_periods_track_min_and_max(void)
{
    can_frame_t f = frame(0x100u, 64u, CAN_FLAG_FD | CAN_FLAG_BRS);
    bus_monitor_record(&mon, &f, 1000u);
    bus_monitor_record(&mon, &f, 1020u);
    bus_monitor_record(&mon, &f, 1039u);
    bus_monitor_record(&mon, &f, 1060u);
    const bus_monitor_entry_t *e = bus_monitor_entry(&mon, 1u);
    TEST_ASSERT_EQUAL_UINT32(4u, e->frames);
    TEST_ASSERT_TRUE(e->has_period);
    TEST_ASSERT_EQUAL_UINT32(19u, e->min_period_ms);
    TEST_ASSERT_EQUAL_UINT32(21u, e->max_period_ms);
}

static void test_period_is_wrap_safe(void)
{
    can_frame_t f = frame(0x081u, 8u, CAN_FLAG_FD);
    bus_monitor_record(&mon, &f, 0xFFFFFFC0u);
    bus_monitor_record(&mon, &f, 0x00000024u);
    TEST_ASSERT_EQUAL_UINT32(100u, bus_monitor_entry(&mon, 0u)->min_period_ms);
}

static void test_last_frame_sets_len_and_flags(void)
{
    can_frame_t a = frame(0x081u, 8u, CAN_FLAG_FD | CAN_FLAG_BRS);
    can_frame_t b = frame(0x081u, 8u, CAN_FLAG_FD);
    bus_monitor_record(&mon, &a, 0u);
    bus_monitor_record(&mon, &b, 100u);
    TEST_ASSERT_EQUAL_HEX8(CAN_FLAG_FD, bus_monitor_entry(&mon, 0u)->flags);
}

static void test_unwatched_id_counts_as_other(void)
{
    can_frame_t f = frame(0x123u, 8u, 0u);
    bus_monitor_record(&mon, &f, 0u);
    TEST_ASSERT_EQUAL_UINT32(1u, mon.other_frames);
    TEST_ASSERT_EQUAL_UINT32(0u, bus_monitor_entry(&mon, 0u)->frames);
    TEST_ASSERT_EQUAL_UINT32(0u, bus_monitor_entry(&mon, 1u)->frames);
}

static void test_new_window_clears_stats_but_keeps_the_period_running(void)
{
    can_frame_t f = frame(0x100u, 64u, CAN_FLAG_FD | CAN_FLAG_BRS);
    bus_monitor_record(&mon, &f, 1000u);
    bus_monitor_record(&mon, &f, 1020u);
    bus_monitor_new_window(&mon);
    const bus_monitor_entry_t *e = bus_monitor_entry(&mon, 1u);
    TEST_ASSERT_EQUAL_UINT32(0u, e->frames);
    TEST_ASSERT_FALSE(e->has_period);
    bus_monitor_record(&mon, &f, 1041u);
    TEST_ASSERT_TRUE(e->has_period);
    TEST_ASSERT_EQUAL_UINT32(21u, e->min_period_ms);
}

static void test_more_ids_than_slots_are_dropped(void)
{
    static const uint32_t many[BUS_MONITOR_MAX_IDS + 2u] = { 1u, 2u, 3u, 4u, 5u, 6u };
    bus_monitor_init(&mon, many, BUS_MONITOR_MAX_IDS + 2u);
    TEST_ASSERT_EQUAL_UINT8(BUS_MONITOR_MAX_IDS, bus_monitor_count(&mon));
    TEST_ASSERT_NULL(bus_monitor_entry(&mon, BUS_MONITOR_MAX_IDS));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_init_lists_the_watched_ids_with_no_frames);
    RUN_TEST(test_first_frame_counts_but_has_no_period);
    RUN_TEST(test_periods_track_min_and_max);
    RUN_TEST(test_period_is_wrap_safe);
    RUN_TEST(test_last_frame_sets_len_and_flags);
    RUN_TEST(test_unwatched_id_counts_as_other);
    RUN_TEST(test_new_window_clears_stats_but_keeps_the_period_running);
    RUN_TEST(test_more_ids_than_slots_are_dropped);
    return UNITY_END();
}
