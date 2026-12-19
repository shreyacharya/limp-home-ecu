/**
 * @file board.h
 * @brief Everything that depends on the custom STM32H753IIT6 board. Change only this file.
 *
 * Until the schematic is confirmed, every pin-dependent feature is switched off,
 * so the image never drives a pin it does not know about.
 */
#ifndef BOARD_H
#define BOARD_H

/* ---- Clock source ---------------------------------------------------------
 * HSI (64 MHz internal RC) works on any board. Once the crystal is known, set
 * BOARD_USE_HSE to 1 and HSE_VALUE to its frequency. */
#define BOARD_USE_HSE        0
#define HSE_VALUE            25000000UL   /* placeholder: not used while BOARD_USE_HSE is 0 */

/* ---- Pin-dependent features (0 = not wired up yet) ------------------------ */
#define BOARD_HAS_LOG_UART   0   /* debug UART: needs instance and TX/RX pins */
#define BOARD_HAS_LEDS       0   /* LIMP / SAFE_OFF LEDs and the output PWM */
#define BOARD_HAS_FDCAN      0   /* FDCAN instance, RX/TX pins, transceiver standby pin */

#endif /* BOARD_H */
