/**
 * @file uds_test_support.h
 * @brief Request/response helpers shared by the UDS tests.
 */
#ifndef UDS_TEST_SUPPORT_H
#define UDS_TEST_SUPPORT_H

#include <string.h>

#include "unity.h"
#include "uds_server.h"

static uds_server_t server;
static uint8_t response[4096];
static size_t response_len;

/* Send a request given as a byte list, physical addressing. */
#define REQUEST(now_ms, ...) do { \
        const uint8_t request_bytes_[] = { __VA_ARGS__ }; \
        response_len = uds_process(&server, request_bytes_, sizeof request_bytes_, false, \
                                   response, sizeof response, (now_ms)); \
    } while (0)

#define REQUEST_FUNCTIONAL(now_ms, ...) do { \
        const uint8_t request_bytes_[] = { __VA_ARGS__ }; \
        response_len = uds_process(&server, request_bytes_, sizeof request_bytes_, true, \
                                   response, sizeof response, (now_ms)); \
    } while (0)

#define EXPECT_RESPONSE(...) do { \
        const uint8_t expected_[] = { __VA_ARGS__ }; \
        TEST_ASSERT_EQUAL_size_t_MESSAGE(sizeof expected_, response_len, "response length"); \
        TEST_ASSERT_EQUAL_HEX8_ARRAY(expected_, response, sizeof expected_); \
    } while (0)

#define EXPECT_NRC(sid, nrc) EXPECT_RESPONSE(0x7F, (sid), (nrc))

#define EXPECT_NO_RESPONSE() TEST_ASSERT_EQUAL_size_t_MESSAGE(0, response_len, "expected no response")

#endif /* UDS_TEST_SUPPORT_H */
