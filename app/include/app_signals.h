/**
 * @file app_signals.h
 * @brief Packing and unpacking of the application CAN messages (message map in the design spec, section 5).
 */
#ifndef APP_SIGNALS_H
#define APP_SIGNALS_H

#include <stdbool.h>
#include <stdint.h>

#include "can_types.h"

/* Message identifiers (11-bit). */
#define MSG_ID_PEER_HB      0x080u
#define MSG_ID_ECU_HB       0x081u
#define MSG_ID_ECU_STATUS   0x100u
#define MSG_ID_CMD_SETPOINT 0x200u
#define MSG_ID_ECU_EVENT    0x300u

#define MSG_LEN_ECU_HB      8u
#define MSG_LEN_ECU_STATUS  64u
#define MSG_LEN_ECU_EVENT   16u

/* Fault bits carried in ECU_EVENT byte 2. */
#define FAULT_PEER_TIMEOUT          0x01u
#define FAULT_SETPOINT_IMPLAUSIBLE  0x02u
#define FAULT_BUSOFF_ESCALATED      0x04u

#define RT_TASK_COUNT 6u

/** Operating state of the ECU. */
typedef enum {
    ECU_NORMAL   = 0,
    ECU_LIMP     = 1,
    ECU_SAFE_OFF = 2
} ecu_state_t;

/** Everything carried in the 64-byte ECU_STATUS frame. */
typedef struct {
    ecu_state_t state;
    uint8_t  counter;          /**< Rolling counter, +1 per frame. */
    uint16_t output_pm;        /**< Output in per mille (0..1000). */
    uint16_t setpoint_pm;      /**< Last plausible setpoint in per mille. */
    uint8_t  tec;
    uint8_t  rec;
    uint8_t  busoff_count;
    uint8_t  dtc_confirmed;    /**< Number of confirmed DTCs. */
    uint16_t max_exec_us[RT_TASK_COUNT];
    uint16_t stack_hwm[RT_TASK_COUNT]; /**< Unused stack in words. */
} ecu_status_sig_t;

/** ECU_STATUS: ID 0x100, 64 bytes, FD + BRS. */
void sig_pack_ecu_status(const ecu_status_sig_t *status, can_frame_t *frame);

/** ECU_HB: ID 0x081, 8 bytes, FD without BRS. */
void sig_pack_ecu_hb(uint8_t counter, ecu_state_t state, can_frame_t *frame);

/** ECU_EVENT: ID 0x300, 16 bytes, FD + BRS. Sent on every state change. */
void sig_pack_ecu_event(ecu_state_t from, ecu_state_t to, uint8_t fault_bits, uint32_t timestamp_ms,
                        can_frame_t *frame);

/** PEER_HB: returns false if the frame is too short to hold the counter. */
bool sig_unpack_peer_hb(const can_frame_t *frame, uint8_t *counter);

/** CMD_SETPOINT: returns false if the frame is too short. The range is checked by the caller. */
bool sig_unpack_setpoint(const can_frame_t *frame, uint16_t *setpoint_pm);

#endif /* APP_SIGNALS_H */
