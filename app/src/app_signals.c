/**
 * @file app_signals.c
 * @brief Byte layout of the application messages. All multi-byte signals are little-endian.
 */
#include <string.h>

#include "app_signals.h"
#include "byte_order.h"

/* ECU_STATUS byte offsets */
#define STATUS_STATE          0u
#define STATUS_COUNTER        1u
#define STATUS_OUTPUT         2u
#define STATUS_SETPOINT       4u
#define STATUS_TEC            6u
#define STATUS_REC            7u
#define STATUS_BUSOFF_COUNT   8u
#define STATUS_DTC_CONFIRMED  9u
#define STATUS_TASK_STATS     10u /* RT_TASK_COUNT x {u16 max exec us, u16 stack hwm} */
#define TASK_STATS_SIZE       4u

/* ECU_EVENT byte offsets */
#define EVENT_FROM_STATE  0u
#define EVENT_TO_STATE    1u
#define EVENT_FAULT_BITS  2u
#define EVENT_TIMESTAMP   4u

/* Clear the frame and set its header; every unused byte ends up zero. */
static void start_frame(can_frame_t *frame, uint32_t id, uint8_t len, uint8_t flags)
{
    memset(frame, 0, sizeof *frame);
    frame->id = id;
    frame->len = len;
    frame->flags = flags;
}

void sig_pack_ecu_status(const ecu_status_sig_t *status, can_frame_t *frame)
{
    start_frame(frame, MSG_ID_ECU_STATUS, MSG_LEN_ECU_STATUS, CAN_FLAG_FD | CAN_FLAG_BRS);
    uint8_t *data = frame->data;

    data[STATUS_STATE] = (uint8_t)status->state;
    data[STATUS_COUNTER] = status->counter;
    put_u16_le(&data[STATUS_OUTPUT], status->output_pm);
    put_u16_le(&data[STATUS_SETPOINT], status->setpoint_pm);
    data[STATUS_TEC] = status->tec;
    data[STATUS_REC] = status->rec;
    data[STATUS_BUSOFF_COUNT] = status->busoff_count;
    data[STATUS_DTC_CONFIRMED] = status->dtc_confirmed;

    for (uint8_t task = 0; task < RT_TASK_COUNT; task++) {
        uint8_t *task_stats = &data[STATUS_TASK_STATS + task * TASK_STATS_SIZE];
        put_u16_le(&task_stats[0], status->max_exec_us[task]);
        put_u16_le(&task_stats[2], status->stack_hwm[task]);
    }
}

void sig_pack_ecu_hb(uint8_t counter, ecu_state_t state, can_frame_t *frame)
{
    start_frame(frame, MSG_ID_ECU_HB, MSG_LEN_ECU_HB, CAN_FLAG_FD);
    frame->data[0] = counter;
    frame->data[1] = (uint8_t)state;
}

void sig_pack_ecu_event(ecu_state_t from, ecu_state_t to, uint8_t fault_bits, uint32_t timestamp_ms,
                        can_frame_t *frame)
{
    start_frame(frame, MSG_ID_ECU_EVENT, MSG_LEN_ECU_EVENT, CAN_FLAG_FD | CAN_FLAG_BRS);
    frame->data[EVENT_FROM_STATE] = (uint8_t)from;
    frame->data[EVENT_TO_STATE] = (uint8_t)to;
    frame->data[EVENT_FAULT_BITS] = fault_bits;
    put_u32_le(&frame->data[EVENT_TIMESTAMP], timestamp_ms);
}

bool sig_unpack_peer_hb(const can_frame_t *frame, uint8_t *counter)
{
    if (frame->len < 1u) {
        return false;
    }
    *counter = frame->data[0];
    return true;
}

bool sig_unpack_setpoint(const can_frame_t *frame, uint16_t *setpoint_pm)
{
    if (frame->len < 2u) {
        return false;
    }
    *setpoint_pm = get_u16_le(&frame->data[0]);
    return true;
}
