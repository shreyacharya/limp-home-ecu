/**
 * @file board.h
 * @brief Fastbit pro board (STM32H753IIT6), from Fastbit-pro-board.pdf. Change only this file.
 *
 * CAN: two TCAN1042 transceivers, both STB pins tied low (always active), each with
 * its own 120 ohm termination. Wiring J7 to J8 gives a two-node bus on one board.
 */
#ifndef BOARD_H
#define BOARD_H

/* ---- Clock: Y1, 25 MHz crystal on PH0/PH1 ---------------------------------- */
#define BOARD_USE_HSE        1
#define HSE_VALUE            25000000UL

/* ---- Debug log: STLINK-V3MODS virtual COM port = UART8 (115200 8N1) -------- */
#define BOARD_HAS_LOG_UART   1
#define BOARD_LOG_UART       UART8
#define BOARD_LOG_BAUD       115200u
#define BOARD_LOG_AF         GPIO_AF8_UART8
#define BOARD_LOG_TX_PORT    GPIOE
#define BOARD_LOG_TX_PIN     GPIO_PIN_1
#define BOARD_LOG_RX_PORT    GPIOE
#define BOARD_LOG_RX_PIN     GPIO_PIN_0

/* ---- LEDs: active high (330 ohm to GND) ----------------------------------- */
#define BOARD_HAS_LEDS       1
#define BOARD_LED_LIMP_PORT  GPIOD          /* USER_LED1, purple, D5 */
#define BOARD_LED_LIMP_PIN   GPIO_PIN_4
#define BOARD_LED_SAFE_PORT  GPIOI          /* USER_LED2, green, D4 */
#define BOARD_LED_SAFE_PIN   GPIO_PIN_4

/* User button SW3: to +3.3 V, R97 10k pull-down, C71 100 nF (debounced, active-high). */
#define BOARD_BUTTON_PORT    GPIOI
#define BOARD_BUTTON_PIN     GPIO_PIN_8

/* ---- CAN: FDCAN1 = ECU node (U13, connector J7) --------------------------- */
#define BOARD_HAS_FDCAN      1
#define BOARD_CAN_ECU        FDCAN1
#define BOARD_CAN_ECU_AF     GPIO_AF9_FDCAN1
#define BOARD_CAN_ECU_TX_PORT GPIOH
#define BOARD_CAN_ECU_TX_PIN  GPIO_PIN_13
#define BOARD_CAN_ECU_RX_PORT GPIOI
#define BOARD_CAN_ECU_RX_PIN  GPIO_PIN_9

/* ---- CAN: FDCAN2 = on-board peer node (U15, connector J8) -----------------
 * PB12/PB13 are also ULPI DATA5/DATA6 of the USB3320 PHY (R53/R54, 0 ohm):
 * remove those resistors if the PHY fights the CAN pins. */
#define BOARD_CAN_PEER        FDCAN2
#define BOARD_CAN_PEER_AF     GPIO_AF9_FDCAN2
#define BOARD_CAN_PEER_TX_PORT GPIOB
#define BOARD_CAN_PEER_TX_PIN  GPIO_PIN_13
#define BOARD_CAN_PEER_RX_PORT GPIOB
#define BOARD_CAN_PEER_RX_PIN  GPIO_PIN_12

#endif /* BOARD_H */
