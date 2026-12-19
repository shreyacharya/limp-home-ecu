# stm32-canfd-uds-ecu

A fail-safe STM32H7 CAN-FD ECU with limp mode, persistent DTCs and a UDS
diagnostic server. It is a learning project, built stage by stage: each
stage adds one concept, with unit tests on the PC and an experiment on the
board.

> Work in progress. See the [issues](../../issues) and milestones for the stage map.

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
git clone --recurse-submodules https://github.com/shreyacharya/stm32-canfd-uds-ecu.git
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

## Coding style

- `snake_case` for functions, variables, types and files; `UPPER_CASE` for macros and constants.
- Module state lives in a `typedef struct { ... } <module>_t;`, passed by pointer as the first parameter.
- Public functions are prefixed with their module name (`crc32_`, `can_`, `dtc_`, ...).
- Time is passed in as `uint32_t now_ms` and compared wrap-safe: `(int32_t)(now_ms - start_ms) >= timeout_ms`.
- No dynamic memory allocation.
