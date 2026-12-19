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

/* Frames shorter than 8 bytes are padded to 8; longer ones to the next valid CAN-FD length. */
static uint8_t padded_frame_len(uint16_t bytes)
{
    return (bytes <= CAN_CLASSIC_MAX_LEN) ? (uint8_t)CAN_CLASSIC_MAX_LEN : can_round_up_len((uint8_t)bytes);
}

/* Largest single-frame payload for our frame size: 7 classic, 62 with 64-byte frames. */
static uint16_t single_frame_max(const isotp_t *link)
{
    return (link->cfg.tx_dl > CAN_CLASSIC_MAX_LEN) ? (uint16_t)(link->cfg.tx_dl - 2u) : (uint16_t)CLASSIC_SF_MAX;
}

static uint32_t stmin_to_ms(uint8_t stmin)
{
    if (stmin <= 0x7Fu) {
        return stmin;           /* 0..127 ms */
    }
    if (stmin >= 0xF1u && stmin <= 0xF9u) {
        return 1u;              /* 100..900 us: rounded up to our 1 ms tick */
    }
    return 0x7Fu;               /* reserved values: use the slowest rate */
}

static bool is_due(uint32_t now_ms, uint32_t deadline_ms)
{
    return (int32_t)(now_ms - deadline_ms) >= 0;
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

static void tx_abort(isotp_tx_t *tx)
{
    tx->state = ISOTP_TX_IDLE;
    tx->error_count++;
}

static void on_flow_control(isotp_t *link, const can_frame_t *frame, uint32_t now_ms)
{
    isotp_tx_t *tx = &link->tx;
    if (tx->state != ISOTP_TX_WAIT_FC || frame->len < 3u) {
        return;
    }
    switch (frame->data[0] & 0x0Fu) {
    case FC_CONTINUE_TO_SEND:
        tx->block_size = frame->data[1];
        tx->block_left = frame->data[1];
        tx->stmin_ms = stmin_to_ms(frame->data[2]);
        tx->next_cf_ms = now_ms;
        tx->state = ISOTP_TX_SENDING_CF;
        break;
    case FC_WAIT:
        tx->deadline_ms = now_ms + link->cfg.timeout_ms;
        break;
    case FC_OVERFLOW:
    default:
        tx_abort(tx);
        break;
    }
}

/* Send the next consecutive frame. Returns false if the transmitter refused it. */
static bool send_next_cf(isotp_t *link)
{
    isotp_tx_t *tx = &link->tx;
    uint8_t payload[CAN_MAX_LEN];
    uint16_t remaining = (uint16_t)(tx->len - tx->pos);
    uint16_t chunk = (uint16_t)(link->cfg.tx_dl - 1u);
    if (chunk > remaining) {
        chunk = remaining;
    }

    payload[0] = (uint8_t)((PCI_CONSECUTIVE_FRAME << 4) | tx->next_sn);
    memcpy(&payload[1], &tx->buf[tx->pos], chunk);
    if (!send_frame(link, payload, (uint8_t)(chunk + 1u), padded_frame_len((uint16_t)(chunk + 1u)))) {
        return false;
    }
    tx->pos = (uint16_t)(tx->pos + chunk);
    tx->next_sn = (uint8_t)((tx->next_sn + 1u) & SN_MASK);
    return true;
}

/* Send as many consecutive frames as STmin and the block size allow right now. */
static void tx_send_consecutive_frames(isotp_t *link, uint32_t now_ms)
{
    isotp_tx_t *tx = &link->tx;
    while (tx->state == ISOTP_TX_SENDING_CF && is_due(now_ms, tx->next_cf_ms)) {
        if (!send_next_cf(link)) {
            return; /* transmitter full: retry at the next poll */
        }
        if (tx->pos >= tx->len) {
            tx->state = ISOTP_TX_IDLE;
            return;
        }
        if (tx->block_size != 0u && --tx->block_left == 0u) {
            tx->state = ISOTP_TX_WAIT_FC;
            tx->deadline_ms = now_ms + link->cfg.timeout_ms;
            return;
        }
        tx->next_cf_ms = now_ms + tx->stmin_ms;
        if (tx->stmin_ms != 0u) {
            return;
        }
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
    case PCI_FLOW_CONTROL:
        on_flow_control(link, frame, now_ms);
        break;
    default:
        break;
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

bool isotp_send(isotp_t *link, const uint8_t *data, uint16_t len, uint32_t now_ms)
{
    isotp_tx_t *tx = &link->tx;
    if (tx->state != ISOTP_TX_IDLE || len == 0u || len > ISOTP_MAX_MSG) {
        return false;
    }
    uint8_t payload[CAN_MAX_LEN];

    if (len <= single_frame_max(link)) {
        uint8_t header_len;
        if (len <= CLASSIC_SF_MAX) {
            payload[0] = (uint8_t)len;                  /* classic SF: 0x0L */
            header_len = 1u;
        } else {
            payload[0] = 0x00u;                         /* escape SF: 0x00, length */
            payload[1] = (uint8_t)len;
            header_len = 2u;
        }
        memcpy(&payload[header_len], data, len);
        uint16_t frame_bytes = (uint16_t)(header_len + len);
        return send_frame(link, payload, (uint8_t)frame_bytes, padded_frame_len(frame_bytes));
    }

    /* First frame: 12-bit length, then as much data as fits. */
    uint16_t first_chunk = (uint16_t)(link->cfg.tx_dl - 2u);
    payload[0] = (uint8_t)((PCI_FIRST_FRAME << 4) | (len >> 8));
    payload[1] = (uint8_t)(len & 0xFFu);
    memcpy(&payload[2], data, first_chunk);
    if (!send_frame(link, payload, link->cfg.tx_dl, link->cfg.tx_dl)) {
        return false;
    }

    memcpy(tx->buf, data, len);
    tx->len = len;
    tx->pos = first_chunk;
    tx->next_sn = 1u;
    tx->state = ISOTP_TX_WAIT_FC;
    tx->deadline_ms = now_ms + link->cfg.timeout_ms;
    return true;
}

void isotp_poll(isotp_t *link, uint32_t now_ms)
{
    isotp_rx_t *rx = &link->rx;
    if (rx->state == ISOTP_RX_IN_PROGRESS && is_due(now_ms, rx->last_frame_ms + link->cfg.timeout_ms)) {
        rx_abort(rx);  /* N_Cr: next consecutive frame never came */
    }

    isotp_tx_t *tx = &link->tx;
    if (tx->state == ISOTP_TX_WAIT_FC && is_due(now_ms, tx->deadline_ms)) {
        tx_abort(tx);  /* N_Bs: flow control never came */
    }
    tx_send_consecutive_frames(link, now_ms);
}

bool isotp_tx_busy(const isotp_t *link)
{
    return link->tx.state != ISOTP_TX_IDLE;
}
