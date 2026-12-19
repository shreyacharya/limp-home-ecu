/**
 * @file bsp_fdcan.h
 * @brief FDCAN driver for the two controllers of the board (ECU = FDCAN1, peer = FDCAN2).
 */
#ifndef BSP_FDCAN_H
#define BSP_FDCAN_H

#include <stdbool.h>
#include <stdint.h>

#include "can_timing.h"
#include "can_types.h"

#define BSP_FDCAN_KERNEL_HZ   80000000u   /* PLL1Q */
#define BSP_FDCAN_PADDING     0xCCu       /* fill byte when a length is rounded up to a DLC */
#define BSP_FDCAN_MAX_FILTERS 8u

/* Events passed to the event hook (from the interrupt). */
#define BSP_FDCAN_EV_RX0      0x1u
#define BSP_FDCAN_EV_RX1      0x2u
#define BSP_FDCAN_EV_BUSOFF   0x4u        /* bus-off state changed (entered or left) */
#define BSP_FDCAN_EV_TXDONE   0x8u

typedef enum {
    BSP_FDCAN_ECU = 0,    /* FDCAN1, transceiver U13, connector J7 */
    BSP_FDCAN_PEER,       /* FDCAN2, transceiver U15, connector J8 */
    BSP_FDCAN_PORT_COUNT
} bsp_fdcan_port_t;

typedef enum {
    BSP_FDCAN_NORMAL,
    BSP_FDCAN_INTERNAL_LOOPBACK,   /* TX fed back inside the chip; pins stay recessive */
    BSP_FDCAN_EXTERNAL_LOOPBACK    /* TX also driven on the bus */
} bsp_fdcan_mode_t;

/** Accept exactly one standard ID into Rx FIFO 0 or 1. */
typedef struct {
    uint32_t id;
    uint8_t  fifo;
} bsp_fdcan_filter_t;

/** Called from the interrupt (priority 6, may use FreeRTOS FromISR calls). */
typedef void (*bsp_fdcan_event_hook_t)(bsp_fdcan_port_t port, uint32_t events);

typedef struct {
    bsp_fdcan_mode_t          mode;
    can_timing_t              nominal;
    can_timing_t              data;
    const bsp_fdcan_filter_t *filters;
    uint8_t                   filter_count;
    bsp_fdcan_event_hook_t    event_hook;   /* may be NULL */
} bsp_fdcan_cfg_t;

/** Spec §4 bit timing (500 kbit/s and 2 Mbit/s at 80 %) for @p cfg. Returns false if impossible. */
bool bsp_fdcan_default_timing(bsp_fdcan_cfg_t *cfg);

/** Configure pins, bit timing, filters and interrupts, then start the controller. */
bool bsp_fdcan_init(bsp_fdcan_port_t port, const bsp_fdcan_cfg_t *cfg);

/** Queue one frame. Lengths between DLC steps are padded with 0xCC. False if the Tx FIFO is full. */
bool bsp_fdcan_send(bsp_fdcan_port_t port, const can_frame_t *frame);

/** can_send_fn adapter: @p ctx is the port, cast with BSP_FDCAN_CTX(). */
bool bsp_fdcan_send_ctx(const can_frame_t *frame, void *ctx);
#define BSP_FDCAN_CTX(port) ((void *)(uintptr_t)(port))

/** Take the oldest frame from Rx FIFO 0 or 1. False if it is empty. */
bool bsp_fdcan_read(bsp_fdcan_port_t port, uint8_t fifo, can_frame_t *frame);

void bsp_fdcan_get_status(bsp_fdcan_port_t port, can_bus_status_t *status);

/** Rejoin the bus after bus-off (clears CCCR.INIT; the hardware then waits 128 x 11 recessive bits). */
void bsp_fdcan_recover(bsp_fdcan_port_t port);

/** Log CCCR, NBTP, DBTP, TDCR, PSR, ECR and GFC. */
void bsp_fdcan_dump_regs(bsp_fdcan_port_t port);

#endif /* BSP_FDCAN_H */
