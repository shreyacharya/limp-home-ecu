/**
 * @file can_dlc.c
 * @brief CAN-FD DLC <-> payload length mapping.
 */
#include "can_dlc.h"

#define DLC_CODE_COUNT 16u

/* Payload length in bytes for each DLC code. */
static const uint8_t dlc_to_len_table[DLC_CODE_COUNT] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64
};

uint8_t can_dlc_to_len(uint8_t dlc)
{
    if (dlc >= DLC_CODE_COUNT) {
        return CAN_DLC_INVALID;
    }
    return dlc_to_len_table[dlc];
}

uint8_t can_len_to_dlc(uint8_t len)
{
    for (uint8_t dlc = 0; dlc < DLC_CODE_COUNT; dlc++) {
        if (dlc_to_len_table[dlc] == len) {
            return dlc;
        }
    }
    return CAN_DLC_INVALID;
}

uint8_t can_round_up_len(uint8_t len)
{
    for (uint8_t dlc = 0; dlc < DLC_CODE_COUNT; dlc++) {
        if (dlc_to_len_table[dlc] >= len) {
            return dlc_to_len_table[dlc];
        }
    }
    return CAN_DLC_INVALID;
}
