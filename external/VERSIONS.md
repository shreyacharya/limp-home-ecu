# Vendored dependencies

| Submodule | Tag | Why this version |
|---|---|---|
| `FreeRTOS-Kernel` | V11.1.0 | pinned by the plan |
| `stm32h7xx_hal_driver` | v1.11.5 | the HAL shipped in STM32CubeH7 v1.12.1 |
| `cmsis_device_h7` | v1.10.6 | the device files shipped in STM32CubeH7 v1.12.1 |
| `cmsis_core` | v5.6.0_cm7 | CMSIS Core(M) 5.3, as shipped in STM32CubeH7 v1.12.1 |
| `unity` | v2.6.0 | host unit tests |

The firmware builds these straight from the submodules (no copies) in the `vendor`
library, with warnings off: third-party code is not ours to fix. Our own code keeps
`-Wall -Wextra -Werror`.
