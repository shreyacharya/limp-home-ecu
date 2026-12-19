#include "unity.h"
#include "isotp_test_support.h"

static isotp_t link;
static uint8_t message[ISOTP_MAX_MSG];

void setUp(void)
{
    memset(&tx_spy, 0, sizeof tx_spy);
    isotp_init(&link, &test_cfg, spy_send, NULL);
}

void tearDown(void) {}

static void receive_flow_control(uint8_t flow_status, uint8_t block_size, uint8_t stmin, uint32_t now_ms)
{
    const uint8_t fc[] = { (uint8_t)(0x30u | flow_status), block_size, stmin };
    can_frame_t frame = make_frame(8, fc, sizeof fc);
    isotp_on_frame(&link, &frame, now_ms);
}

static void test_send_7_bytes_is_classic_sf_len8(void)
{
    fill_message(message, 7);
    TEST_ASSERT_TRUE(isotp_send(&link, message, 7, 0u));

    TEST_ASSERT_EQUAL_INT(1, tx_spy.count);
    TEST_ASSERT_EQUAL_UINT8(8, tx_spy.frames[0].len);
    TEST_ASSERT_EQUAL_HEX8(0x07, tx_spy.frames[0].data[0]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(message, &tx_spy.frames[0].data[1], 7);
    TEST_ASSERT_FALSE(isotp_tx_busy(&link));
}

static void test_send_40_bytes_is_fd_escape_sf_len48(void)
{
    fill_message(message, 40);
    TEST_ASSERT_TRUE(isotp_send(&link, message, 40, 0u));

    can_frame_t *frame = &tx_spy.frames[0];
    TEST_ASSERT_EQUAL_UINT8(48, frame->len);
    TEST_ASSERT_EQUAL_HEX8(0x00, frame->data[0]);
    TEST_ASSERT_EQUAL_HEX8(40, frame->data[1]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(message, &frame->data[2], 40);
    TEST_ASSERT_EQUAL_HEX8(0xCC, frame->data[47]);
}

static void test_send_empty_or_too_long_rejected(void)
{
    TEST_ASSERT_FALSE(isotp_send(&link, message, 0, 0u));
    TEST_ASSERT_FALSE(isotp_send(&link, message, ISOTP_MAX_MSG + 1u, 0u));
}

static void test_send_200_bytes_ff_waits_for_fc(void)
{
    fill_message(message, 200);
    TEST_ASSERT_TRUE(isotp_send(&link, message, 200, 0u));

    can_frame_t *first = &tx_spy.frames[0];
    TEST_ASSERT_EQUAL_UINT8(64, first->len);
    TEST_ASSERT_EQUAL_HEX8(0x10, first->data[0]);
    TEST_ASSERT_EQUAL_HEX8(200, first->data[1]);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(message, &first->data[2], 62);

    isotp_poll(&link, 50u);
    TEST_ASSERT_EQUAL_INT(1, tx_spy.count); /* nothing more without flow control */
    TEST_ASSERT_TRUE(isotp_tx_busy(&link));
    TEST_ASSERT_FALSE(isotp_send(&link, message, 5, 50u)); /* busy */
}

static void test_fc_cts_bs0_sends_all_cf_with_sn_wrapping_after_15_to_0(void)
{
    const uint16_t len = 1200; /* 62 in FF + 19 CFs of up to 63 bytes */
    fill_message(message, len);
    isotp_send(&link, message, len, 0u);
    receive_flow_control(0, 0, 0, 1u);
    isotp_poll(&link, 1u);

    TEST_ASSERT_EQUAL_INT(20, tx_spy.count);
    for (int cf = 1; cf < 20; cf++) {
        TEST_ASSERT_EQUAL_HEX8(0x20u | (cf & 0x0F), tx_spy.frames[cf].data[0]);
    }
    TEST_ASSERT_EQUAL_HEX8(0x20, tx_spy.frames[16].data[0]); /* SN 15 -> 0 */
    TEST_ASSERT_EQUAL_HEX8_ARRAY(&message[62], &tx_spy.frames[1].data[1], 63);
    /* last CF: 1200 - 62 - 18*63 = 4 bytes + PCI = 5, padded to 8 */
    TEST_ASSERT_EQUAL_UINT8(8, tx_spy.frames[19].len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(&message[1196], &tx_spy.frames[19].data[1], 4);
    TEST_ASSERT_FALSE(isotp_tx_busy(&link));
}

static void test_fc_bs2_pauses_after_2_cf(void)
{
    fill_message(message, 400);
    isotp_send(&link, message, 400, 0u);
    receive_flow_control(0, 2, 0, 1u);
    isotp_poll(&link, 1u);
    TEST_ASSERT_EQUAL_INT(3, tx_spy.count); /* FF + 2 CF */

    isotp_poll(&link, 2u);
    TEST_ASSERT_EQUAL_INT(3, tx_spy.count); /* waiting for the next FC */

    receive_flow_control(0, 2, 0, 3u);
    isotp_poll(&link, 3u);
    TEST_ASSERT_EQUAL_INT(5, tx_spy.count);
}

static void test_fc_wait_extends_n_bs(void)
{
    fill_message(message, 200);
    isotp_send(&link, message, 200, 0u);
    receive_flow_control(1, 0, 0, 900u); /* WAIT */
    isotp_poll(&link, 1500u);
    TEST_ASSERT_TRUE(isotp_tx_busy(&link));
    isotp_poll(&link, 1900u);
    TEST_ASSERT_FALSE(isotp_tx_busy(&link));
}

static void test_fc_overflow_aborts(void)
{
    fill_message(message, 200);
    isotp_send(&link, message, 200, 0u);
    receive_flow_control(2, 0, 0, 5u);
    TEST_ASSERT_FALSE(isotp_tx_busy(&link));
    TEST_ASSERT_EQUAL_UINT32(1u, link.tx.error_count);
}

static void test_n_bs_timeout_1000ms_aborts(void)
{
    fill_message(message, 200);
    isotp_send(&link, message, 200, 0u);
    isotp_poll(&link, 999u);
    TEST_ASSERT_TRUE(isotp_tx_busy(&link));
    isotp_poll(&link, 1000u);
    TEST_ASSERT_FALSE(isotp_tx_busy(&link));
    TEST_ASSERT_EQUAL_UINT32(1u, link.tx.error_count);
}

static void test_stmin_10ms_spaces_cf(void)
{
    fill_message(message, 200);
    isotp_send(&link, message, 200, 0u);
    receive_flow_control(0, 0, 10, 100u);
    isotp_poll(&link, 100u);
    TEST_ASSERT_EQUAL_INT(2, tx_spy.count);
    isotp_poll(&link, 109u);
    TEST_ASSERT_EQUAL_INT(2, tx_spy.count);
    isotp_poll(&link, 110u);
    TEST_ASSERT_EQUAL_INT(3, tx_spy.count);
}

static void test_cf_retried_when_send_refused(void)
{
    fill_message(message, 200);
    isotp_send(&link, message, 200, 0u);
    receive_flow_control(0, 0, 0, 1u);
    tx_spy.refuse = true;
    isotp_poll(&link, 1u);
    tx_spy.refuse = false;
    isotp_poll(&link, 2u);
    TEST_ASSERT_EQUAL_INT(4, tx_spy.count); /* FF + 3 CF (62 + 63 + 63 + 12) */
    TEST_ASSERT_EQUAL_HEX8(0x21, tx_spy.frames[1].data[0]);
}

static void test_n_cr_timeout_aborts(void)
{
    uint8_t first[64] = { 0x10, 200 };
    can_frame_t frame = make_frame(64, first, sizeof first);
    isotp_on_frame(&link, &frame, 0u);
    isotp_poll(&link, 999u);
    TEST_ASSERT_EQUAL(ISOTP_RX_IN_PROGRESS, link.rx.state);
    isotp_poll(&link, 1000u);
    TEST_ASSERT_EQUAL(ISOTP_RX_IDLE, link.rx.state);
    TEST_ASSERT_EQUAL_UINT32(1u, link.rx.error_count);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_send_7_bytes_is_classic_sf_len8);
    RUN_TEST(test_send_40_bytes_is_fd_escape_sf_len48);
    RUN_TEST(test_send_empty_or_too_long_rejected);
    RUN_TEST(test_send_200_bytes_ff_waits_for_fc);
    RUN_TEST(test_fc_cts_bs0_sends_all_cf_with_sn_wrapping_after_15_to_0);
    RUN_TEST(test_fc_bs2_pauses_after_2_cf);
    RUN_TEST(test_fc_wait_extends_n_bs);
    RUN_TEST(test_fc_overflow_aborts);
    RUN_TEST(test_n_bs_timeout_1000ms_aborts);
    RUN_TEST(test_stmin_10ms_spaces_cf);
    RUN_TEST(test_cf_retried_when_send_refused);
    RUN_TEST(test_n_cr_timeout_aborts);
    return UNITY_END();
}
