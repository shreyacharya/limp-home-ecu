/**
 * @file uds_server.c
 * @brief UDS request dispatch, sessions and negative-response rules.
 */
#include <string.h>

#include "uds_server.h"

/* Sessions in which a service may be used. */
#define IN_DEFAULT   0x01u
#define IN_EXTENDED  0x02u
#define IN_ANY       (IN_DEFAULT | IN_EXTENDED)

/** A request being handled. */
typedef struct {
    const uint8_t *data;   /**< data[0] is the SID */
    size_t         len;
    bool           functional;
    uint32_t       now_ms;
} uds_request_t;

/** The response being built. Handlers append bytes after the positive SID. */
typedef struct {
    uint8_t *buf;
    size_t   capacity;
    size_t   len;
    bool     suppress;     /**< "suppress positive response" bit was set */
} uds_response_t;

/** Returns UDS_NRC_POSITIVE, or the NRC to send. */
typedef uint8_t (*uds_handler_t)(uds_server_t *server, const uds_request_t *req, uds_response_t *resp);

typedef struct {
    uint8_t       sid;
    uds_handler_t handler;
    uint8_t       sessions;  /**< IN_* mask */
} uds_service_t;

/* ---------- response building ---------- */

/* Append bytes to the response; false if they do not fit. */
static bool resp_append(uds_response_t *resp, const uint8_t *bytes, size_t count)
{
    if (resp->len + count > resp->capacity) {
        return false;
    }
    memcpy(&resp->buf[resp->len], bytes, count);
    resp->len += count;
    return true;
}

static bool resp_append_byte(uds_response_t *resp, uint8_t byte)
{
    return resp_append(resp, &byte, 1u);
}

static size_t write_negative(uint8_t *buf, size_t capacity, uint8_t sid, uint8_t nrc)
{
    if (capacity < 3u) {
        return 0u;
    }
    buf[0] = UDS_NEGATIVE_RESPONSE;
    buf[1] = sid;
    buf[2] = nrc;
    return 3u;
}

/* ---------- helpers ---------- */

static uint8_t session_bit(uds_session_t session)
{
    return (session == UDS_SESSION_EXTENDED) ? IN_EXTENDED : IN_DEFAULT;
}

static void refresh_s3(uds_server_t *server, uint32_t now_ms)
{
    server->s3_deadline_ms = now_ms + UDS_S3_MS;
}

/* Sub-function byte without the suppress bit; records the suppress bit in the response. */
static uint8_t take_subfunction(const uds_request_t *req, uds_response_t *resp)
{
    resp->suppress = (req->data[1] & UDS_SUPPRESS_POS_RESP_BIT) != 0u;
    return (uint8_t)(req->data[1] & (uint8_t)~UDS_SUPPRESS_POS_RESP_BIT);
}

/* NRCs a server stays silent about when the request was functional (ISO 14229-1). */
static bool nrc_suppressed_for_functional(uint8_t nrc)
{
    return nrc == UDS_NRC_SERVICE_NOT_SUPPORTED || nrc == UDS_NRC_SUBFUNCTION_NOT_SUPPORTED ||
           nrc == UDS_NRC_REQUEST_OUT_OF_RANGE || nrc == UDS_NRC_SUBFUNCTION_NOT_IN_SESSION ||
           nrc == UDS_NRC_SERVICE_NOT_IN_SESSION;
}

/* ---------- 0x10 DiagnosticSessionControl ---------- */

static uint8_t handle_session_control(uds_server_t *server, const uds_request_t *req, uds_response_t *resp)
{
    if (req->len < 2u) {
        return UDS_NRC_INCORRECT_LENGTH;
    }
    uint8_t session = take_subfunction(req, resp);
    if (session != UDS_SESSION_DEFAULT && session != UDS_SESSION_EXTENDED) {
        return UDS_NRC_SUBFUNCTION_NOT_SUPPORTED;
    }
    if (req->len != 2u) {
        return UDS_NRC_INCORRECT_LENGTH;
    }

    server->session = (uds_session_t)session;
    refresh_s3(server, req->now_ms);

    const uint8_t timing[5] = {
        session,
        (uint8_t)(UDS_P2_MS >> 8), (uint8_t)(UDS_P2_MS & 0xFFu),
        (uint8_t)((UDS_P2_STAR_MS / 10u) >> 8), (uint8_t)((UDS_P2_STAR_MS / 10u) & 0xFFu),
    };
    return resp_append(resp, timing, sizeof timing) ? UDS_NRC_POSITIVE : UDS_NRC_RESPONSE_TOO_LONG;
}

/* ---------- 0x3E TesterPresent ---------- */

static uint8_t handle_tester_present(uds_server_t *server, const uds_request_t *req, uds_response_t *resp)
{
    (void)server;
    if (req->len < 2u) {
        return UDS_NRC_INCORRECT_LENGTH;
    }
    uint8_t subfunction = take_subfunction(req, resp);
    if (subfunction != 0x00u) {
        return UDS_NRC_SUBFUNCTION_NOT_SUPPORTED;
    }
    if (req->len != 2u) {
        return UDS_NRC_INCORRECT_LENGTH;
    }
    return resp_append_byte(resp, 0x00u) ? UDS_NRC_POSITIVE : UDS_NRC_RESPONSE_TOO_LONG;
}

/* ---------- 0x11 ECUReset ---------- */

#define RESET_HARD 0x01u
#define RESET_SOFT 0x03u

static uint8_t handle_ecu_reset(uds_server_t *server, const uds_request_t *req, uds_response_t *resp)
{
    if (req->len < 2u) {
        return UDS_NRC_INCORRECT_LENGTH;
    }
    uint8_t reset_type = take_subfunction(req, resp);
    if (reset_type != RESET_HARD && reset_type != RESET_SOFT) {
        return UDS_NRC_SUBFUNCTION_NOT_SUPPORTED;
    }
    if (req->len != 2u) {
        return UDS_NRC_INCORRECT_LENGTH;
    }
    /* The reset happens after the response has left the ECU (uds_on_response_sent). */
    server->reset_pending = true;
    server->reset_type = reset_type;
    return resp_append_byte(resp, reset_type) ? UDS_NRC_POSITIVE : UDS_NRC_RESPONSE_TOO_LONG;
}

/* ---------- 0x22 ReadDataByIdentifier ---------- */

#define DID_READ_BUFFER 64u

static const uds_did_t *find_did(const uds_server_t *server, uint16_t did)
{
    for (uint8_t i = 0; i < server->cfg.did_count; i++) {
        if (server->cfg.dids[i].did == did) {
            return &server->cfg.dids[i];
        }
    }
    return NULL;
}

static uint8_t handle_read_did(uds_server_t *server, const uds_request_t *req, uds_response_t *resp)
{
    /* SID followed by one or more 2-byte identifiers. */
    if (req->len < 3u || (req->len - 1u) % 2u != 0u) {
        return UDS_NRC_INCORRECT_LENGTH;
    }

    bool any_known = false;
    for (size_t pos = 1u; pos < req->len; pos += 2u) {
        uint16_t did = (uint16_t)((req->data[pos] << 8) | req->data[pos + 1u]);
        const uds_did_t *entry = find_did(server, did);
        if (entry == NULL) {
            continue; /* ISO 14229: unknown DIDs are skipped if at least one is known */
        }
        any_known = true;

        uint8_t value[DID_READ_BUFFER];
        size_t value_len = entry->read(value, sizeof value, entry->ctx);
        const uint8_t did_bytes[2] = { req->data[pos], req->data[pos + 1u] };
        if (!resp_append(resp, did_bytes, 2u) || !resp_append(resp, value, value_len)) {
            return UDS_NRC_RESPONSE_TOO_LONG;
        }
    }
    return any_known ? UDS_NRC_POSITIVE : UDS_NRC_REQUEST_OUT_OF_RANGE;
}

/* ---------- dispatch ---------- */

static const uds_service_t services[] = {
    { UDS_SID_SESSION_CONTROL, handle_session_control, IN_ANY },
    { UDS_SID_ECU_RESET,       handle_ecu_reset,       IN_EXTENDED },
    { UDS_SID_READ_DID,        handle_read_did,        IN_ANY },
    { UDS_SID_TESTER_PRESENT,  handle_tester_present,  IN_ANY },
};

static const uds_service_t *find_service(uint8_t sid)
{
    for (size_t i = 0; i < sizeof services / sizeof services[0]; i++) {
        if (services[i].sid == sid) {
            return &services[i];
        }
    }
    return NULL;
}

void uds_init(uds_server_t *server, const uds_cfg_t *cfg, uint32_t now_ms)
{
    memset(server, 0, sizeof *server);
    server->cfg = *cfg;
    server->session = UDS_SESSION_DEFAULT;
    refresh_s3(server, now_ms);
}

size_t uds_process(uds_server_t *server, const uint8_t *req, size_t len, bool functional,
                   uint8_t *resp, size_t capacity, uint32_t now_ms)
{
    if (len == 0u || capacity == 0u) {
        return 0u;
    }
    refresh_s3(server, now_ms);

    const uds_request_t request = { .data = req, .len = len, .functional = functional, .now_ms = now_ms };
    uds_response_t response = { .buf = resp, .capacity = capacity, .len = 0u, .suppress = false };
    uint8_t sid = req[0];
    uint8_t nrc;

    const uds_service_t *service = find_service(sid);
    if (service == NULL) {
        nrc = UDS_NRC_SERVICE_NOT_SUPPORTED;
    } else if ((service->sessions & session_bit(server->session)) == 0u) {
        nrc = UDS_NRC_SERVICE_NOT_IN_SESSION;
    } else {
        resp_append_byte(&response, (uint8_t)(sid + UDS_POSITIVE_OFFSET));
        nrc = service->handler(server, &request, &response);
    }

    if (nrc == UDS_NRC_POSITIVE) {
        if (response.suppress) {
            uds_on_response_sent(server); /* nothing will be sent: act on a pending reset now */
            return 0u;
        }
        return response.len;
    }
    server->reset_pending = false;
    if (functional && nrc_suppressed_for_functional(nrc)) {
        return 0u;
    }
    return write_negative(resp, capacity, sid, nrc);
}

size_t uds_poll(uds_server_t *server, uint32_t now_ms, uint8_t *resp, size_t capacity)
{
    (void)resp;
    (void)capacity;
    bool s3_expired = (int32_t)(now_ms - server->s3_deadline_ms) >= 0;
    if (server->session != UDS_SESSION_DEFAULT && s3_expired) {
        server->session = UDS_SESSION_DEFAULT;
    }
    return 0u;
}

void uds_on_response_sent(uds_server_t *server)
{
    if (!server->reset_pending) {
        return;
    }
    server->reset_pending = false;
    if (server->cfg.request_reset != NULL) {
        server->cfg.request_reset(server->reset_type, server->cfg.ctx);
    }
}
