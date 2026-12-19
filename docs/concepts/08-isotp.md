# 08 — ISO-TP: messages longer than one frame

A UDS response can be hundreds of bytes, but one CAN-FD frame carries at most
64. ISO-TP (ISO 15765-2) cuts a message into frames and glues it back together.
The first byte of every frame (the **PCI**) says what kind of frame it is.

| Frame | First byte(s) | Meaning |
|---|---|---|
| Single Frame (SF) | `0L` (L = 1..7) | the whole message, classic size |
| SF, FD "escape" | `00 LL` (LL = 8..62) | the whole message in one 64-byte frame |
| First Frame (FF) | `1L LL` | 12-bit total length + first 62 bytes |
| Consecutive Frame (CF) | `2N` | the next 63 bytes; N = sequence number 1..15, 0, 1, ... |
| Flow Control (FC) | `3S BS ST` | receiver -> sender: S = 0 continue, 1 wait, 2 overflow |

## A 200-byte response (TX_DL = 64)

```
ECU  -> tester  FF   10 C8 <62 bytes>          "200 bytes coming"
tester -> ECU   FC   30 00 00                  "go on: no block limit, no gap"
ECU  -> tester  CF   21 <63 bytes>
ECU  -> tester  CF   22 <63 bytes>
ECU  -> tester  CF   23 <12 bytes + padding>   done: 62 + 63 + 63 + 12 = 200
```

- **Block size (BS):** after BS consecutive frames the sender stops and waits for
  another FC. It lets a slow receiver empty its buffer. 0 = no limit.
- **STmin:** minimum gap between consecutive frames (0..127 ms, or 100..900 µs).
- **Timeouts:** the sender gives up after 1000 ms without FC (N_Bs); the receiver
  gives up after 1000 ms without the next CF (N_Cr).
- **Sequence number:** a lost or repeated CF shows up as a wrong number, and the
  receiver drops the whole message rather than deliver corrupted data.
- **Padding:** unused bytes are filled with `0xCC`; frames under 8 bytes are padded to 8,
  longer ones to the next valid CAN-FD length (12, 16, 20, 24, 32, 48, 64).

## Why CAN-FD changes ISO-TP

With classic CAN a 62-byte message needs 1 FF + 8 CFs + 1 FC = 10 frames. With
CAN-FD it is a single escape SF. That is the main reason diagnostics over CAN-FD
are much faster than over classic CAN, together with the higher data bit rate.

The code lives in `can_stack/src/isotp.c`; `tests/test_isotp_rx.c` and
`tests/test_isotp_tx.c` show every case above as an executable example.
