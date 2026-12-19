#include <string.h>

#include "unity.h"
#include "fake_flash.h"
#include "nvm_store.h"

#define PAYLOAD_LEN 100u
#define COPY_A 0
#define COPY_B 1

static fake_flash_t flash;
static fake_flash_t snapshot;
static nvm_t nvm;
static uint8_t payload_0[PAYLOAD_LEN];
static uint8_t payload_1[PAYLOAD_LEN];
static uint8_t payload_2[PAYLOAD_LEN];
static uint8_t loaded[PAYLOAD_LEN];

static void fill_pattern(uint8_t *buf, uint8_t seed)
{
    for (size_t i = 0; i < PAYLOAD_LEN; i++) {
        buf[i] = (uint8_t)(seed + i * 7u);
    }
}

/* Load into `loaded`; returns the number of bytes, or 0 if nothing valid was found. */
static size_t load(nvm_t *target, nvm_load_report_t *report)
{
    size_t len = 0;
    memset(loaded, 0, sizeof loaded);
    if (!nvm_load(target, fake_flash_ops(&flash), loaded, sizeof loaded, &len, report)) {
        return 0;
    }
    return len;
}

/* Fresh load, then save P0 (copy A, seq 1) and P1 (copy B, seq 2). */
static void save_two_records(void)
{
    nvm_load_report_t report;
    load(&nvm, &report);
    TEST_ASSERT_TRUE(nvm_save(&nvm, payload_0, PAYLOAD_LEN));
    TEST_ASSERT_TRUE(nvm_save(&nvm, payload_1, PAYLOAD_LEN));
}

void setUp(void)
{
    fake_flash_init(&flash);
    fill_pattern(payload_0, 0x10);
    fill_pattern(payload_1, 0x20);
    fill_pattern(payload_2, 0x30);
}

void tearDown(void) {}

static void test_blank_flash_loads_empty_and_false(void)
{
    nvm_load_report_t report;
    TEST_ASSERT_EQUAL_size_t(0, load(&nvm, &report));
    TEST_ASSERT_EQUAL(NVM_COPY_EMPTY, report.state[COPY_A]);
    TEST_ASSERT_EQUAL(NVM_COPY_EMPTY, report.state[COPY_B]);
    TEST_ASSERT_EQUAL_INT8(NVM_NO_COPY, report.used);
}

static void test_save_then_load_roundtrip(void)
{
    nvm_load_report_t report;
    nvm_t reloaded;
    load(&nvm, &report);
    TEST_ASSERT_TRUE(nvm_save(&nvm, payload_0, PAYLOAD_LEN));

    TEST_ASSERT_EQUAL_size_t(PAYLOAD_LEN, load(&reloaded, &report));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(payload_0, loaded, PAYLOAD_LEN);
    TEST_ASSERT_EQUAL_INT8(COPY_A, report.used);
    TEST_ASSERT_EQUAL_UINT32(1u, report.seq[COPY_A]);
}

static void test_second_save_goes_to_other_copy_seq_increments(void)
{
    nvm_load_report_t report;
    nvm_t reloaded;
    save_two_records();

    TEST_ASSERT_EQUAL_size_t(PAYLOAD_LEN, load(&reloaded, &report));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(payload_1, loaded, PAYLOAD_LEN);
    TEST_ASSERT_EQUAL_INT8(COPY_B, report.used);
    TEST_ASSERT_EQUAL_UINT32(2u, report.seq[COPY_B]);
}

static void test_corrupt_payload_byte_falls_back_to_older_copy(void)
{
    nvm_load_report_t report;
    nvm_t reloaded;
    save_two_records();
    flash.mem[COPY_B][NVM_WORD + 10u] ^= 0x01u; /* bit rot in copy B's payload */

    TEST_ASSERT_EQUAL_size_t(PAYLOAD_LEN, load(&reloaded, &report));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(payload_0, loaded, PAYLOAD_LEN);
    TEST_ASSERT_EQUAL(NVM_COPY_BAD_CRC, report.state[COPY_B]);
    TEST_ASSERT_EQUAL_INT8(COPY_A, report.used);
}

static void test_corrupt_header_reported_as_bad_header(void)
{
    nvm_load_report_t report;
    nvm_t reloaded;
    save_two_records();
    flash.mem[COPY_B][4] ^= 0x01u; /* seq field: header CRC no longer matches */

    load(&reloaded, &report);
    TEST_ASSERT_EQUAL(NVM_COPY_BAD_HDR, report.state[COPY_B]);
    TEST_ASSERT_EQUAL_INT8(COPY_A, report.used);
}

static void test_header_written_last(void)
{
    nvm_load_report_t report;
    nvm_t reloaded;
    const int ops_before_header = 1 /* erase */ + (int)((PAYLOAD_LEN + NVM_WORD - 1u) / NVM_WORD);
    save_two_records();

    fake_flash_cut_after(&flash, ops_before_header); /* cut exactly during the header program */
    TEST_ASSERT_FALSE(nvm_save(&nvm, payload_2, PAYLOAD_LEN));
    fake_flash_cut_after(&flash, -1);

    TEST_ASSERT_EQUAL_size_t(PAYLOAD_LEN, load(&reloaded, &report));
    TEST_ASSERT_EQUAL_HEX8_ARRAY(payload_1, loaded, PAYLOAD_LEN);
    TEST_ASSERT_EQUAL(NVM_COPY_READ_ERR, report.state[COPY_A]); /* torn header word */
}

static void test_seq_wrap_0xFFFFFFFF_to_0_newer_wins(void)
{
    nvm_load_report_t report;
    nvm_t reloaded;
    load(&nvm, &report);
    nvm.seq = 0xFFFFFFFEu;
    TEST_ASSERT_TRUE(nvm_save(&nvm, payload_0, PAYLOAD_LEN)); /* A: 0xFFFFFFFF */
    TEST_ASSERT_TRUE(nvm_save(&nvm, payload_1, PAYLOAD_LEN)); /* B: 0x00000000 */

    TEST_ASSERT_EQUAL_size_t(PAYLOAD_LEN, load(&reloaded, &report));
    TEST_ASSERT_EQUAL_INT8(COPY_B, report.used);
    TEST_ASSERT_EQUAL_UINT32(0u, report.seq[COPY_B]);
}

static void test_payload_larger_than_copy_rejected(void)
{
    static uint8_t huge[FAKE_FLASH_COPY_SIZE];
    nvm_load_report_t report;
    load(&nvm, &report);
    TEST_ASSERT_FALSE(nvm_save(&nvm, huge, sizeof huge));
}

static void test_report_string_exact(void)
{
    nvm_load_report_t report;
    nvm_t reloaded;
    char text[80];
    save_two_records();
    flash.mem[COPY_B][NVM_WORD] ^= 0xFFu;

    load(&reloaded, &report);
    nvm_format_report(&report, text, sizeof text);
    TEST_ASSERT_EQUAL_STRING("NVM: A seq=1 OK, B bad-crc -> using A", text);
}

static void test_report_string_blank_flash(void)
{
    nvm_load_report_t report;
    char text[80];
    load(&nvm, &report);
    nvm_format_report(&report, text, sizeof text);
    TEST_ASSERT_EQUAL_STRING("NVM: A empty, B empty -> defaults", text);
}

/* Cut power at every erase/program operation of a save. Whatever happens,
 * the next load must return the previous record or the new one, never garbage. */
static void test_exhaustive_power_cut(void)
{
    nvm_load_report_t report;
    save_two_records();
    snapshot = flash;

    /* Count the operations of one complete save. */
    nvm_t counting;
    load(&counting, &report);
    flash.op_count = 0;
    TEST_ASSERT_TRUE(nvm_save(&counting, payload_2, PAYLOAD_LEN));
    const int total_ops = flash.op_count;
    TEST_ASSERT_EQUAL_INT(6, total_ops); /* 1 erase + 4 payload words + 1 header */

    for (int cut = 0; cut <= total_ops; cut++) {
        nvm_t writer;
        nvm_t reader;
        flash = snapshot;
        load(&writer, &report);

        fake_flash_cut_after(&flash, cut);
        nvm_save(&writer, payload_2, PAYLOAD_LEN);
        fake_flash_cut_after(&flash, -1);

        TEST_ASSERT_EQUAL_size_t_MESSAGE(PAYLOAD_LEN, load(&reader, &report), "nothing valid after cut");
        bool is_old = memcmp(loaded, payload_1, PAYLOAD_LEN) == 0;
        bool is_new = memcmp(loaded, payload_2, PAYLOAD_LEN) == 0;
        TEST_ASSERT_TRUE_MESSAGE(is_old || is_new, "garbage payload after cut");
        if (cut == total_ops) {
            TEST_ASSERT_TRUE_MESSAGE(is_new, "uncut save must return the new payload");
        }
    }
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_blank_flash_loads_empty_and_false);
    RUN_TEST(test_save_then_load_roundtrip);
    RUN_TEST(test_second_save_goes_to_other_copy_seq_increments);
    RUN_TEST(test_corrupt_payload_byte_falls_back_to_older_copy);
    RUN_TEST(test_corrupt_header_reported_as_bad_header);
    RUN_TEST(test_header_written_last);
    RUN_TEST(test_seq_wrap_0xFFFFFFFF_to_0_newer_wins);
    RUN_TEST(test_payload_larger_than_copy_rejected);
    RUN_TEST(test_report_string_exact);
    RUN_TEST(test_report_string_blank_flash);
    RUN_TEST(test_exhaustive_power_cut);
    return UNITY_END();
}
