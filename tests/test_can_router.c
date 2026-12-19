#include <string.h>

#include "unity.h"
#include "can_router.h"

/* Records the last call of the spy handler. */
typedef struct {
    int      call_count;
    uint32_t last_id;
    uint32_t last_now_ms;
    void    *last_ctx;
} handler_spy_t;

static handler_spy_t spy;
static can_router_t router;

static void spy_handler(const can_frame_t *frame, uint32_t now_ms, void *ctx)
{
    spy.call_count++;
    spy.last_id = frame->id;
    spy.last_now_ms = now_ms;
    spy.last_ctx = ctx;
}

static can_frame_t make_frame(uint32_t id)
{
    can_frame_t frame;
    memset(&frame, 0, sizeof frame);
    frame.id = id;
    return frame;
}

void setUp(void)
{
    memset(&spy, 0, sizeof spy);
    can_router_init(&router);
}

void tearDown(void) {}

static void test_dispatch_calls_matching_handler_with_ctx_and_time(void)
{
    int context_marker = 0;
    can_frame_t frame = make_frame(0x200u);
    TEST_ASSERT_TRUE(can_router_register(&router, 0x080u, spy_handler, NULL));
    TEST_ASSERT_TRUE(can_router_register(&router, 0x200u, spy_handler, &context_marker));

    TEST_ASSERT_TRUE(can_router_dispatch(&router, &frame, 1234u));

    TEST_ASSERT_EQUAL_INT(1, spy.call_count);
    TEST_ASSERT_EQUAL_HEX32(0x200u, spy.last_id);
    TEST_ASSERT_EQUAL_UINT32(1234u, spy.last_now_ms);
    TEST_ASSERT_EQUAL_PTR(&context_marker, spy.last_ctx);
}

static void test_unknown_id_increments_unrouted(void)
{
    can_frame_t frame = make_frame(0x555u);
    TEST_ASSERT_TRUE(can_router_register(&router, 0x080u, spy_handler, NULL));

    TEST_ASSERT_FALSE(can_router_dispatch(&router, &frame, 0u));

    TEST_ASSERT_EQUAL_INT(0, spy.call_count);
    TEST_ASSERT_EQUAL_UINT32(1u, router.unrouted_count);
}

static void test_register_duplicate_fails(void)
{
    TEST_ASSERT_TRUE(can_router_register(&router, 0x080u, spy_handler, NULL));
    TEST_ASSERT_FALSE(can_router_register(&router, 0x080u, spy_handler, NULL));
}

static void test_register_ninth_fails(void)
{
    for (uint32_t i = 0; i < CAN_ROUTER_MAX; i++) {
        TEST_ASSERT_TRUE(can_router_register(&router, 0x100u + i, spy_handler, NULL));
    }
    TEST_ASSERT_FALSE(can_router_register(&router, 0x7FFu, spy_handler, NULL));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_dispatch_calls_matching_handler_with_ctx_and_time);
    RUN_TEST(test_unknown_id_increments_unrouted);
    RUN_TEST(test_register_duplicate_fails);
    RUN_TEST(test_register_ninth_fails);
    return UNITY_END();
}
