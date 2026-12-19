/**
 * @file rt_stats.c
 * @brief Peak and windowed mean of task execution times.
 */
#include <string.h>

#include "rt_stats.h"

void rt_stats_init(rt_stats_t *stats)
{
    memset(stats, 0, sizeof *stats);
}

void rt_stats_record(rt_stats_t *stats, uint8_t task, uint32_t exec_us)
{
    if (task >= RT_STATS_TASKS) {
        return;
    }
    rt_task_stats_t *t = &stats->tasks[task];

    /* Running sum over a ring buffer: drop the oldest sample once the window is full. */
    if (t->count == RT_STATS_WINDOW) {
        t->sum_us -= t->samples_us[t->next];
    } else {
        t->count++;
    }
    t->samples_us[t->next] = exec_us;
    t->sum_us += exec_us;
    t->next = (uint8_t)((t->next + 1u) % RT_STATS_WINDOW);

    if (exec_us > t->max_us) {
        t->max_us = exec_us;
    }
}

uint16_t rt_stats_max_us(const rt_stats_t *stats, uint8_t task)
{
    if (task >= RT_STATS_TASKS) {
        return 0u;
    }
    uint32_t max_us = stats->tasks[task].max_us;
    return (max_us > UINT16_MAX) ? (uint16_t)UINT16_MAX : (uint16_t)max_us;
}

uint32_t rt_stats_avg_us(const rt_stats_t *stats, uint8_t task)
{
    if (task >= RT_STATS_TASKS || stats->tasks[task].count == 0u) {
        return 0u;
    }
    return stats->tasks[task].sum_us / stats->tasks[task].count;
}

void rt_stats_reset_max(rt_stats_t *stats)
{
    for (uint8_t task = 0; task < RT_STATS_TASKS; task++) {
        stats->tasks[task].max_us = 0u;
    }
}
