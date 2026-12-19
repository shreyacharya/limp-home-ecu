/**
 * @file isotp_test_support.h
 * @brief Shared helpers for the ISO-TP tests: a spy transmitter and frame builders.
 */
#ifndef ISOTP_TEST_SUPPORT_H
#define ISOTP_TEST_SUPPORT_H

#include <string.h>

#include "isotp.h"

#define SPY_MAX_FRAMES 64

typedef struct {
    can_frame_t frames[SPY_MAX_FRAMES];
    int         count;
    bool        refuse;  /**< Make every send fail (TX FIFO full). */
} tx_spy_t;

static tx_spy_t tx_spy;

static bool spy_send(const can_frame_t *frame, void *ctx)
{
    (void)ctx;
    if (tx_spy.refuse || tx_spy.count >= SPY_MAX_FRAMES) {
        return false;
    }
    tx_spy.frames[tx_spy.count++] = *frame;
    return true;
}

static const isotp_cfg_t test_cfg = {
    .tx_id = 0x7E8u, .tx_dl = 64u, .padding = 0xCCu,
    .frame_flags = CAN_FLAG_FD | CAN_FLAG_BRS, .timeout_ms = 1000u,
};

/* Frame with the given bytes; the rest of the frame (up to len) is 0xCC padding. */
static can_frame_t make_frame(uint8_t len, const uint8_t *bytes, uint8_t byte_count)
{
    can_frame_t frame;
    memset(&frame, 0, sizeof frame);
    frame.id = 0x7E0u;
    frame.len = len;
    frame.flags = CAN_FLAG_FD | CAN_FLAG_BRS;
    memset(frame.data, 0xCC, len);
    memcpy(frame.data, bytes, byte_count);
    return frame;
}

/* Predictable message content: byte i = i mod 251. */
static void fill_message(uint8_t *buf, uint16_t len)
{
    for (uint16_t i = 0; i < len; i++) {
        buf[i] = (uint8_t)(i % 251u);
    }
}

#endif /* ISOTP_TEST_SUPPORT_H */
