/**
 * @file nvm_store.h
 * @brief Power-loss-safe storage of one data record in two flash copies (A and B).
 *
 * Record layout inside a copy:
 *   offset 0  : header flash word (32 bytes)
 *               u32 magic, u32 seq, u32 payload_len, u32 payload_crc32,
 *               u32 header_crc32 (over the 16 bytes before it), 12 x 0xFF
 *   offset 32 : payload, padded with 0xFF to a multiple of 32 bytes
 *
 * A save erases the copy that does NOT hold the newest record, programs the
 * payload, and programs the header word LAST. The header is the commit: if
 * power fails at any point before it is complete, that copy is invalid and
 * the other copy (the previous record) is still intact.
 */
#ifndef NVM_STORE_H
#define NVM_STORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NVM_WORD          32u          /**< STM32H7 flash programming unit in bytes. */
#define NVM_MAGIC         0x4C4D4E56u
#define NVM_COPY_COUNT    2u
#define NVM_NO_COPY       (-1)

/** Flash access for the two copies. Offsets are relative to the start of a copy. */
typedef struct {
    bool (*erase)(uint8_t copy, void *ctx);
    bool (*program)(uint8_t copy, uint32_t offset, const uint8_t word[NVM_WORD], void *ctx);
    bool (*read)(uint8_t copy, uint32_t offset, uint8_t *dst, size_t len, void *ctx); /**< false = ECC/read error */
    void    *ctx;
    uint32_t copy_size;  /**< Bytes per copy (one flash sector). */
} nvm_flash_ops_t;

typedef enum {
    NVM_COPY_OK,
    NVM_COPY_EMPTY,     /**< Header word is erased (0xFF). */
    NVM_COPY_BAD_HDR,   /**< Wrong magic, header CRC or length. */
    NVM_COPY_BAD_CRC,   /**< Header fine, payload CRC wrong. */
    NVM_COPY_READ_ERR   /**< Flash reported an ECC error. */
} nvm_copy_state_t;

/** What nvm_load found, for the boot log. */
typedef struct {
    nvm_copy_state_t state[NVM_COPY_COUNT];
    uint32_t seq[NVM_COPY_COUNT];
    int8_t   used;      /**< Copy the payload came from, or NVM_NO_COPY. */
} nvm_load_report_t;

typedef struct {
    const nvm_flash_ops_t *ops;
    int8_t   newest;    /**< Copy holding the newest valid record, or NVM_NO_COPY. */
    uint32_t seq;       /**< Sequence number of that record. */
} nvm_t;

/**
 * @brief Find the newest valid record and copy its payload out.
 * @return false if neither copy is valid (the caller uses defaults).
 */
bool nvm_load(nvm_t *nvm, const nvm_flash_ops_t *ops, uint8_t *payload, size_t capacity, size_t *len,
              nvm_load_report_t *report);

/** Write a new record into the other copy. Call nvm_load first. */
bool nvm_save(nvm_t *nvm, const uint8_t *payload, size_t len);

/** One-line summary, e.g. "NVM: A seq=12 OK, B hdr-invalid -> using A". Returns snprintf's result. */
int nvm_format_report(const nvm_load_report_t *report, char *buf, size_t capacity);

#endif /* NVM_STORE_H */
