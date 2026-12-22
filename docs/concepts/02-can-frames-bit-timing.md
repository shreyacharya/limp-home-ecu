# 02 — CAN frames, DLC and bit timing

## Classic vs. FD frame

```
classic: SOF | ID(11) RTR | IDE r0 DLC(4) | data 0..8      | CRC(15) | ACK | EOF
FD:      SOF | ID(11) RRS | IDE FDF res BRS ESI DLC(4) | data 0..64 | CRC(17/21) | ACK | EOF
                                   └───── nominal rate ─────┘└──── data rate (if BRS) ────┘└ nominal ┘
```

- **FDF** = this is an FD frame. **BRS** = switch to the fast data bit rate after this bit.
- **BRS applies only to the data phase.** Arbitration and ACK need every node to see
  the same bit at the same time across the whole bus, which limits them to the slow
  nominal rate. Once arbitration is won only one node transmits, so the payload can go faster.
- **ESI** = the sender is error-passive.

## DLC: the length code

| DLC | 0–8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 |
|---|---|---|---|---|---|---|---|---|
| bytes | 0–8 | 12 | 16 | 20 | 24 | 32 | 48 | 64 |

A 13-byte payload cannot be sent: the driver rounds it up to 16 and pads with `0xCC`
(`can_round_up_len`, experiment B of the loopback demo).

## Bit timing

A bit is cut into **time quanta** (tq) of the FDCAN kernel clock divided by the prescaler:

```
| SYNC (1 tq) | SEG1 (prop + phase1) | SEG2 (phase2) |
                                     ^ sample point = (1 + SEG1) / (1 + SEG1 + SEG2)
```

`can_timing_calc` gives, for an 80 MHz kernel clock and an 80 % sample point:

| Phase | Rate | Prescaler | tq/bit | SEG1 | SEG2 | SJW | Sample |
|---|---|---|---|---|---|---|---|
| nominal | 500 kbit/s | 1 | 160 | 127 | 32 | 32 | 80 % |
| data | 2 Mbit/s | 1 | 40 | 31 | 8 | 8 | 80 % |

- **SJW** (re-synchronisation jump width) is how far a node may stretch or shorten a
  bit to follow the transmitter's edges. A large SJW tolerates clock differences.
- **Transmitter delay compensation (TDC):** at 2 Mbit/s the round trip through the
  transceiver is a large part of a bit, so the transmitter checks its own bits at a
  delayed point: the measured delay plus an offset of 32 tq (= data SEG1 + 1).
  `can_timing_tdc_offset()` derives the offset from the data timing, so it follows the
  data bit rate (16 at 4 Mbit/s). The FDCAN only allows TDC with a data prescaler of 1
  or 2, so `can_timing_tdc_supported()` leaves it off when the prescaler is larger
  (from about 500 kbit/s data rate at an 80 MHz kernel clock).

## Register decode (experiment C prints these)

| Register | Fields (all stored as value − 1) | Expected |
|---|---|---|
| NBTP | NSJW[31:25]=31, NBRP[24:16]=0, NTSEG1[15:8]=126, NTSEG2[6:0]=31 | `0x3E007E1F` |
| DBTP | TDC[23]=1, DBRP[20:16]=0, DTSEG1[12:8]=30, DTSEG2[7:4]=7, DSJW[3:0]=7 | `0x00801E77` |
| TDCR | TDCO[14:8]=32 | `0x00002000` |
| CCCR | FDOE[8]=1, BRSE[9]=1 (FD with bit-rate switch), INIT[0]=0 once started; loopback adds TEST[7], MON[5] | bits 9 and 8 set, bit 0 clear |

The driver is `bsp/src/bsp_fdcan.c`; the timing maths is `can_stack/src/can_timing.c`
with `tests/test_can_timing.c`.
