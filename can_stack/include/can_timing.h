/**
 * @file can_timing.h
 * @brief Bit-timing calculator for the CAN-FD nominal and data phases.
 *
 * One bit = 1 sync quantum + seg1 + seg2 time quanta (tq). The bit is sampled
 * at the end of seg1, so sample point = (1 + seg1) / (1 + seg1 + seg2).
 */
#ifndef CAN_TIMING_H
#define CAN_TIMING_H

#include <stdbool.h>
#include <stdint.h>

/** Bit timing in time quanta. seg1 = propagation segment + phase segment 1. */
typedef struct {
    uint16_t prescaler;  /**< Kernel clock divider: tq = prescaler / clk_hz. */
    uint16_t seg1;       /**< Time quanta before the sample point (excluding sync). */
    uint8_t  seg2;       /**< Time quanta after the sample point. */
    uint8_t  sjw;        /**< Synchronisation jump width. */
} can_timing_t;

/** Register limits of one bit-timing phase. */
typedef struct {
    uint16_t max_prescaler;
    uint16_t max_seg1;
    uint8_t  max_seg2;
} can_timing_limits_t;

extern const can_timing_limits_t CAN_LIMITS_NOMINAL; /**< FDCAN NBTP: {512, 256, 128}. */
extern const can_timing_limits_t CAN_LIMITS_DATA;    /**< FDCAN DBTP: {32, 32, 16}. */

/**
 * @brief Find the smallest prescaler that gives an exact bit rate.
 * @param clk_hz          CAN kernel clock in Hz.
 * @param bitrate         Wanted bit rate in bit/s.
 * @param sample_permille Wanted sample point in 1/1000 of the bit (800 = 80 %).
 * @param limits          Register limits of the phase.
 * @param out             Result; untouched when false is returned.
 * @return false if no prescaler gives a whole number of tq within the limits.
 */
bool can_timing_calc(uint32_t clk_hz, uint32_t bitrate, uint16_t sample_permille,
                     const can_timing_limits_t *limits, can_timing_t *out);

/**
 * @brief Transmitter delay compensation offset (TDCO) for a data-phase timing.
 *
 * The secondary sample point sits at the measured TX-to-RX loop delay plus this
 * offset. Using the data sample point keeps it at the same place in the bit as
 * the normal sample point, whatever the data bit rate.
 *
 * @param data Data-phase timing.
 * @return (1 + seg1) * prescaler, in kernel clock periods (mtq).
 */
uint16_t can_timing_tdc_offset(const can_timing_t *data);

/**
 * @brief Whether transmitter delay compensation may be used with this timing.
 * @param data Data-phase timing.
 * @return true only for a data prescaler of 1 or 2 (FDCAN restriction).
 */
bool can_timing_tdc_supported(const can_timing_t *data);

#endif /* CAN_TIMING_H */
