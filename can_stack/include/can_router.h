/**
 * @file can_router.h
 * @brief Dispatches received frames to the handler registered for their ID.
 */
#ifndef CAN_ROUTER_H
#define CAN_ROUTER_H

#include <stdbool.h>
#include <stdint.h>

#include "can_types.h"

#define CAN_ROUTER_MAX 8u

/** Called for every received frame whose ID matches the registration. */
typedef void (*can_rx_handler_t)(const can_frame_t *frame, uint32_t now_ms, void *ctx);

/** One registered ID and where its frames go. */
typedef struct {
    uint32_t         id;
    can_rx_handler_t handler;
    void            *ctx;
} can_route_t;

typedef struct {
    can_route_t routes[CAN_ROUTER_MAX];
    uint8_t     route_count;
    uint32_t    unrouted_count; /**< Frames received with no matching route. */
} can_router_t;

void can_router_init(can_router_t *router);

/** Register a handler for one ID. Returns false if the table is full or the ID is taken. */
bool can_router_register(can_router_t *router, uint32_t id, can_rx_handler_t handler, void *ctx);

/** Call the handler for @p frame. Returns false (and counts it) if no route matches. */
bool can_router_dispatch(can_router_t *router, const can_frame_t *frame, uint32_t now_ms);

#endif /* CAN_ROUTER_H */
