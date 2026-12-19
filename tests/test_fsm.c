#include "unity.h"
#include "fsm.h"

static fsm_t fsm;
static const fsm_inputs_t no_fault = { false, false, false };
static const fsm_inputs_t peer_lost = { .peer_timeout = true };
static const fsm_inputs_t busoff_escalated = { .bus_off_escalated = true };

void setUp(void)
{
    fsm_init(&fsm, 0u);
}

void tearDown(void) {}

static void test_starts_normal(void)
{
    TEST_ASSERT_EQUAL(ECU_NORMAL, fsm_step(&fsm, &no_fault, 0u));
}

static void test_normal_to_limp_on_fault(void)
{
    TEST_ASSERT_EQUAL(ECU_LIMP, fsm_step(&fsm, &peer_lost, 10u));
}

static void test_limp_to_normal_after_2000ms_clear(void)
{
    fsm_step(&fsm, &peer_lost, 0u);
    fsm_step(&fsm, &no_fault, 100u);
    TEST_ASSERT_EQUAL(ECU_LIMP, fsm_step(&fsm, &no_fault, 2099u));
    TEST_ASSERT_EQUAL(ECU_NORMAL, fsm_step(&fsm, &no_fault, 2100u));
}

static void test_limp_to_safe_after_5000ms_continuous_fault(void)
{
    fsm_step(&fsm, &peer_lost, 0u);
    TEST_ASSERT_EQUAL(ECU_LIMP, fsm_step(&fsm, &peer_lost, 4999u));
    TEST_ASSERT_EQUAL(ECU_SAFE_OFF, fsm_step(&fsm, &peer_lost, 5000u));
}

static void test_fault_flicker_resets_heal_timer(void)
{
    fsm_step(&fsm, &peer_lost, 0u);
    fsm_step(&fsm, &no_fault, 100u);   /* clear for 1500 ms */
    fsm_step(&fsm, &peer_lost, 1600u); /* fault for 10 ms */
    fsm_step(&fsm, &no_fault, 1610u);  /* clear again */
    TEST_ASSERT_EQUAL(ECU_LIMP, fsm_step(&fsm, &no_fault, 3110u));
    TEST_ASSERT_EQUAL(ECU_NORMAL, fsm_step(&fsm, &no_fault, 3610u));
}

static void test_fault_flicker_restarts_limp_to_safe_timer(void)
{
    fsm_step(&fsm, &peer_lost, 0u);
    fsm_step(&fsm, &no_fault, 4000u);
    fsm_step(&fsm, &peer_lost, 4010u);
    TEST_ASSERT_EQUAL(ECU_LIMP, fsm_step(&fsm, &peer_lost, 9009u));
    TEST_ASSERT_EQUAL(ECU_SAFE_OFF, fsm_step(&fsm, &peer_lost, 9010u));
}

static void test_safe_to_limp_after_5000ms_clear_then_normal_after_2000ms_more(void)
{
    fsm_step(&fsm, &peer_lost, 0u);
    fsm_step(&fsm, &peer_lost, 5000u); /* SAFE_OFF */
    fsm_step(&fsm, &no_fault, 5100u);
    TEST_ASSERT_EQUAL(ECU_SAFE_OFF, fsm_step(&fsm, &no_fault, 10099u));
    TEST_ASSERT_EQUAL(ECU_LIMP, fsm_step(&fsm, &no_fault, 10100u));
    TEST_ASSERT_EQUAL(ECU_LIMP, fsm_step(&fsm, &no_fault, 12099u));
    TEST_ASSERT_EQUAL(ECU_NORMAL, fsm_step(&fsm, &no_fault, 12100u));
}

static void test_busoff_escalated_goes_safe_from_normal(void)
{
    TEST_ASSERT_EQUAL(ECU_SAFE_OFF, fsm_step(&fsm, &busoff_escalated, 10u));
}

static void test_output_clamps(void)
{
    TEST_ASSERT_EQUAL_UINT16(800, fsm_output(ECU_NORMAL, 800));
    TEST_ASSERT_EQUAL_UINT16(300, fsm_output(ECU_LIMP, 800));
    TEST_ASSERT_EQUAL_UINT16(200, fsm_output(ECU_LIMP, 200));
    TEST_ASSERT_EQUAL_UINT16(0, fsm_output(ECU_SAFE_OFF, 800));
}

static void test_fault_bits(void)
{
    const fsm_inputs_t all = { true, true, true };
    TEST_ASSERT_EQUAL_HEX8(0x00, fsm_fault_bits(&no_fault));
    TEST_ASSERT_EQUAL_HEX8(FAULT_PEER_TIMEOUT, fsm_fault_bits(&peer_lost));
    TEST_ASSERT_EQUAL_HEX8(0x07, fsm_fault_bits(&all));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_starts_normal);
    RUN_TEST(test_normal_to_limp_on_fault);
    RUN_TEST(test_limp_to_normal_after_2000ms_clear);
    RUN_TEST(test_limp_to_safe_after_5000ms_continuous_fault);
    RUN_TEST(test_fault_flicker_resets_heal_timer);
    RUN_TEST(test_fault_flicker_restarts_limp_to_safe_timer);
    RUN_TEST(test_safe_to_limp_after_5000ms_clear_then_normal_after_2000ms_more);
    RUN_TEST(test_busoff_escalated_goes_safe_from_normal);
    RUN_TEST(test_output_clamps);
    RUN_TEST(test_fault_bits);
    return UNITY_END();
}
