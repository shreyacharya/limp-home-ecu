# 01 — Boot, clocks and the RTOS tick

From reset to the first task, in the order the code runs:

1. **Reset handler** (`startup_stm32h753xx.s`): copies `.data` from flash to RAM_D1,
   zeroes `.bss`, calls `SystemInit()` and then `main()`. The `.noinit` section is
   neither copied nor cleared, which is how the watchdog record survives a reset.
2. **`bsp_init()`**: enables the instruction cache, `HAL_Init()`, then the clock tree.
3. **Clock tree** (`bsp/src/bsp_clock.c`). The board's crystal is 25 MHz:

```
HSE 25 MHz ──/M=5──> 5 MHz ──xN=160──> VCO 800 MHz ─┬─/P=2──> SYSCLK 400 MHz ─/2─> AHB 200 MHz ─/2─> APBx 100 MHz
                                                     └─/Q=10─> PLL1Q 80 MHz ──> FDCAN kernel clock
```

   - The PLL input must be 4–8 MHz for `RCC_PLL1VCIRANGE_2`, so M = 5 gives 5 MHz.
   - **80 MHz for FDCAN** is chosen so both bit rates divide it exactly:
     80 MHz / 500 kbit/s = 160 time quanta, 80 MHz / 2 Mbit/s = 40 (see note 02).
   - Flash needs 2 wait states at 200 MHz AXI and VOS1.
4. **Reset reason** (`bsp_system_init`): reads `RCC_RSR` once, then clears it. The IWDG
   flag is checked before the pin flag, because the NRST pin also pulses on every reset.
5. **`tasks_start()`** creates the Nvm and Stats tasks and starts the scheduler.

## Two timebases

| Timer | Owner | Why |
|---|---|---|
| SysTick, 1 kHz | FreeRTOS | `vTaskDelayUntil`, timeouts, `bsp_millis()` |
| TIM6, 1 kHz | HAL (`HAL_GetTick`) | HAL timeouts must keep working inside drivers and before the scheduler |

SysTick only ticks once the scheduler has started, but the HAL needs a working
`HAL_GetTick()` before that (clock set-up, UART init) and inside drivers afterwards.

## Interrupt priorities (4 bits, 0 = most urgent)

| Priority | Who | Rule |
|---|---|---|
| 0–4 | nothing yet | above `configMAX_SYSCALL_INTERRUPT_PRIORITY`: never masked, may not call FreeRTOS |
| 6 | FDCAN1/2 | may call `...FromISR()` |
| 7 | flash | erase-done interrupt |
| 15 | TIM6, SysTick, PendSV | lowest: the kernel itself |

Experiment (Task 2): the boot log prints `SYSCLK=400000000`, and the purple LED blinks at 0.5 Hz.
