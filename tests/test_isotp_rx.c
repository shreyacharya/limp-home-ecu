#include "unity.h"
#include "isotp_test_support.h"

static isotp_t link;
static uint8_t message[ISOTP_MAX_MSG];
static uint8_t received[ISOTP_MAX_MSG];
static uint16_t received_len;

void setUp(void)
{
    memset(&tx_spy, 0, sizeof tx_spy);
    isotp_init(&link, &test_cfg, spy_send, NULL);
    received_len = 0;
}

void tearDown(void) {}

static bool take(void)
{
    return isotp_take_rx(&link, received, sizeof received, &received_len);
}

/* First Frame for a message of `total` bytes, carrying the first 62 bytes of `message`. */
static can_frame_t make_first_frame(uint16_t total)
{
    uint8_t bytes[64];
    bytes[0] = (uint8_t)(0x10u | (total >> 8));
    bytes[1] = (uint8_t)(total & 0xFFu);
    memcpy(&bytes[2], message, 62);
    return make_frame(64, bytes, 64);
}

static void test_classic_sf_3_bytes(void)
{
    const uint8_t sf[] = { 0x03, 0x22, 0xF1, 0x90 };
    can_frame_t frame = make_frame(8, sf, sizeof sf);
    isotp_on_frame(&link, &frame, 0u);

    TEST_ASSERT_TRUE(take());
    TEST_ASSERT_EQUAL_UINT16(3, received_len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(&sf[1], received, 3);
    TEST_ASSERT_FALSE(take()); /* taken only once */
}

static void test_fd_escape_sf_20_bytes(void)
{
    uint8_t bytes[22] = { 0x00, 20 };
    fill_message(message, 20);
    memcpy(&bytes[2], message, 20);
    can_frame_t frame = make_frame(24, bytes, sizeof bytes);
    isotp_on_frame(&link, &frame, 0u);

    TEST_ASSERT_TRUE(take());
    TEST_ASSERT_EQUAL_UINT16(20, received_len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(message, received, 20);
}

static void test_ff_cf_reassembly_100_bytes(void)
{
    fill_message(message, 100);
    can_frame_t first = make_first_frame(100);
    isotp_on_frame(&link, &first, 0u);

    /* Our flow control: CTS, block size 0, STmin 0, padded to 8 bytes. */
    TEST_ASSERT_EQUAL_INT(1, tx_spy.count);
    const uint8_t expected_fc[8] = { 0x30, 0x00, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC };
    TEST_ASSERT_EQUAL_HEX32(0x7E8u, tx_spy.frames[0].id);
    TEST_ASSERT_EQUAL_UINT8(8, tx_spy.frames[0].len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(expected_fc, tx_spy.frames[0].data, 8);
    TEST_ASSERT_FALSE(take());

    uint8_t cf_bytes[39] = { 0x21 };
    memcpy(&cf_bytes[1], &message[62], 38);
    can_frame_t consecutive = make_frame(48, cf_bytes, sizeof cf_bytes);
    isotp_on_frame(&link, &consecutive, 10u);

    TEST_ASSERT_TRUE(take());
    TEST_ASSERT_EQUAL_UINT16(100, received_len);
    TEST_ASSERT_EQUAL_HEX8_ARRAY(message, received, 100);
}

static void test_wrong_sn_aborts_and_counts_err(void)
{
    fill_message(message, 200);
    can_frame_t first = make_first_frame(200);
    isotp_on_frame(&link, &first, 0u);

    const uint8_t wrong_sn[] = { 0x22, 1, 2, 3 };
    can_frame_t consecutive = make_frame(64, wrong_sn, sizeof wrong_sn);
    isotp_on_frame(&link, &consecutive, 5u);

    TEST_ASSERT_EQUAL_UINT32(1u, link.rx.error_count);
    TEST_ASSERT_EQUAL(ISOTP_RX_IDLE, link.rx.state);
    TEST_ASSERT_FALSE(take());
}

static void test_unexpected_cf_ignored(void)
{
    const uint8_t cf[] = { 0x21, 1, 2, 3 };
    can_frame_t consecutive = make_frame(8, cf, sizeof cf);
    isotp_on_frame(&link, &consecutive, 0u);

    TEST_ASSERT_FALSE(take());
    TEST_ASSERT_EQUAL_UINT32(0u, link.rx.error_count);
}

static void test_new_sf_during_rx_restarts(void)
{
    fill_message(message, 200);
    can_frame_t first = make_first_frame(200);
    isotp_on_frame(&link, &first, 0u);

    const uint8_t sf[] = { 0x02, 0x3E, 0x00 };
    can_frame_t single = make_frame(8, sf, sizeof sf);
    isotp_on_frame(&link, &single, 5u);

    TEST_ASSERT_TRUE(take());
    TEST_ASSERT_EQUAL_UINT16(2, received_len);
    TEST_ASSERT_EQUAL(ISOTP_RX_IDLE, link.rx.state);
}

static void test_sf_dl_zero_ignored(void)
{
    const uint8_t sf[] = { 0x00 };
    can_frame_t frame = make_frame(8, sf, sizeof sf);
    isotp_on_frame(&link, &frame, 0u);
    TEST_ASSERT_FALSE(take());
}

static void test_fd_escape_sf_len_below_8_ignored(void)
{
    const uint8_t sf[] = { 0x00, 5, 1, 2, 3, 4, 5 };
    can_frame_t frame = make_frame(12, sf, sizeof sf);
    isotp_on_frame(&link, &frame, 0u);
    TEST_ASSERT_FALSE(take());
}

static void test_ff_len_below_63_on_fd_ignored(void)
{
    fill_message(message, 62);
    can_frame_t first = make_first_frame(62);
    isotp_on_frame(&link, &first, 0u);

    TEST_ASSERT_EQUAL(ISOTP_RX_IDLE, link.rx.state);
    TEST_ASSERT_EQUAL_INT(0, tx_spy.count); /* no flow control sent */
}

static void test_dlc_shorter_than_pci_ignored(void)
{
    const uint8_t sf[] = { 0x05, 1, 2 };
    can_frame_t frame = make_frame(3, sf, sizeof sf); /* claims 5 bytes, carries 2 */
    isotp_on_frame(&link, &frame, 0u);
    TEST_ASSERT_FALSE(take());
}

static void test_ff_4095_bytes_accepted_with_cts(void)
{
    uint8_t bytes[64] = { 0x1F, 0xFF };
    can_frame_t first = make_frame(64, bytes, sizeof bytes);
    isotp_on_frame(&link, &first, 0u);

    TEST_ASSERT_EQUAL(ISOTP_RX_IN_PROGRESS, link.rx.state);
    TEST_ASSERT_EQUAL_HEX8(0x30, tx_spy.frames[0].data[0]);
}

static void test_escape_ff_larger_than_buffer_sends_overflow(void)
{
    uint8_t bytes[64] = { 0x10, 0x00, 0x00, 0x00, 0x10, 0x00 }; /* 32-bit length 4096 */
    can_frame_t first = make_frame(64, bytes, sizeof bytes);
    isotp_on_frame(&link, &first, 0u);

    TEST_ASSERT_EQUAL(ISOTP_RX_IDLE, link.rx.state);
    TEST_ASSERT_EQUAL_INT(1, tx_spy.count);
    TEST_ASSERT_EQUAL_HEX8(0x32, tx_spy.frames[0].data[0]);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_classic_sf_3_bytes);
    RUN_TEST(test_fd_escape_sf_20_bytes);
    RUN_TEST(test_ff_cf_reassembly_100_bytes);
    RUN_TEST(test_wrong_sn_aborts_and_counts_err);
    RUN_TEST(test_unexpected_cf_ignored);
    RUN_TEST(test_new_sf_during_rx_restarts);
    RUN_TEST(test_sf_dl_zero_ignored);
    RUN_TEST(test_fd_escape_sf_len_below_8_ignored);
    RUN_TEST(test_ff_len_below_63_on_fd_ignored);
    RUN_TEST(test_dlc_shorter_than_pci_ignored);
    RUN_TEST(test_ff_4095_bytes_accepted_with_cts);
    RUN_TEST(test_escape_ff_larger_than_buffer_sends_overflow);
    return UNITY_END();
}
