/**
 * @file isotp.h
 * @brief ISO-TP (ISO 15765-2:2016) transport over CAN-FD: one connection, both directions.
 *
 * Messages up to 4095 bytes are split into frames:
 *   Single Frame (SF)      whole message in one frame (<= 7 bytes classic, <= 62 bytes FD "escape" SF)
 *   First Frame (FF)       total length + first data bytes
 *   Consecutive Frame (CF) the rest, with a 4-bit sequence number
 *   Flow Control (FC)      receiver -> sender: continue (CTS), wait, or overflow
 */
#ifndef ISOTP_H
#define ISOTP_H

#include <stdbool.h>
#include <stdint.h>

#include "can_types.h"

#define ISOTP_MAX_MSG 4095u

/** Static settings of one connection. */
typedef struct {
    uint32_t tx_id;        /**< ID used for our frames (e.g. 0x7E8). */
    uint8_t  tx_dl;        /**< Largest frame we send: 8 (classic) or 64 (FD). */
    uint8_t  padding;      /**< Fill byte for unused frame bytes (0xCC). */
    uint8_t  frame_flags;  /**< CAN_FLAG_* for our frames (FD | BRS). */
    uint32_t timeout_ms;   /**< N_Bs and N_Cr: max wait for FC / next CF (1000 ms). */
} isotp_cfg_t;

typedef enum { ISOTP_RX_IDLE, ISOTP_RX_IN_PROGRESS } isotp_rx_state_t;
typedef enum { ISOTP_TX_IDLE, ISOTP_TX_WAIT_FC, ISOTP_TX_SENDING_CF } isotp_tx_state_t;

/** Receive side: reassembles one message. */
typedef struct {
    isotp_rx_state_t state;
    uint8_t  buf[ISOTP_MAX_MSG];
    uint16_t len;            /**< Total message length announced by SF/FF. */
    uint16_t pos;            /**< Bytes received so far. */
    uint8_t  next_sn;        /**< Expected CF sequence number. */
    bool     done;           /**< A complete message waits in buf. */
    uint32_t last_frame_ms;  /**< For the N_Cr timeout. */
    uint32_t error_count;
} isotp_rx_t;

/** Transmit side: segments one message. */
typedef struct {
    isotp_tx_state_t state;
    uint8_t  buf[ISOTP_MAX_MSG];
    uint16_t len;
    uint16_t pos;            /**< Bytes already sent. */
    uint8_t  next_sn;
    uint8_t  block_size;     /**< CFs per block from the receiver's FC (0 = no limit). */
    uint8_t  block_left;     /**< CFs left in the current block. */
    uint32_t stmin_ms;       /**< Minimum gap between CFs. */
    uint32_t deadline_ms;    /**< N_Bs: when waiting for FC gives up. */
    uint32_t next_cf_ms;     /**< Earliest time for the next CF. */
    uint32_t error_count;
} isotp_tx_t;

typedef struct {
    isotp_cfg_t cfg;
    can_send_fn send;
    void       *send_ctx;
    isotp_rx_t  rx;
    isotp_tx_t  tx;
} isotp_t;

void isotp_init(isotp_t *link, const isotp_cfg_t *cfg, can_send_fn send, void *send_ctx);

/** Feed every frame received on our request ID (data frames and flow control). */
void isotp_on_frame(isotp_t *link, const can_frame_t *frame, uint32_t now_ms);

/** Take a completely received message. Returns false if none is waiting or @p capacity is too small. */
bool isotp_take_rx(isotp_t *link, uint8_t *buf, uint16_t capacity, uint16_t *len);

/**
 * @brief Start sending a message (copied into the link's buffer).
 * @return false if a transmission is already running, or len is 0 or above ISOTP_MAX_MSG.
 */
bool isotp_send(isotp_t *link, const uint8_t *data, uint16_t len, uint32_t now_ms);

/** Drive timeouts and consecutive frames. Call every few milliseconds. */
void isotp_poll(isotp_t *link, uint32_t now_ms);

bool isotp_tx_busy(const isotp_t *link);

#endif /* ISOTP_H */
