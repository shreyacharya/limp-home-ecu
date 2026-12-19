# 09 — UDS: talking to the ECU's diagnostics

UDS (ISO 14229-1) is the question-and-answer language a workshop tester uses with an ECU.
ISO-TP carries the bytes; UDS gives them meaning.

```
request   : SID  params...            22 F1 90          "read DID F190 (VIN)"
positive  : SID+0x40  params...       62 F1 90 43 41 4E ...
negative  : 7F  SID  NRC              7F 22 31          "request out of range"
```

## Services in this ECU

| SID | Name | Example | Answer |
|---|---|---|---|
| 0x10 | Session control | `10 03` | `50 03 00 32 01 F4` (P2 = 50 ms, P2* = 5000 ms) |
| 0x11 | ECU reset | `11 01` (extended session only) | `51 01`, then the ECU resets |
| 0x14 | Clear DTCs | `14 FF FF FF` | `7F 14 78` (wait...), later `54` |
| 0x19 | Read DTC info | `19 02 0D` | `59 02 0D C1 00 00 0D` |
| 0x22 | Read data | `22 01 00` | `62 01 00 01` (state = LIMP) |
| 0x3E | Tester present | `3E 80` | nothing (positive answer suppressed) |

## Ideas worth understanding

- **Sessions.** Dangerous services (reset) need the *extended* session. The session
  falls back to *default* if the tester is silent for 5 s (S3 timer); `3E 80` every
  2 s keeps it open without generating traffic.
- **Suppress positive response.** Setting bit 7 of the sub-function (`10 83`, `3E 80`)
  means "do it, but only answer if something went wrong".
- **Functional addressing.** A request to 0x7DF goes to every ECU. Unsupported-service
  style errors (0x11, 0x12, 0x31, 0x7E, 0x7F) are not answered then, otherwise every
  ECU without that service would flood the bus.
- **0x78 responsePending.** Clearing DTCs erases flash (up to ~2 s). The ECU answers
  `7F 14 78` immediately ("still working"), repeats it every 4 s, and sends `54` when done.
- **DTC status byte.** bit 0 testFailed (failing right now), bit 2 pending, bit 3
  confirmed. `0x0D` = failing now and confirmed; `0x0C` = confirmed earlier, healed now.
- **Freeze frame.** `19 04 C1 00 00 01` returns the snapshot taken when U0100 was
  confirmed: time, ECU state, setpoint, output, error counters.

## NRCs used

| NRC | Meaning |
|---|---|
| 0x11 | service not supported |
| 0x12 | sub-function not supported |
| 0x13 | wrong message length or format |
| 0x14 | response too long |
| 0x22 | conditions not correct (e.g. a clear already running) |
| 0x31 | request out of range (unknown DID, DTC or group) |
| 0x78 | response pending |
| 0x7F | service not supported in the active session |

The tests in `tests/test_uds_*.c` are a complete list of request/response examples.
