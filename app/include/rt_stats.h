/**
 * @file rt_stats.h
 * @brief Per-task execution-time statistics: peak and the true mean of the last 64 runs.
 */
#ifndef RT_STATS_H
#define RT_STATS_H

#include <stdint.h>

#define RT_STATS_TASKS   6u
#define RT_STATS_WINDOW  64u   /**< Samples in the running mean. */

typedef struct {
    uint32_t samples_us[RT_STATS_WINDOW];
    uint32_t sum_us;       /**< Sum of the samples currently in the window. */
    uint8_t  count;        /**< Samples in the window (up to RT_STATS_WINDOW). */
    uint8_t  next;         /**< Slot the next sample overwrites. */
    uint32_t max_us;
} rt_task_stats_t;

typedef struct {
    rt_task_stats_t tasks[RT_STATS_TASKS];
} rt_stats_t;

void rt_stats_init(rt_stats_t *stats);

/** Record one run of @p task that took @p exec_us microseconds. */
void rt_stats_record(rt_stats_t *stats, uint8_t task, uint32_t exec_us);

/** Peak since start or the last reset, saturated at 0xFFFF for the 16-bit CAN/UDS fields. */
uint16_t rt_stats_max_us(const rt_stats_t *stats, uint8_t task);

/** Mean of the last (up to) 64 runs; 0 before the first run. */
uint32_t rt_stats_avg_us(const rt_stats_t *stats, uint8_t task);

void rt_stats_reset_max(rt_stats_t *stats);

#endif /* RT_STATS_H */
