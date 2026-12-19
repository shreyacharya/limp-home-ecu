/**
 * @file app_ctrl.h
 * @brief Control step: heartbeat and setpoint supervision, bus-off recovery,
 *        fail-safe state machine, output and DTC monitors (spec §6, §7, §10).
 *
 * Pure logic: all hardware access goes through the ctrl_io_t callbacks, so the
 * module runs unchanged in the host tests and in the Ctrl task (every 10 ms).
 * The caller holds the DTC mutex around app_ctrl_step().
 */
#ifndef APP_CTRL_H
#define APP_CTRL_H

#include <stdbool.h>
#include <stdint.h>

#include "app_signals.h"
#include "busoff_mgr.h"
#include "dtc.h"
#include "fsm.h"
#include "hb_monitor.h"

#define CTRL_PERIOD_MS          10u
#define CTRL_SETPOINT_MAX_PM    1000u  /**< Larger setpoints are implausible. */
#define CTRL_BUSOFF_HEALED_MS   1000u  /**< Error-active time that reports DTC_BUS_OFF as passed. */

/** One state change, as logged and sent in ECU_EVENT. */
typedef struct {
    ecu_state_t from;
    ecu_state_t to;
    uint8_t     fault_bits;   /**< FAULT_* bits active at the change. */
    uint32_t    time_ms;
} ctrl_transition_t;

/** Hardware and system hooks. Every callback is required. */
typedef struct {
    void (*set_output)(uint16_t output_pm, void *ctx);                    /**< PWM duty */
    void (*state_changed)(const ctrl_transition_t *change, void *ctx);    /**< LEDs, log, ECU_EVENT */
    void (*start_busoff_recovery)(void *ctx);                             /**< rejoin the bus */
    void (*request_nvm_save)(void *ctx);                                  /**< DTC data changed */
    void *ctx;
} ctrl_io_t;

/** CAN controller state, sampled once per step. */
typedef struct {
    bool    bus_off;
    bool    error_passive;
    uint8_t tec;
    uint8_t rec;
} ctrl_bus_t;

typedef struct {
    ctrl_io_t     io;
    dtc_mgr_t    *dtcs;
    hb_monitor_t  heartbeat;
    fsm_t         fsm;
    busoff_mgr_t  busoff;
    ctrl_bus_t    bus;                    /**< Last sampled controller state. */
    uint16_t      setpoint_pm;            /**< Last plausible setpoint. */
    bool          setpoint_implausible;   /**< The last received setpoint was > 1000. */
    uint16_t      output_pm;
    bool          error_active;           /**< Bus neither off nor error-passive since error_active_since_ms. */
    uint32_t      error_active_since_ms;
} app_ctrl_t;

void app_ctrl_init(app_ctrl_t *ctrl, const ctrl_io_t *io, dtc_mgr_t *dtcs, uint32_t now_ms);

void app_ctrl_on_peer_hb(app_ctrl_t *ctrl, uint8_t counter, uint32_t now_ms);

/** A received CMD_SETPOINT. Values above 1000 are flagged implausible and not used. */
void app_ctrl_on_setpoint(app_ctrl_t *ctrl, uint16_t setpoint_pm, uint32_t now_ms);

/** Run one control step (every CTRL_PERIOD_MS). */
void app_ctrl_step(app_ctrl_t *ctrl, const ctrl_bus_t *bus, uint32_t now_ms);

/** Fill the fields of ECU_STATUS this module owns (not counter, max_exec_us or stack_hwm). */
void app_ctrl_get_status(const app_ctrl_t *ctrl, ecu_status_sig_t *out);

/** Snapshot of the current conditions, stored when a DTC is confirmed. */
void app_ctrl_get_freeze(const app_ctrl_t *ctrl, uint32_t now_ms, freeze_frame_t *out);

#endif /* APP_CTRL_H */
