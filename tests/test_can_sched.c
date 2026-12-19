#include <string.h>

#include "unity.h"
#include "can_sched.h"

#define CYCLIC_ID 0x100u
#define EVENT_ID  0x300u

/* Spy transmitter: records frames and can be told to refuse the next send. */
typedef struct {
    int      sent_count;
    uint32_t last_id;
    bool     refuse_next;
} tx_spy_t;

static tx_spy_t tx;
static can_sched_t sched;

static bool spy_send(const can_frame_t *frame, void *ctx)
{
    (void)ctx;
    if (tx.refuse_next) {
        tx.refuse_next = false;
        return false;
    }
    tx.sent_count++;
    tx.last_id = frame->id;
    return true;
}

static bool fill_one_byte(can_frame_t *frame, void *ctx)
{
    (void)ctx;
    frame->len = 1;
    frame->data[0] = 0xAAu;
    return true;
}

void setUp(void)
{
    memset(&tx, 0, sizeof tx);
}

void tearDown(void) {}

static void test_cyclic_first_send_at_offset(void)
{
    static const can_sched_entry_t entries[] = {
        { .id = CYCLIC_ID, .period_ms = 20, .offset_ms = 5, .fill = fill_one_byte },
    };
    can_sched_init(&sched, entries, 1, 0u);

    TEST_ASSERT_EQUAL_UINT8(0, can_sched_poll(&sched, 4u, spy_send, NULL));
    TEST_ASSERT_EQUAL_UINT8(1, can_sched_poll(&sched, 5u, spy_send, NULL));
    TEST_ASSERT_EQUAL_HEX32(CYCLIC_ID, tx.last_id);
}

static void test_cyclic_no_drift(void)
{
    static const can_sched_entry_t entries[] = {
        { .id = CYCLIC_ID, .period_ms = 20, .offset_ms = 0, .fill = fill_one_byte },
    };
    static const uint32_t poll_times[] = { 0, 23, 41, 60, 80 };
    static const uint32_t expected_next[] = { 20, 40, 60, 80, 100 };
    can_sched_init(&sched, entries, 1, 0u);

    for (size_t i = 0; i < 5; i++) {
        TEST_ASSERT_EQUAL_UINT8(1, can_sched_poll(&sched, poll_times[i], spy_send, NULL));
        TEST_ASSERT_EQUAL_UINT32(expected_next[i], sched.next_due_ms[0]);
    }
}

static void test_late_poll_sends_once_and_realigns_to_grid(void)
{
    static const can_sched_entry_t entries[] = {
        { .id = CYCLIC_ID, .period_ms = 20, .offset_ms = 0, .fill = fill_one_byte },
    };
    can_sched_init(&sched, entries, 1, 0u);
    can_sched_poll(&sched, 0u, spy_send, NULL);

    TEST_ASSERT_EQUAL_UINT8(1, can_sched_poll(&sched, 95u, spy_send, NULL));
    TEST_ASSERT_EQUAL_UINT32(100u, sched.next_due_ms[0]);
}

static void test_event_sent_once_after_trigger(void)
{
    static const can_sched_entry_t entries[] = {
        { .id = EVENT_ID, .period_ms = 0, .offset_ms = 0, .fill = fill_one_byte },
    };
    can_sched_init(&sched, entries, 1, 0u);

    TEST_ASSERT_EQUAL_UINT8(0, can_sched_poll(&sched, 10u, spy_send, NULL));
    can_sched_trigger(&sched, 0);
    TEST_ASSERT_EQUAL_UINT8(1, can_sched_poll(&sched, 20u, spy_send, NULL));
    TEST_ASSERT_EQUAL_HEX32(EVENT_ID, tx.last_id);
    TEST_ASSERT_EQUAL_UINT8(0, can_sched_poll(&sched, 30u, spy_send, NULL));
}

static void test_send_failure_counts_and_retries_next_poll(void)
{
    static const can_sched_entry_t entries[] = {
        { .id = CYCLIC_ID, .period_ms = 20, .offset_ms = 0, .fill = fill_one_byte },
    };
    can_sched_init(&sched, entries, 1, 0u);
    tx.refuse_next = true;

    TEST_ASSERT_EQUAL_UINT8(0, can_sched_poll(&sched, 0u, spy_send, NULL));
    TEST_ASSERT_EQUAL_UINT32(1u, sched.tx_fail_count);
    TEST_ASSERT_EQUAL_UINT8(1, can_sched_poll(&sched, 1u, spy_send, NULL));
}

static void test_works_across_u32_wrap(void)
{
    static const can_sched_entry_t entries[] = {
        { .id = CYCLIC_ID, .period_ms = 100, .offset_ms = 0, .fill = fill_one_byte },
    };
    can_sched_init(&sched, entries, 1, 0xFFFFFF00u);

    TEST_ASSERT_EQUAL_UINT8(1, can_sched_poll(&sched, 0xFFFFFF64u, spy_send, NULL));
    TEST_ASSERT_EQUAL_UINT8(1, can_sched_poll(&sched, 0x00000008u, spy_send, NULL));
    TEST_ASSERT_EQUAL_INT(2, tx.sent_count);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_cyclic_first_send_at_offset);
    RUN_TEST(test_cyclic_no_drift);
    RUN_TEST(test_late_poll_sends_once_and_realigns_to_grid);
    RUN_TEST(test_event_sent_once_after_trigger);
    RUN_TEST(test_send_failure_counts_and_retries_next_poll);
    RUN_TEST(test_works_across_u32_wrap);
    return UNITY_END();
}
