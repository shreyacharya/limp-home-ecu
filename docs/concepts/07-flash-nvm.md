# 07 — DTCs in flash that survive a power cut

## The problem

Flash is erased in whole sectors (128 KB here, about 2 s) and written in 32-byte
"flash words". A power cut during the erase or the write leaves a sector that is
half old, half erased, or holds a torn word. A naïve "erase, then write" loses
everything at exactly the wrong moment.

## Two copies, never both at risk

```
bank 2, sector 6 = copy A      bank 2, sector 7 = copy B
[header word: magic, seq, payload length, payload CRC32, header CRC32] [payload: DTC status + freeze frames]
```

- Each save goes to the copy that is **not** the newest, with sequence number + 1.
- At boot both copies are checked (magic, header CRC, length, payload CRC32) and the
  valid one with the highest sequence number wins.
- A cut at any point damages at most the copy being written; the other still holds
  the previous save.
- If both are unreadable but one was not blank, DTC `9A0146` (NVM invalid) is confirmed
  so the loss is visible in `19 02`.

The header word is programmed **last**, so a copy only becomes valid once its whole
payload is in flash. `test_exhaustive_power_cut` in `tests/test_nvm_store.c` cuts power
at every erase and program operation of a save and checks that boot always finds
either the old or the new data, never a mix.

## Why bank 2

The code runs from bank 1. Erasing a sector in the same bank would stall
instruction fetches for up to 2 s, starving every task. Bank 2 erases while bank 1
keeps running; the Nvm task sleeps on the flash interrupt and checks in with the
watchdog every 100 ms meanwhile.

## The open risk

A torn flash word can raise a double ECC error when read. The driver reports it via
`FLASH_SR2`, but the read may also cause a bus fault; the Task 17 power-cut
experiment shows which happens on this chip.
