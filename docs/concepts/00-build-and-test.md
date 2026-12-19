# 00 — Build and test

## Two builds from one source tree

| | Host build (`host` preset) | Firmware build (`fw` preset) |
|---|---|---|
| Compiler | native `gcc` (MinGW on Windows, gcc on Linux CI) | `arm-none-eabi-gcc` (cross compiler) |
| Output | one `.exe` per test file, run on the PC | one `.elf` image, flashed to the STM32H753 |
| Code included | portable layers only (`can_stack/`, `diag/`, `app/` logic) | everything, including `bsp/` and FreeRTOS |

A **cross compiler** runs on one machine (the PC) but produces code for
another (the Cortex-M7). That is why the firmware cannot run on the PC, and
why the project keeps hardware access inside `bsp/`: everything else can be
compiled by the normal PC compiler and tested in milliseconds.

## What a unit test proves

A test calls one function with known inputs and checks the exact output.
Each test is written *before* the code and watched failing first. A test
that never failed may not test anything at all.

## CRC32: why the check value matters

A CRC treats the data as one huge binary number and divides it by a fixed
polynomial. The remainder is the CRC. Changing any single bit changes the
remainder, so a stored CRC detects corrupted bytes.

There are many CRC-32 variants (different polynomial, bit order, start
value, final XOR). Every published variant has a **check value**: the CRC of
the ASCII text `123456789`. For IEEE 802.3 (used by Ethernet, zip and here)
it is `0xCBF43926`. If our implementation produces that value, it matches the
standard exactly, and data written by one tool can be verified by another.

CAN frames carry their own CRC too (15 bits for classic CAN, 17 or 21 bits
for CAN-FD), computed by the FDCAN hardware. Our CRC32 protects data at rest
in flash, which no hardware does for us.
