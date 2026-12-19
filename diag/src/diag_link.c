/**
 * @file diag_link.c
 * @brief Glue between the two ISO-TP links and the UDS server.
 */
#include "diag_link.h"

#define ISOTP_TIMEOUT_MS  1000u   /* N_Bs and N_Cr */
#define ISOTP_PADDING     0xCCu

void diag_link_init(diag_link_t *link, const uds_cfg_t *uds_cfg, can_send_fn send, void *send_ctx,
                    uint32_t now_ms)
{
    const isotp_cfg_t isotp_cfg = {
        .tx_id = DIAG_ID_RESPONSE,
        .tx_dl = CAN_MAX_LEN,
        .padding = ISOTP_PADDING,
        .frame_flags = CAN_FLAG_FD | CAN_FLAG_BRS,
        .timeout_ms = ISOTP_TIMEOUT_MS,
    };
    isotp_init(&link->physical, &isotp_cfg, send, send_ctx);
    isotp_init(&link->functional, &isotp_cfg, send, send_ctx);
    uds_init(&link->uds, uds_cfg, now_ms);
    link->response_in_flight = false;
}

void diag_link_on_frame(diag_link_t *link, const can_frame_t *frame, uint32_t now_ms)
{
    if (frame->id == DIAG_ID_PHYSICAL) {
        isotp_on_frame(&link->physical, frame, now_ms);
    } else if (frame->id == DIAG_ID_FUNCTIONAL) {
        isotp_on_frame(&link->functional, frame, now_ms);
    }
}

static bool send_response(diag_link_t *link, size_t len, uint32_t now_ms)
{
    if (len == 0u) {
        return false;
    }
    link->response_in_flight = isotp_send(&link->physical, link->response, (uint16_t)len, now_ms);
    return link->response_in_flight;
}

/* Answer one waiting request; physical requests go first. */
static bool serve_request(diag_link_t *link, uint32_t now_ms)
{
    uint16_t len = 0;
    bool functional = false;
    if (!isotp_take_rx(&link->physical, link->request, sizeof link->request, &len)) {
        if (!isotp_take_rx(&link->functional, link->request, sizeof link->request, &len)) {
            return false;
        }
        functional = true;
    }
    size_t response_len = uds_process(&link->uds, link->request, len, functional,
                                      link->response, sizeof link->response, now_ms);
    return send_response(link, response_len, now_ms);
}

void diag_link_tick(diag_link_t *link, uint32_t now_ms)
{
    isotp_poll(&link->physical, now_ms);
    isotp_poll(&link->functional, now_ms);

    if (isotp_tx_busy(&link->physical)) {
        return;   /* one response at a time; requests wait in their link */
    }
    if (link->response_in_flight) {
        link->response_in_flight = false;
        uds_on_response_sent(&link->uds);   /* may reset the ECU (0x11) */
    }

    if (!serve_request(link, now_ms)) {
        size_t len = uds_poll(&link->uds, now_ms, link->response, sizeof link->response);
        (void)send_response(link, len, now_ms);
    }
}
