/**
 * @file isotp.c
 * @brief ISO 15765-2 segmentation and reassembly over CAN-FD.
 */
#include <string.h>

#include "can_dlc.h"
#include "isotp.h"

/* Protocol control information: high nibble of the first byte. */
#define PCI_SINGLE_FRAME       0x0u
#define PCI_FIRST_FRAME        0x1u
#define PCI_CONSECUTIVE_FRAME  0x2u
#define PCI_FLOW_CONTROL       0x3u

#define FC_CONTINUE_TO_SEND  0x0u
#define FC_WAIT              0x1u
#define FC_OVERFLOW          0x2u
#define FC_FRAME_LEN         8u   /* our flow control is always a short frame */

#define CLASSIC_SF_MAX       7u   /* data bytes in a single frame with 8-byte CAN_DL */
#define ESCAPE_SF_MIN        8u   /* an escape SF must carry more than a classic SF */
#define FD_FF_MIN_LEN        63u  /* FD message shorter than this must be a single frame */
#define CLASSIC_FF_MIN_LEN   8u
#define SN_MASK              0x0Fu

static uint8_t pci_type(const can_frame_t *frame)
{
    return (uint8_t)(frame->data[0] >> 4);
}

/* Send one of our frames: `payload` bytes first, padding up to a valid frame length. */
static bool send_frame(isotp_t *link, const uint8_t *payload, uint8_t payload_len, uint8_t frame_len)
{
    can_frame_t frame;
    memset(&frame, 0, sizeof frame);
    frame.id = link->cfg.tx_id;
    frame.flags = link->cfg.frame_flags;
    frame.len = frame_len;
    memset(frame.data, link->cfg.padding, frame_len);
    memcpy(frame.data, payload, payload_len);
    return link->send(&frame, link->send_ctx);
}

static void send_flow_control(isotp_t *link, uint8_t flow_status)
{
    const uint8_t fc[3] = { (uint8_t)((PCI_FLOW_CONTROL << 4) | flow_status), 0x00u /* BS */, 0x00u /* STmin */ };
    send_frame(link, fc, sizeof fc, FC_FRAME_LEN);
}

static void rx_abort(isotp_rx_t *rx)
{
    rx->state = ISOTP_RX_IDLE;
    rx->error_count++;
}

static void rx_complete(isotp_rx_t *rx)
{
    rx->state = ISOTP_RX_IDLE;
    rx->done = true;
}

static void on_single_frame(isotp_t *link, const can_frame_t *frame)
{
    uint16_t data_len = frame->data[0] & 0x0Fu;
    uint8_t data_offset = 1u;

    if (frame->len <= CAN_CLASSIC_MAX_LEN) {
        if (data_len == 0u || data_len > frame->len - 1u) {
            return; /* empty, or the frame is shorter than the PCI claims */
        }
    } else {
        /* Escape SF: byte 0 = 0x00, byte 1 = length. */
        if (data_len != 0u || frame->len < 2u) {
            return;
        }
        data_len = frame->data[1];
        data_offset = 2u;
        if (data_len < ESCAPE_SF_MIN || data_len > frame->len - 2u) {
            return;
        }
    }

    isotp_rx_t *rx = &link->rx;
    memcpy(rx->buf, &frame->data[data_offset], data_len);
    rx->len = data_len;
    rx->pos = data_len;
    rx_complete(rx); /* a new SF also replaces any reception in progress */
}

static void on_first_frame(isotp_t *link, const can_frame_t *frame, uint32_t now_ms)
{
    if (frame->len < CAN_CLASSIC_MAX_LEN) {
        return; /* a first frame always fills its CAN frame */
    }
    uint32_t total = ((uint32_t)(frame->data[0] & 0x0Fu) << 8) | frame->data[1];
    uint8_t data_offset = 2u;

    if (total == 0u) {
        /* Escape FF: 32-bit length in bytes 2..5 (messages >= 4096 bytes). */
        total = ((uint32_t)frame->data[2] << 24) | ((uint32_t)frame->data[3] << 16) |
                ((uint32_t)frame->data[4] << 8) | frame->data[5];
        data_offset = 6u;
    }

    uint32_t min_len = (frame->len > CAN_CLASSIC_MAX_LEN) ? FD_FF_MIN_LEN : CLASSIC_FF_MIN_LEN;
    if (total < min_len) {
        return; /* should have been a single frame */
    }
    if (total > ISOTP_MAX_MSG) {
        send_flow_control(link, FC_OVERFLOW);
        return;
    }

    isotp_rx_t *rx = &link->rx;
    uint16_t first_chunk = (uint16_t)(frame->len - data_offset);
    memcpy(rx->buf, &frame->data[data_offset], first_chunk);
    rx->len = (uint16_t)total;
    rx->pos = first_chunk;
    rx->next_sn = 1u;
    rx->done = false;
    rx->state = ISOTP_RX_IN_PROGRESS;
    rx->last_frame_ms = now_ms;
    send_flow_control(link, FC_CONTINUE_TO_SEND);
}

static void on_consecutive_frame(isotp_t *link, const can_frame_t *frame, uint32_t now_ms)
{
    isotp_rx_t *rx = &link->rx;
    if (rx->state != ISOTP_RX_IN_PROGRESS) {
        return; /* not expecting one */
    }
    if ((frame->data[0] & SN_MASK) != rx->next_sn) {
        rx_abort(rx);
        return;
    }

    uint16_t remaining = (uint16_t)(rx->len - rx->pos);
    uint16_t chunk = (uint16_t)(frame->len - 1u);
    if (chunk > remaining) {
        chunk = remaining;
    }
    memcpy(&rx->buf[rx->pos], &frame->data[1], chunk);
    rx->pos = (uint16_t)(rx->pos + chunk);
    rx->next_sn = (uint8_t)((rx->next_sn + 1u) & SN_MASK);
    rx->last_frame_ms = now_ms;

    if (rx->pos >= rx->len) {
        rx_complete(rx);
    }
}

void isotp_init(isotp_t *link, const isotp_cfg_t *cfg, can_send_fn send, void *send_ctx)
{
    memset(link, 0, sizeof *link);
    link->cfg = *cfg;
    link->send = send;
    link->send_ctx = send_ctx;
}

void isotp_on_frame(isotp_t *link, const can_frame_t *frame, uint32_t now_ms)
{
    if (frame->len == 0u) {
        return;
    }
    switch (pci_type(frame)) {
    case PCI_SINGLE_FRAME:
        on_single_frame(link, frame);
        break;
    case PCI_FIRST_FRAME:
        on_first_frame(link, frame, now_ms);
        break;
    case PCI_CONSECUTIVE_FRAME:
        on_consecutive_frame(link, frame, now_ms);
        break;
    default:
        break; /* flow control for our own transmissions: transmit side */
    }
}

bool isotp_take_rx(isotp_t *link, uint8_t *buf, uint16_t capacity, uint16_t *len)
{
    isotp_rx_t *rx = &link->rx;
    if (!rx->done || rx->len > capacity) {
        return false;
    }
    memcpy(buf, rx->buf, rx->len);
    *len = rx->len;
    rx->done = false;
    return true;
}
