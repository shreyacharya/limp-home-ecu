/**
 * @file can_types.h
 * @brief Hardware-independent CAN / CAN-FD frame and bus status types.
 */
#ifndef CAN_TYPES_H
#define CAN_TYPES_H

#include <stdbool.h>
#include <stdint.h>

#define CAN_MAX_LEN       64u    /**< Largest CAN-FD payload in bytes. */
#define CAN_CLASSIC_MAX_LEN 8u   /**< Largest classic CAN payload in bytes. */

#define CAN_FLAG_FD   0x01u  /**< Frame uses the CAN-FD format. */
#define CAN_FLAG_BRS  0x02u  /**< Bit rate switch: data phase at the fast bit rate (FD only). */
#define CAN_FLAG_EXT  0x04u  /**< 29-bit extended identifier. */

/** One CAN or CAN-FD frame. Only the first @c len bytes of @c data are valid. */
typedef struct {
    uint32_t id;                 /**< 11-bit (standard) or 29-bit (CAN_FLAG_EXT) identifier. */
    uint8_t  len;                /**< Payload length in bytes: 0..8, 12, 16, 20, 24, 32, 48 or 64. */
    uint8_t  flags;              /**< CAN_FLAG_* bits. */
    uint8_t  data[CAN_MAX_LEN];
} can_frame_t;

/** Error state of the CAN controller, as read from its error counters. */
typedef struct {
    uint8_t tec;          /**< Transmit error counter. */
    uint8_t rec;          /**< Receive error counter. */
    bool    error_warning; /**< A counter has reached 96. */
    bool    error_passive; /**< A counter is above 127. */
    bool    bus_off;       /**< TEC went above 255: node is off the bus. */
} can_bus_status_t;

/** Hand one frame to a transmitter. Returns false if it could not be queued. */
typedef bool (*can_send_fn)(const can_frame_t *frame, void *ctx);

#endif /* CAN_TYPES_H */
