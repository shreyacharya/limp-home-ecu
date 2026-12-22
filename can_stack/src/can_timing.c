/**
 * @file can_timing.c
 * @brief Bit-timing calculator.
 */
#include "can_timing.h"

const can_timing_limits_t CAN_LIMITS_NOMINAL = { .max_prescaler = 512u, .max_seg1 = 256u, .max_seg2 = 128u };
const can_timing_limits_t CAN_LIMITS_DATA    = { .max_prescaler = 32u,  .max_seg1 = 32u,  .max_seg2 = 16u };

#define PERMILLE 1000u

bool can_timing_calc(uint32_t clk_hz, uint32_t bitrate, uint16_t sample_permille,
                     const can_timing_limits_t *limits, can_timing_t *out)
{
    if (bitrate == 0u || sample_permille == 0u || sample_permille >= PERMILLE) {
        return false;
    }

    for (uint32_t prescaler = 1u; prescaler <= limits->max_prescaler; prescaler++) {
        uint32_t clocks_per_bit = prescaler * bitrate;
        if (clk_hz % clocks_per_bit != 0u) {
            continue; /* bit rate would not be exact */
        }

        uint32_t quanta_per_bit = clk_hz / clocks_per_bit;
        uint32_t quanta_to_sample = (quanta_per_bit * sample_permille + PERMILLE / 2u) / PERMILLE;
        if (quanta_to_sample < 2u || quanta_to_sample >= quanta_per_bit) {
            continue; /* need at least 1 tq in seg1 and 1 tq in seg2 */
        }

        uint32_t seg1 = quanta_to_sample - 1u; /* the sync quantum is not part of seg1 */
        uint32_t seg2 = quanta_per_bit - quanta_to_sample;
        if (seg1 > limits->max_seg1 || seg2 > limits->max_seg2) {
            continue;
        }

        out->prescaler = (uint16_t)prescaler;
        out->seg1 = (uint16_t)seg1;
        out->seg2 = (uint8_t)seg2;
        out->sjw = (uint8_t)seg2;
        return true;
    }
    return false;
}

uint16_t can_timing_tdc_offset(const can_timing_t *data)
{
    return (uint16_t)((1u + data->seg1) * data->prescaler);
}

bool can_timing_tdc_supported(const can_timing_t *data)
{
    return data->prescaler == 1u || data->prescaler == 2u;
}
