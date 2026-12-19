/**
 * @file bsp_internal.h
 * @brief Functions shared between BSP files only.
 */
#ifndef BSP_INTERNAL_H
#define BSP_INTERNAL_H

void bsp_clock_init(void);

/** Unrecoverable error: stop here (breakpoint when a debugger is attached). */
void bsp_fatal(void) __attribute__((noreturn));

#endif /* BSP_INTERNAL_H */
