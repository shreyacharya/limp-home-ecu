# NVM recovery after real power cuts

Bench record for issue #17: 10 real power cuts, each taken while the ECU was saving
its DTCs to flash, and what the next boot found.

## Setup

- One board, on-board peer build (`-DECU_ONBOARD_PEER=ON`), J7 linked to J8.
- Before the cuts, DTCs `C10000` (peer timeout) and `C07388` (bus-off) were confirmed.
- To keep the flash busy, the PC re-armed the DTC table's `dirty` flag over SWD
  about once a second. Each save then erased one 128 KB sector (930–970 ms in the log),
  so the flash was erasing most of the time and a random cut usually landed in a save.
  This is a bench trick only; the firmware is unchanged.
- Power was cut by removing every supply to the board for about 3 s.
- The boot report (`ecu.store.boot_report`, the same values the `nvm:` boot line prints)
  and the DTC table were read over SWD a few hundred ms after each boot, because the
  ST-Link serial port comes back too late to see the boot line.

Copy states: 0 = OK, 1 = EMPTY (header word erased), 2 = BAD_HDR (wrong magic,
header CRC or length), 3 = BAD_CRC (payload CRC wrong), 4 = READ_ERR (flash ECC error).

## Results

| Cut | Copy A (state, seq) | Copy B (state, seq) | Booted from | Peer-timeout DTC | Bus-off DTC |
|----:|---------------------|---------------------|-------------|------------------|-------------|
|  1  | 0 OK, 367           | 1 EMPTY             | A           | 0x0C             | 0x0C        |
|  2  | 0 OK, 457           | 2 BAD_HDR           | A           | 0x0C             | 0x0C        |
|  3  | 0 OK, 473           | 1 EMPTY             | A           | 0x0C             | 0x0C        |
|  4  | 1 EMPTY             | 0 OK, 502           | B           | 0x0C             | 0x0C        |
|  5  | 0 OK, 519           | 1 EMPTY             | A           | 0x0C             | 0x0C        |
|  6  | 0 OK, 535           | 0 OK, 534           | A (newer)   | 0x0C             | 0x0C        |
|  7  | 1 EMPTY             | 0 OK, 552           | B           | 0x0C             | 0x0C        |
|  8  | 1 EMPTY             | 0 OK, 566           | B           | 0x0C             | 0x0C        |
|  9  | 0 OK, 583           | 2 BAD_HDR           | A           | 0x0C             | 0x0C        |
| 10  | 1 EMPTY             | 0 OK, 602           | B           | 0x0C             | 0x0C        |

DTC status 0x0C = pendingDTC + confirmedDTC (testFailed is not stored).

## What this shows

- 9 of the 10 cuts hit a save: the copy being written came back EMPTY (cut during the
  erase, before the header) or BAD_HDR (sector left part-erased). Cut 6 fell between
  two saves, so both copies were valid and the newer one won.
- Every boot loaded the other copy, which held the previous save. Both DTCs stayed
  confirmed through all 10 cuts, and `C9A0146` (NVM invalid) was never raised again.
- No boot hung or reset again, and the ECU kept saving after every cut.

## Torn-word ECC: not provoked

No cut produced state 4 (READ_ERR). Programming the 3 payload words and the header
takes microseconds, against about 940 ms of erase, so a hand-timed cut almost never
lands inside a word write. A part-erased sector was read 2 times (BAD_HDR) without an
ECC error or a bus fault. Whether a truly torn word gives a double ECC error, a bus
fault, or garbage on this chip is still open (see `docs/concepts/07-flash-nvm.md`).
