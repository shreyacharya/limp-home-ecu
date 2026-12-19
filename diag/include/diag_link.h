/**
 * @file diag_link.h
 * @brief UDS over ISO-TP: physical (0x7E0) and functional (0x7DF) requests, responses on 0x7E8.
 *
 * Every response leaves through the physical link, because the tester sends its
 * flow-control frames for a multi-frame response on the physical request ID.
 */
#ifndef DIAG_LINK_H
#define DIAG_LINK_H

#include <stdbool.h>
#include <stdint.h>

#include "can_types.h"
#include "isotp.h"
#include "uds_server.h"

#define DIAG_ID_PHYSICAL    0x7E0u
#define DIAG_ID_FUNCTIONAL  0x7DFu
#define DIAG_ID_RESPONSE    0x7E8u
#define DIAG_TICK_MS        5u
#define DIAG_RESPONSE_MAX   512u

typedef struct {
    isotp_t      physical;
    isotp_t      functional;
    uds_server_t uds;
    bool         response_in_flight;  /**< Waiting for the last response to leave the link. */
    uint8_t      request[ISOTP_MAX_MSG];
    uint8_t      response[DIAG_RESPONSE_MAX];
} diag_link_t;

void diag_link_init(diag_link_t *link, const uds_cfg_t *uds_cfg, can_send_fn send, void *send_ctx,
                    uint32_t now_ms);

/** Feed a frame received on 0x7E0 or 0x7DF (others are ignored). */
void diag_link_on_frame(diag_link_t *link, const can_frame_t *frame, uint32_t now_ms);

/** Run every DIAG_TICK_MS: ISO-TP timing, request handling, UDS timers. */
void diag_link_tick(diag_link_t *link, uint32_t now_ms);

#endif /* DIAG_LINK_H */
