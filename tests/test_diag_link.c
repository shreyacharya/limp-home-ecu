#include <string.h>

#include "unity.h"
#include "diag_link.h"
#include "dtc.h"

/* ---- spy CAN sender and UDS hooks ------------------------------------ */

static can_frame_t sent[8];
static int         sent_count;
static int         reset_count;
static uint8_t     reset_type;
static uds_clear_status_t clear_progress;

static bool spy_send(const can_frame_t *frame, void *ctx)
{
    (void)ctx;
    if (sent_count < 8) {
        sent[sent_count] = *frame;
    }
    sent_count++;
    return true;
}

static void spy_reset(uint8_t type, void *ctx) { (void)ctx; reset_count++; reset_type = type; }
static bool spy_start_clear(void *ctx) { (void)ctx; clear_progress = UDS_CLEAR_PENDING; return true; }
static uds_clear_status_t spy_clear_status(void *ctx) { (void)ctx; return clear_progress; }

static uint8_t long_did_len;

static size_t read_name(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    if (capacity < 3u) {
        return 0;
    }
    memcpy(out, "ABC", 3);
    return 3;
}

static size_t read_long(uint8_t *out, size_t capacity, void *ctx)
{
    (void)ctx;
    if (capacity < long_did_len) {
        return 0;
    }
    memset(out, 0x5A, long_did_len);
    return long_did_len;
}

static const uds_did_t dids[] = {
    { 0xF190, read_name, NULL },
    { 0x0100, read_long, NULL },
};

/* ---- fixture --------------------------------------------------------- */

static diag_link_t link;
static dtc_mgr_t   dtcs;
static uint32_t    now;

void setUp(void)
{
    sent_count = 0;
    reset_count = 0;
    clear_progress = UDS_CLEAR_OK;
    long_did_len = 60;
    now = 1000;
    dtc_init(&dtcs);
    uds_cfg_t cfg = {
        .dids = dids,
        .did_count = 2,
        .dtc = &dtcs,
        .request_reset = spy_reset,
        .start_clear = spy_start_clear,
        .clear_status = spy_clear_status,
        .ctx = NULL,
    };
    diag_link_init(&link, &cfg, spy_send, NULL, now);
}

void tearDown(void) {}

/* A single frame (or flow control) from the tester, padded to 8 bytes. */
static void tester_sends(uint32_t id, const uint8_t *bytes, uint8_t len)
{
    can_frame_t frame = { .id = id, .len = 8, .flags = CAN_FLAG_FD | CAN_FLAG_BRS };
    memset(frame.data, 0xCC, sizeof frame.data);
    memcpy(frame.data, bytes, len);
    diag_link_on_frame(&link, &frame, now);
}

static void tick(void)
{
    now += DIAG_TICK_MS;
    diag_link_tick(&link, now);
}

#define SEND(id, ...) do { const uint8_t b_[] = { __VA_ARGS__ }; tester_sends(id, b_, sizeof b_); } while (0)
#define EXPECT_FRAME(n, ...) do { const uint8_t e_[] = { __VA_ARGS__ };                    \
        TEST_ASSERT_EQUAL_HEX32(DIAG_ID_RESPONSE, sent[n].id);                             \
        TEST_ASSERT_EQUAL_HEX8_ARRAY(e_, sent[n].data, sizeof e_); } while (0)

/* ---- tests ----------------------------------------------------------- */

static void test_physical_request_gets_single_frame_response(void)
{
    SEND(DIAG_ID_PHYSICAL, 0x03, 0x22, 0xF1, 0x90);
    tick();
    TEST_ASSERT_EQUAL(1, sent_count);
    EXPECT_FRAME(0, 0x06, 0x62, 0xF1, 0x90, 'A', 'B', 'C', 0xCC);
    TEST_ASSERT_EQUAL_UINT8(8, sent[0].len);
}

static void test_functional_tester_present_is_answered(void)
{
    SEND(DIAG_ID_FUNCTIONAL, 0x02, 0x3E, 0x00);
    tick();
    TEST_ASSERT_EQUAL(1, sent_count);
    EXPECT_FRAME(0, 0x02, 0x7E, 0x00);
}

static void test_functional_unsupported_service_stays_silent(void)
{
    SEND(DIAG_ID_FUNCTIONAL, 0x01, 0x31);
    tick();
    TEST_ASSERT_EQUAL(0, sent_count);
}

static void test_other_ids_are_ignored(void)
{
    SEND(0x7E1, 0x02, 0x3E, 0x00);
    tick();
    TEST_ASSERT_EQUAL(0, sent_count);
}

static void test_long_response_is_segmented_and_waits_for_flow_control_on_7e0(void)
{
    /* 62 01 00 <60 bytes> F1 90 'ABC' = 68 bytes: too long for one 64-byte frame */
    SEND(DIAG_ID_PHYSICAL, 0x05, 0x22, 0x01, 0x00, 0xF1, 0x90);
    tick();
    TEST_ASSERT_EQUAL(1, sent_count);
    EXPECT_FRAME(0, 0x10, 68, 0x62, 0x01, 0x00, 0x5A);

    tick();
    TEST_ASSERT_EQUAL(1, sent_count);                  /* no CF before the flow control */

    SEND(DIAG_ID_PHYSICAL, 0x30, 0x00, 0x00);
    tick();
    TEST_ASSERT_EQUAL(2, sent_count);
    EXPECT_FRAME(1, 0x21, 0x5A, 0xF1, 0x90, 'A', 'B', 'C');
}

static void test_reset_runs_only_after_the_response_has_left(void)
{
    SEND(DIAG_ID_PHYSICAL, 0x02, 0x10, 0x03);
    tick();
    SEND(DIAG_ID_PHYSICAL, 0x02, 0x11, 0x01);
    tick();
    TEST_ASSERT_EQUAL(2, sent_count);
    EXPECT_FRAME(1, 0x02, 0x51, 0x01);
    TEST_ASSERT_EQUAL(0, reset_count);

    tick();
    TEST_ASSERT_EQUAL(1, reset_count);
    TEST_ASSERT_EQUAL_UINT8(0x01, reset_type);
}

static void test_clear_sends_response_pending_then_final_answer(void)
{
    SEND(DIAG_ID_PHYSICAL, 0x04, 0x14, 0xFF, 0xFF, 0xFF);
    tick();
    TEST_ASSERT_EQUAL(1, sent_count);
    EXPECT_FRAME(0, 0x03, 0x7F, 0x14, 0x78);

    clear_progress = UDS_CLEAR_OK;
    tick();
    TEST_ASSERT_EQUAL(2, sent_count);
    EXPECT_FRAME(1, 0x01, 0x54);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_physical_request_gets_single_frame_response);
    RUN_TEST(test_functional_tester_present_is_answered);
    RUN_TEST(test_functional_unsupported_service_stays_silent);
    RUN_TEST(test_other_ids_are_ignored);
    RUN_TEST(test_long_response_is_segmented_and_waits_for_flow_control_on_7e0);
    RUN_TEST(test_reset_runs_only_after_the_response_has_left);
    RUN_TEST(test_clear_sends_response_pending_then_final_answer);
    return UNITY_END();
}
