# 05 — Error counters and bus-off

Every CAN node keeps two counters:

| Counter | Goes up | Goes down |
|---|---|---|
| TEC (transmit) | +8 for each error while transmitting | −1 for each successful frame |
| REC (receive) | +1 (or +8) for each error while receiving | −1 for each good frame |

| State | When | Behaviour |
|---|---|---|
| error-active | TEC and REC < 128 | sends dominant error flags |
| error-passive | either ≥ 128 | sends recessive error flags only, waits longer between frames |
| **bus-off** | TEC ≥ 256 | stops transmitting completely |

The point: a node with a broken transceiver drives itself off the bus instead of
destroying everyone else's frames.

## Getting back on

The controller rejoins only after software clears `CCCR.INIT` and the bus has then
been idle for 128 × 11 recessive bits (2.8 ms at 500 kbit/s). This ECU waits first:

- **100 ms** after a bus-off, normally;
- **1000 ms** once there were 3 bus-offs within 60 s, and the state machine goes to
  SAFE_OFF ("escalated"). It clears after 60 s without a bus-off.

Each bus-off reports DTC `C07388` (bus off) as failing; 1 s of error-active
operation reports it as passing.

## Experiment (Task 14)

Short CAN_H to CAN_L for about 1 s while the ECU transmits:
TEC climbs by 8 per frame → error-passive at 128 → `can: BUS-OFF tec=248+` in the log.
Remove the short: `can: recovered` about 100 ms later. Three shorts within a minute:
SAFE_OFF and a 1 s back-off. The logic is `can_stack/src/busoff_mgr.c`.
