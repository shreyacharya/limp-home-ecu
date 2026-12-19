/**
 * @file crc32.h
 * @brief CRC-32 (IEEE 802.3): reflected, polynomial 0xEDB88320,
 *        initial value 0xFFFFFFFF, final XOR 0xFFFFFFFF.
 *
 * Check value: crc32_compute("123456789", 9) == 0xCBF43926.
 */
#ifndef CRC32_H
#define CRC32_H

#include <stddef.h>
#include <stdint.h>

#define CRC32_INITIAL_VALUE 0xFFFFFFFFu
#define CRC32_FINAL_XOR     0xFFFFFFFFu

/**
 * @brief Feed more bytes into a running CRC register.
 *
 * Works on the raw register: start with CRC32_INITIAL_VALUE and XOR the
 * result with CRC32_FINAL_XOR when all data has been fed.
 */
uint32_t crc32_update(uint32_t crc, const uint8_t *data, size_t len);

/** @brief CRC-32 of one complete buffer (initial value and final XOR applied). */
uint32_t crc32_compute(const uint8_t *data, size_t len);

#endif /* CRC32_H */
