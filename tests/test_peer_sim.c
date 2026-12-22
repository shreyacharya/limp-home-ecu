/**
 * @file test_peer_sim.c
 * @brief The on-board peer: heartbeat, setpoint and the button that injects faults.
 */
#include <string.h>

#include "unity.h"
#include "app_signals.h"
#include "peer_sim.h"

static peer_sim_t peer;
static can_frame_t out[PEER_SIM_MAX_FRAMES];

void setUp(void)
{
    peer_sim_init(&peer, 500u, 0u);
}

void tearDown(void) {}

/* Run every 10 ms up to @p until_ms; return how many heartbeats were sent, last counter in *last. */
static unsigned run_until(uint32_t from_ms, uint32_t until_ms, bool button, uint8_t *last)
{
    unsigned heartbeats = 0;
    for (uint32_t now = from_ms; now <= until_ms; now += 10u) {
        uint8_t n = peer_sim_step(&peer, button, now, out);
        for (uint8_t i = 0; i < n; i++) {
            if (out[i].id == MSG_ID_PEER_HB) {
                heartbeats++;
                *last = out[i].data[0];
            }
        }
    }
    return heartbeats;
}

static void press(uint32_t now_ms)
{
    (void)peer_sim_step(&peer, true, now_ms, out);
    (void)peer_sim_step(&peer, false, now_ms + 10u, out);
}

static void test_heartbeat_every_100ms_with_rising_counter(void)
{
    uint8_t last = 0;
    TEST_ASSERT_EQUAL(10, run_until(0u, 990u, false, &last));
    TEST_ASSERT_EQUAL_HEX8(10, last);
}

static void test_heartbeat_is_classic_8_bytes(void)
{
    uint8_t n = peer_sim_step(&peer, false, 0u, out);
    TEST_ASSERT_TRUE(n >= 1u);
    TEST_ASSERT_EQUAL_HEX32(MSG_ID_PEER_HB, out[0].id);
    TEST_ASSERT_EQUAL_UINT8(8, out[0].len);
    TEST_ASSERT_EQUAL_HEX8(0, out[0].flags);
}

static void test_setpoint_sent_every_second_little_endian(void)
{
    unsigned setpoints = 0;
    for (uint32_t now = 0; now < 3000u; now += 10u) {
        uint8_t n = peer_sim_step(&peer, false, now, out);
        for (uint8_t i = 0; i < n; i++) {
            if (out[i].id == MSG_ID_CMD_SETPOINT) {
                setpoints++;
                TEST_ASSERT_EQUAL_HEX8(0xF4, out[i].data[0]);   /* 500 = 0x01F4 */
                TEST_ASSERT_EQUAL_HEX8(0x01, out[i].data[1]);
                TEST_ASSERT_EQUAL_UINT8(8, out[i].len);
            }
        }
    }
    TEST_ASSERT_EQUAL(3, setpoints);
}

static void test_first_press_stops_the_heartbeat(void)
{
    uint8_t last = 0;
    press(0u);
    TEST_ASSERT_EQUAL(PEER_HB_STOPPED, peer.mode);
    TEST_ASSERT_EQUAL(0, run_until(20u, 1000u, false, &last));
}

static void test_second_press_freezes_the_counter(void)
{
    uint8_t last = 0;
    press(0u);
    press(100u);
    TEST_ASSERT_EQUAL(PEER_HB_FROZEN, peer.mode);
    uint8_t first = 0;
    (void)run_until(200u, 200u, false, &first);
    TEST_ASSERT_EQUAL(5, run_until(300u, 700u, false, &last));
    TEST_ASSERT_EQUAL_HEX8(first, last);
}

static void test_third_press_resumes_counting(void)
{
    uint8_t last = 0;
    press(0u);
    press(100u);
    press(200u);
    TEST_ASSERT_EQUAL(PEER_HB_RUNNING, peer.mode);
    uint8_t before = 0;
    (void)run_until(300u, 300u, false, &before);
    (void)run_until(310u, 400u, false, &last);
    TEST_ASSERT_EQUAL_HEX8((uint8_t)(before + 1u), last);
}

static void test_holding_the_button_counts_as_one_press(void)
{
    uint8_t last = 0;
    (void)run_until(0u, 500u, true, &last);
    TEST_ASSERT_EQUAL(PEER_HB_STOPPED, peer.mode);
}

/* Feed the button level at the given times (ms); each level holds until the next entry. */
static void button_levels(const uint32_t *times, const bool *levels, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        (void)peer_sim_step(&peer, levels[i], times[i], out);
    }
}

static void test_bounce_while_pressing_counts_once(void)
{
    static const uint32_t t[] = { 0u, 10u, 20u, 30u, 200u };
    static const bool level[] = { true, false, true, true, false };
    button_levels(t, level, 5u);
    TEST_ASSERT_EQUAL(PEER_HB_STOPPED, peer.mode);
}

static void test_bounce_while_releasing_counts_once(void)
{
    static const uint32_t t[] = { 0u, 300u, 310u, 320u, 500u };
    static const bool level[] = { true, false, true, false, false };
    button_levels(t, level, 5u);
    TEST_ASSERT_EQUAL(PEER_HB_STOPPED, peer.mode);
}

static void test_press_after_a_steady_release_counts(void)
{
    static const uint32_t t[] = { 0u, 10u, 10u + PEER_SIM_RELEASE_MS, 10u + PEER_SIM_RELEASE_MS + 10u };
    static const bool level[] = { true, false, true, false };
    button_levels(t, level, 4u);
    TEST_ASSERT_EQUAL(PEER_HB_FROZEN, peer.mode);
}

static void test_mode_names(void)
{
    TEST_ASSERT_EQUAL_STRING("running", peer_sim_mode_name(PEER_HB_RUNNING));
    TEST_ASSERT_EQUAL_STRING("stopped", peer_sim_mode_name(PEER_HB_STOPPED));
    TEST_ASSERT_EQUAL_STRING("frozen", peer_sim_mode_name(PEER_HB_FROZEN));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_heartbeat_every_100ms_with_rising_counter);
    RUN_TEST(test_heartbeat_is_classic_8_bytes);
    RUN_TEST(test_setpoint_sent_every_second_little_endian);
    RUN_TEST(test_first_press_stops_the_heartbeat);
    RUN_TEST(test_second_press_freezes_the_counter);
    RUN_TEST(test_third_press_resumes_counting);
    RUN_TEST(test_holding_the_button_counts_as_one_press);
    RUN_TEST(test_bounce_while_pressing_counts_once);
    RUN_TEST(test_bounce_while_releasing_counts_once);
    RUN_TEST(test_press_after_a_steady_release_counts);
    RUN_TEST(test_mode_names);
    return UNITY_END();
}
