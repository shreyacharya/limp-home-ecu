/**
 * @file uds_server.h
 * @brief UDS (ISO 14229-1) diagnostic server: services 0x10 0x11 0x14 0x19 0x22 0x3E.
 *
 * Request:  SID, parameters...
 * Positive: SID + 0x40, parameters...
 * Negative: 0x7F, SID, NRC
 *
 * The server works on complete messages; ISO-TP moves them over CAN.
 */
#ifndef UDS_SERVER_H
#define UDS_SERVER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "dtc.h"

/* Service identifiers */
#define UDS_SID_SESSION_CONTROL   0x10u
#define UDS_SID_ECU_RESET         0x11u
#define UDS_SID_CLEAR_DTC         0x14u
#define UDS_SID_READ_DTC_INFO     0x19u
#define UDS_SID_READ_DID          0x22u
#define UDS_SID_TESTER_PRESENT    0x3Eu
#define UDS_NEGATIVE_RESPONSE     0x7Fu
#define UDS_POSITIVE_OFFSET       0x40u
#define UDS_SUPPRESS_POS_RESP_BIT 0x80u

/* Negative response codes */
#define UDS_NRC_POSITIVE                      0x00u /**< not an NRC: "no error" */
#define UDS_NRC_SERVICE_NOT_SUPPORTED         0x11u
#define UDS_NRC_SUBFUNCTION_NOT_SUPPORTED     0x12u
#define UDS_NRC_INCORRECT_LENGTH              0x13u
#define UDS_NRC_RESPONSE_TOO_LONG             0x14u
#define UDS_NRC_CONDITIONS_NOT_CORRECT        0x22u
#define UDS_NRC_REQUEST_OUT_OF_RANGE          0x31u
#define UDS_NRC_GENERAL_PROGRAMMING_FAILURE   0x72u
#define UDS_NRC_RESPONSE_PENDING              0x78u
#define UDS_NRC_SUBFUNCTION_NOT_IN_SESSION    0x7Eu
#define UDS_NRC_SERVICE_NOT_IN_SESSION        0x7Fu

/* Timing (ms) */
#define UDS_P2_MS        50u
#define UDS_P2_STAR_MS   5000u
#define UDS_S3_MS        5000u
#define UDS_PENDING_REPEAT_MS 4000u  /**< Resend 0x78 before the tester's P2* expires. */

typedef enum {
    UDS_SESSION_DEFAULT  = 0x01,
    UDS_SESSION_EXTENDED = 0x03
} uds_session_t;

/** Progress of the NVM save behind a 0x14 clear. */
typedef enum {
    UDS_CLEAR_PENDING,
    UDS_CLEAR_OK,
    UDS_CLEAR_FAILED
} uds_clear_status_t;

/** One readable data identifier. read() fills @p out and returns the byte count. */
typedef struct {
    uint16_t did;
    size_t (*read)(uint8_t *out, size_t capacity, void *ctx);
    void    *ctx;
} uds_did_t;

/** Everything the server needs from the rest of the ECU. */
typedef struct {
    const uds_did_t *dids;
    uint8_t          did_count;
    dtc_mgr_t       *dtc;                                 /**< for 0x19 and 0x14 */
    void (*request_reset)(uint8_t reset_type, void *ctx); /**< called after the 0x11 response is sent */
    bool (*start_clear)(void *ctx);                       /**< clear DTCs, queue the NVM save; false = busy */
    uds_clear_status_t (*clear_status)(void *ctx);        /**< progress of that save */
    void *ctx;
} uds_cfg_t;

typedef struct {
    uds_cfg_t     cfg;
    uds_session_t session;
    uint32_t      s3_deadline_ms;    /**< Non-default session falls back to default here. */
    bool          clear_pending;     /**< 0x14 answered with 0x78, final answer still owed. */
    uint32_t      pending_repeat_ms; /**< When to resend 0x78. */
    bool          reset_pending;
    uint8_t       reset_type;
} uds_server_t;

void uds_init(uds_server_t *server, const uds_cfg_t *cfg, uint32_t now_ms);

/**
 * @brief Handle one complete request.
 * @param functional true if it came on the functional (broadcast) address.
 * @return Response length in @p resp; 0 means "send nothing".
 */
size_t uds_process(uds_server_t *server, const uint8_t *req, size_t len, bool functional,
                   uint8_t *resp, size_t capacity, uint32_t now_ms);

/** Time-driven work: S3 expiry, repeated 0x78, the final answer of a pending 0x14. Returns a response length or 0. */
size_t uds_poll(uds_server_t *server, uint32_t now_ms, uint8_t *resp, size_t capacity);

/** Tell the server its last response has left the ECU (triggers a pending reset). */
void uds_on_response_sent(uds_server_t *server);

#endif /* UDS_SERVER_H */
