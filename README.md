# limp-home-ecu

A fail-safe STM32H7 CAN-FD ECU that falls back to a limp-home mode on faults, with persistent DTCs and a UDS
diagnostic server. It is a learning project, built stage by stage: each
stage adds one concept, with unit tests on the PC and an experiment on the
board.

> Work in progress: all code is written and host-tested; the bench steps (marked
> [HW] in each issue) are still to run. See the [issues](../../issues).

## Hardware

| Item | Part |
|---|---|
| Board | Fastbit pro board, STM32H753IIT6 (Cortex-M7, 400 MHz, 2 MB flash in two banks) |
| Debug + log | on-board STLINK-V3MODS: SWD for flashing, its virtual COM port carries the log (UART8, 115200 8N1) |
| CAN | two TCAN1042 transceivers, each with its own 120 Ω terminator: FDCAN1 on J7 (the ECU), FDCAN2 on J8 |
| LEDs | purple (PD4) = LIMP, green (PI4) = SAFE_OFF |
| Button | SW3 (PI8): fault injection for the on-board peer |
| Optional | a USB CAN-FD adapter on a Linux PC (SocketCAN) for the HIL suite |

## Wiring

```
Without a PC adapter (build with -DECU_ONBOARD_PEER=ON):

   J7 (FDCAN1, ECU) CAN_H ──────── CAN_H J8 (FDCAN2, on-board peer)
                    CAN_L ──────── CAN_L
                    GND   ──────── GND

With a PC adapter (default build):

   J7 (FDCAN1, ECU) CAN_H ──────── CAN_H  USB CAN-FD adapter ── Linux PC (can0)
                    CAN_L ──────── CAN_L  (its terminator ON: 120 Ω at each end)
                    GND   ──────── GND
```

With power off, the resistance between CAN_H and CAN_L must read about 60 Ω.

## Layout

| Folder | What lives there |
|---|---|
| `bsp/` | Board support: the only code that touches STM32 HAL registers |
| `can_stack/` | CAN frames, bit timing, routing, scheduling, bus-off handling, ISO-TP |
| `diag/` | DTCs, freeze frames, NVM storage, CRC32, UDS server |
| `app/` | Application: tasks, fail-safe state machine, supervision |
| `tests/` | Unity unit tests that run on the PC |
| `docs/concepts/` | One short learning note per stage |
| `external/` | Third-party code as git submodules |

Everything outside `bsp/` is plain C11 with no hardware or RTOS headers, so
it runs in the host test build.

## Build

Clone with the submodules:

```sh
git clone --recurse-submodules https://github.com/shreyacharya/limp-home-ecu.git
```

Host unit tests (needs gcc, CMake 3.22+ and Ninja):

```sh
cmake --preset host
cmake --build --preset host
ctest --preset host
```

Firmware (needs arm-none-eabi-gcc, e.g. from STM32CubeCLT):

```sh
cmake --preset fw
cmake --build --preset fw
```

Firmware variants (CMake options, all built by CI):

| Option | Effect |
|---|---|
| (none) | the ECU |
| `-DECU_ONBOARD_PEER=ON` | the ECU plus a simulated peer on FDCAN2; SW3 steps its heartbeat running → stopped → frozen, and every 10 s the peer logs the count, period, length and BRS flag of the ECU's cyclic frames (`peer: rx ...`) |
| `-DECU_LOOPBACK_DEMO=ON` | only the FDCAN1 internal-loopback experiments (no wiring needed) |

```sh
cmake -S . -B build/fw-peer --preset fw -DECU_ONBOARD_PEER=ON
cmake --build build/fw-peer
```

## Flash and watch the log

```sh
STM32_Programmer_CLI -c port=SWD -w build/fw/firmware/limp-home-ecu.elf -v -rst
```

Open the STLINK's COM port at 115200 baud. A healthy boot prints the reset reason,
the NVM copies found, `boot: tasks running`, and a `stats:` line per task every 10 s.

## HIL tests (Linux PC with SocketCAN)

```sh
sudo ip link set can0 type can bitrate 500000 dbitrate 2000000 fd on && sudo ip link set can0 up
pip install -r tools/hil/requirements.txt
pytest tools/hil -v --channel can0               # automatic scenarios
pytest tools/hil -v -m manual --manual           # bus-off short and 10-minute soak
python tools/hil/inject.py uds 22 F1 90          # one UDS request by hand
```

`pytest tools/hil/test_protocol.py` needs no hardware and runs in CI.

## Stage map

| Stage | What you learn | Note |
|---|---|---|
| 0 | host vs. cross build, unit tests, CRC | [00](docs/concepts/00-build-and-test.md) |
| 1 | boot, clocks, RTOS tick | [01](docs/concepts/01-boot-clocks-rtos.md) |
| 2 | frames, DLC, bit timing, FDCAN registers | [02](docs/concepts/02-can-frames-bit-timing.md) |
| 3 | wiring, termination, filters, cyclic vs. event | [03](docs/concepts/03-bus-messaging.md) |
| 4 | heartbeats, fail-safe, hysteresis | [04](docs/concepts/04-supervision-failsafe.md) |
| 5 | error counters, bus-off | [05](docs/concepts/05-errors-busoff.md) |
| 6–7 | DTCs, freeze frames, flash, power loss | [07](docs/concepts/07-flash-nvm.md) |
| 8 | ISO-TP | [08](docs/concepts/08-isotp.md) |
| 9 | UDS | [09](docs/concepts/09-uds.md) |
| 10 | watchdog | [10](docs/concepts/10-watchdog.md) |

## Limitations (by design)

No AUTOSAR, no MISRA compliance claim, no security access (0x27), no flashing over
UDS (0x34/0x36), no DTC aging, one ECU CAN channel (FDCAN2 is only a bench peer), no OTA.

## Coding style

- `snake_case` for functions, variables, types and files; `UPPER_CASE` for macros and constants.
- Module state lives in a `typedef struct { ... } <module>_t;`, passed by pointer as the first parameter.
- Public functions are prefixed with their module name (`crc32_`, `can_`, `dtc_`, ...).
- Time is passed in as `uint32_t now_ms` and compared wrap-safe: `(int32_t)(now_ms - start_ms) >= timeout_ms`.
- No dynamic memory allocation.
