# 10 — Task-alive watchdog

The IWDG is a hardware counter on its own 32 kHz oscillator. If software does not
reload ("feed") it within 500 ms, it resets the chip; nothing in software can stop it.

## Why not feed it from one task

A single feeding task proves only that *that* task runs. The others may be stuck
in a loop or blocked forever while the watchdog stays happy.

## Check-in bits

```
CanRx ─┐
Ctrl  ─┤ each sets its bit         Wdg task, every 100 ms:
Com   ─┼──────────────────>  alive    all 5 bits set?  yes -> feed, clear bits
Diag  ─┤                              no -> stop feeding for good, remember the
Nvm   ─┘                                    missing bits in .noinit RAM
```

- Bits: CanRx 0x01, Ctrl 0x02, Com 0x04, Diag 0x08, Nvm 0x10.
- After the reset, `RCC_RSR` says IWDG, and the `.noinit` record says who was missing:
  `reset: IWDG missing=0x04` and DID `0x0104` = `01 04` means the Com task hung.
- During a 2 s flash erase the Nvm task is asleep, so the flash driver calls a wait
  hook every 100 ms that checks in for it.
- The IWDG is frozen while a debugger halts the core, so breakpoints do not reset it.

The logic is `app/src/wdg_supervisor.c` (host-tested); the hardware part is
`bsp/src/bsp_system.c`.
