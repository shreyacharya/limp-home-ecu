/**
 * @file nvm_store.c
 * @brief Dual-copy record storage with a header word written last (see nvm_store.h).
 */
#include <stdio.h>
#include <string.h>

#include "byte_order.h"
#include "crc32.h"
#include "nvm_store.h"

#define ERASED_BYTE        0xFFu
#define HEADER_OFFSET      0u
#define PAYLOAD_OFFSET     NVM_WORD
#define HEADER_CRC_COVERS  16u   /* magic, seq, payload_len, payload_crc */

/* Header field offsets inside the header word. */
#define HDR_MAGIC        0u
#define HDR_SEQ          4u
#define HDR_PAYLOAD_LEN  8u
#define HDR_PAYLOAD_CRC  12u
#define HDR_HEADER_CRC   16u

typedef struct {
    uint32_t seq;
    uint32_t payload_len;
    uint32_t payload_crc;
} nvm_header_t;

static uint32_t max_payload_len(const nvm_flash_ops_t *ops)
{
    return ops->copy_size - PAYLOAD_OFFSET;
}

static bool word_is_erased(const uint8_t word[NVM_WORD])
{
    for (uint32_t i = 0; i < NVM_WORD; i++) {
        if (word[i] != ERASED_BYTE) {
            return false;
        }
    }
    return true;
}

static void build_header_word(const nvm_header_t *header, uint8_t word[NVM_WORD])
{
    memset(word, ERASED_BYTE, NVM_WORD);
    put_u32_le(&word[HDR_MAGIC], NVM_MAGIC);
    put_u32_le(&word[HDR_SEQ], header->seq);
    put_u32_le(&word[HDR_PAYLOAD_LEN], header->payload_len);
    put_u32_le(&word[HDR_PAYLOAD_CRC], header->payload_crc);
    put_u32_le(&word[HDR_HEADER_CRC], crc32_compute(word, HEADER_CRC_COVERS));
}

/* Read and check the header word of one copy. */
static nvm_copy_state_t read_header(const nvm_flash_ops_t *ops, uint8_t copy, nvm_header_t *header)
{
    uint8_t word[NVM_WORD];
    if (!ops->read(copy, HEADER_OFFSET, word, NVM_WORD, ops->ctx)) {
        return NVM_COPY_READ_ERR;
    }
    if (word_is_erased(word)) {
        return NVM_COPY_EMPTY;
    }
    bool magic_ok = get_u32_le(&word[HDR_MAGIC]) == NVM_MAGIC;
    bool crc_ok = get_u32_le(&word[HDR_HEADER_CRC]) == crc32_compute(word, HEADER_CRC_COVERS);
    if (!magic_ok || !crc_ok) {
        return NVM_COPY_BAD_HDR;
    }

    header->seq = get_u32_le(&word[HDR_SEQ]);
    header->payload_len = get_u32_le(&word[HDR_PAYLOAD_LEN]);
    header->payload_crc = get_u32_le(&word[HDR_PAYLOAD_CRC]);
    if (header->payload_len > max_payload_len(ops)) {
        return NVM_COPY_BAD_HDR;
    }
    return NVM_COPY_OK;
}

/* Check the payload CRC one flash word at a time, without needing a payload-sized buffer. */
static nvm_copy_state_t check_payload(const nvm_flash_ops_t *ops, uint8_t copy, const nvm_header_t *header)
{
    uint8_t chunk[NVM_WORD];
    uint32_t crc = CRC32_INITIAL_VALUE;
    uint32_t done = 0;

    while (done < header->payload_len) {
        uint32_t remaining = header->payload_len - done;
        uint32_t chunk_len = (remaining < NVM_WORD) ? remaining : NVM_WORD;
        if (!ops->read(copy, PAYLOAD_OFFSET + done, chunk, chunk_len, ops->ctx)) {
            return NVM_COPY_READ_ERR;
        }
        crc = crc32_update(crc, chunk, chunk_len);
        done += chunk_len;
    }
    return ((crc ^ CRC32_FINAL_XOR) == header->payload_crc) ? NVM_COPY_OK : NVM_COPY_BAD_CRC;
}

static nvm_copy_state_t validate_copy(const nvm_flash_ops_t *ops, uint8_t copy, nvm_header_t *header)
{
    nvm_copy_state_t state = read_header(ops, copy, header);
    if (state != NVM_COPY_OK) {
        return state;
    }
    return check_payload(ops, copy, header);
}

/* True if sequence number a is newer than b (serial number arithmetic, survives the u32 wrap). */
static bool seq_is_newer(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) > 0;
}

bool nvm_load(nvm_t *nvm, const nvm_flash_ops_t *ops, uint8_t *payload, size_t capacity, size_t *len,
              nvm_load_report_t *report)
{
    nvm_header_t headers[NVM_COPY_COUNT];
    int8_t best = NVM_NO_COPY;

    memset(report, 0, sizeof *report);
    nvm->ops = ops;

    for (uint8_t copy = 0; copy < NVM_COPY_COUNT; copy++) {
        report->state[copy] = validate_copy(ops, copy, &headers[copy]);
        if (report->state[copy] != NVM_COPY_OK) {
            continue;
        }
        report->seq[copy] = headers[copy].seq;
        if (headers[copy].payload_len > capacity) {
            continue; /* valid, but the caller cannot hold it */
        }
        if (best == NVM_NO_COPY || seq_is_newer(headers[copy].seq, headers[best].seq)) {
            best = (int8_t)copy;
        }
    }

    report->used = best;
    nvm->newest = best;
    nvm->seq = (best == NVM_NO_COPY) ? 0u : headers[best].seq;
    if (best == NVM_NO_COPY) {
        return false;
    }

    *len = headers[best].payload_len;
    if (!ops->read((uint8_t)best, PAYLOAD_OFFSET, payload, *len, ops->ctx)) {
        report->state[best] = NVM_COPY_READ_ERR;
        report->used = NVM_NO_COPY;
        nvm->newest = NVM_NO_COPY;
        return false;
    }
    return true;
}

bool nvm_save(nvm_t *nvm, const uint8_t *payload, size_t len)
{
    const nvm_flash_ops_t *ops = nvm->ops;
    if (ops == NULL || len > max_payload_len(ops)) {
        return false;
    }

    uint8_t target = (nvm->newest == 0) ? 1u : 0u;
    nvm_header_t header = {
        .seq = nvm->seq + 1u,
        .payload_len = (uint32_t)len,
        .payload_crc = crc32_compute(payload, len),
    };

    if (!ops->erase(target, ops->ctx)) {
        return false;
    }

    /* 1. Payload, one flash word at a time; the last word is padded with 0xFF. */
    for (uint32_t done = 0; done < len; done += NVM_WORD) {
        uint8_t word[NVM_WORD];
        uint32_t chunk_len = ((uint32_t)len - done < NVM_WORD) ? (uint32_t)len - done : NVM_WORD;
        memset(word, ERASED_BYTE, NVM_WORD);
        memcpy(word, &payload[done], chunk_len);
        if (!ops->program(target, PAYLOAD_OFFSET + done, word, ops->ctx)) {
            return false;
        }
    }

    /* 2. Header last: this single write commits the record. */
    uint8_t header_word[NVM_WORD];
    build_header_word(&header, header_word);
    if (!ops->program(target, HEADER_OFFSET, header_word, ops->ctx)) {
        return false;
    }

    nvm->newest = (int8_t)target;
    nvm->seq = header.seq;
    return true;
}

static const char *state_text(nvm_copy_state_t state)
{
    switch (state) {
    case NVM_COPY_OK:       return "OK";
    case NVM_COPY_EMPTY:    return "empty";
    case NVM_COPY_BAD_HDR:  return "hdr-invalid";
    case NVM_COPY_BAD_CRC:  return "bad-crc";
    case NVM_COPY_READ_ERR: return "read-error";
    default:                return "?";
    }
}

/* "A seq=12 OK" for a valid copy, "B bad-crc" otherwise. */
static int format_copy(const nvm_load_report_t *report, uint8_t copy, char *buf, size_t capacity)
{
    char name = (char)('A' + copy);
    if (report->state[copy] == NVM_COPY_OK) {
        return snprintf(buf, capacity, "%c seq=%lu OK", name, (unsigned long)report->seq[copy]);
    }
    return snprintf(buf, capacity, "%c %s", name, state_text(report->state[copy]));
}

int nvm_format_report(const nvm_load_report_t *report, char *buf, size_t capacity)
{
    char copy_a[24];
    char copy_b[24];
    format_copy(report, 0, copy_a, sizeof copy_a);
    format_copy(report, 1, copy_b, sizeof copy_b);

    if (report->used == NVM_NO_COPY) {
        return snprintf(buf, capacity, "NVM: %s, %s -> defaults", copy_a, copy_b);
    }
    return snprintf(buf, capacity, "NVM: %s, %s -> using %c", copy_a, copy_b, (char)('A' + report->used));
}
