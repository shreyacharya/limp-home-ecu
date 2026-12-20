# 03 — The bus, filters, cyclic and event messages

## Wiring on this board

```
 FDCAN1 (PH13/PI9) ── TCAN1042 U13 ── J7 ══ CAN_H/CAN_L ══ J8 ── TCAN1042 U15 ── FDCAN2 (PB13/PB12)
                      120 Ω on board                            120 Ω on board
```

- A CAN bus is a twisted pair with a **120 Ω resistor at each end**. Each transceiver
  here has its own, so wiring J7 to J8 makes a correctly terminated two-node bus.
  Measured between H and L with power off: about 60 Ω (two 120 Ω in parallel).
- **Recessive** (logic 1): H ≈ L ≈ 2.5 V. **Dominant** (logic 0): H ≈ 3.5 V, L ≈ 1.5 V.
  Dominant always wins, which is how arbitration works: the lowest ID wins without
  any frame being destroyed.
- A frame needs at least one other node to **acknowledge** it. Alone on the bus,
  a node keeps retransmitting and its error counter rises (note 05).

## Hardware filters

The ECU accepts exactly four IDs and rejects everything else in hardware, so the
CPU never sees foreign traffic:

| ID | Message | FIFO | Why separate |
|---|---|---|---|
| 0x080 | PEER_HB | 0 | control traffic: small, frequent, time-critical |
| 0x200 | CMD_SETPOINT | 0 | |
| 0x7DF / 0x7E0 | UDS requests | 1 | a burst of diagnostic frames cannot delay control frames |

## Cyclic vs. event

| ID | Message | When | Length |
|---|---|---|---|
| 0x081 | ECU_HB | every 100 ms (offset 0) | 8, classic |
| 0x100 | ECU_STATUS | every 20 ms (offset 5 ms) | 64, FD + BRS |
| 0x300 | ECU_EVENT | on every state change | 16, FD + BRS |

The offsets keep two cyclic frames from always being queued in the same tick
(`can_stack/src/can_sched.c`). Event frames go out in the next 10 ms tick.

## ECU_STATUS byte by byte (little-endian)

| Bytes | Field |
|---|---|
| 0 | state (0 NORMAL, 1 LIMP, 2 SAFE_OFF) |
| 1 | rolling counter |
| 2–3 | output ‰ |
| 4–5 | setpoint ‰ |
| 6, 7, 8 | TEC, REC, bus-off count |
| 9 | confirmed DTCs |
| 10–33 | per task (wdg, canrx, ctrl, com, diag, nvm): max exec µs (u16) and free stack words (u16) |

`tools/hil/protocol.py` decodes the same layout on the PC.
