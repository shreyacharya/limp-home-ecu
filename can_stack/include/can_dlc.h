/**
 * @file can_dlc.h
 * @brief Conversion between CAN-FD payload lengths and the 4-bit DLC code.
 *
 * DLC 0..8 mean 0..8 bytes. DLC 9..15 mean 12, 16, 20, 24, 32, 48, 64 bytes.
 */
#ifndef CAN_DLC_H
#define CAN_DLC_H

#include <stdbool.h>
#include <stdint.h>

#define CAN_DLC_INVALID 0xFFu  /**< Returned for lengths or codes that do not exist. */

/** DLC code for an exact payload length, or CAN_DLC_INVALID (e.g. for 13). */
uint8_t can_len_to_dlc(uint8_t len);

/** Payload length for a DLC code 0..15, or CAN_DLC_INVALID for codes above 15. */
uint8_t can_dlc_to_len(uint8_t dlc);

/** Smallest valid FD length that holds @p len bytes (13 -> 16), or CAN_DLC_INVALID above 64. */
uint8_t can_round_up_len(uint8_t len);

/** Payload length of a received frame: a classic frame with DLC 9..15 still carries 8 bytes. */
uint8_t can_rx_len(uint8_t dlc, bool fd);

#endif /* CAN_DLC_H */
