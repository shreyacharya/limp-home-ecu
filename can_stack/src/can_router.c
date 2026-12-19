/**
 * @file can_router.c
 * @brief Linear-search frame router (the table holds at most 8 IDs).
 */
#include <string.h>

#include "can_router.h"

static can_route_t *find_route(can_router_t *router, uint32_t id)
{
    for (uint8_t i = 0; i < router->route_count; i++) {
        if (router->routes[i].id == id) {
            return &router->routes[i];
        }
    }
    return NULL;
}

void can_router_init(can_router_t *router)
{
    memset(router, 0, sizeof *router);
}

bool can_router_register(can_router_t *router, uint32_t id, can_rx_handler_t handler, void *ctx)
{
    if (router->route_count >= CAN_ROUTER_MAX || find_route(router, id) != NULL) {
        return false;
    }
    can_route_t *route = &router->routes[router->route_count];
    route->id = id;
    route->handler = handler;
    route->ctx = ctx;
    router->route_count++;
    return true;
}

bool can_router_dispatch(can_router_t *router, const can_frame_t *frame, uint32_t now_ms)
{
    can_route_t *route = find_route(router, frame->id);
    if (route == NULL) {
        router->unrouted_count++;
        return false;
    }
    route->handler(frame, now_ms, route->ctx);
    return true;
}
