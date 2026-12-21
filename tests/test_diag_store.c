#include <string.h>

#include "unity.h"
#include "diag_store.h"
#include "fake_flash.h"

static fake_flash_t flash;
static diag_store_t store;

void setUp(void)
{
    fake_flash_init(&flash);
}

void tearDown(void) {}

static void confirm_dtc(diag_store_t *target, dtc_idx_t idx)
{
    freeze_frame_t snapshot = { .timestamp_ms = 1234, .ecu_state = 1u };
    for (int i = 0; i < 8; i++) {
        dtc_report(diag_store_dtcs(target), idx, true, &snapshot);
    }
}

static void reboot(void)
{
    memset(&store, 0xA5, sizeof store);      /* RAM content does not survive a reset */
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
}

static void test_first_boot_on_blank_flash_starts_clean(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    TEST_ASSERT_EQUAL(NVM_COPY_EMPTY, store.boot_report.state[0]);
    TEST_ASSERT_EQUAL(NVM_COPY_EMPTY, store.boot_report.state[1]);
    for (int idx = 0; idx < DTC_COUNT; idx++) {
        TEST_ASSERT_EQUAL_HEX8(0, dtc_status(diag_store_dtcs(&store), (dtc_idx_t)idx));
    }
    TEST_ASSERT_FALSE(diag_store_save_pending(&store));
}

static void test_saved_dtc_survives_reboot(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    confirm_dtc(&store, DTC_IDX_PEER_TIMEOUT);
    diag_store_request_save(&store);
    TEST_ASSERT_TRUE(diag_store_run_save(&store));

    reboot();
    TEST_ASSERT_EQUAL_HEX8(DTC_ST_PDTC | DTC_ST_CDTC, dtc_status(diag_store_dtcs(&store), DTC_IDX_PEER_TIMEOUT));
    freeze_frame_t ff;
    TEST_ASSERT_TRUE(dtc_get_ff(diag_store_dtcs(&store), DTC_IDX_PEER_TIMEOUT, &ff));
    TEST_ASSERT_EQUAL_UINT32(1234, ff.timestamp_ms);
}

static void test_run_save_without_request_touches_no_flash(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    int ops_before = flash.op_count;
    TEST_ASSERT_TRUE(diag_store_run_save(&store));
    TEST_ASSERT_EQUAL(ops_before, flash.op_count);
}

static void test_lost_data_confirms_nvm_invalid_and_saves_it(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    confirm_dtc(&store, DTC_IDX_PEER_TIMEOUT);
    diag_store_request_save(&store);
    TEST_ASSERT_TRUE(diag_store_run_save(&store));
    flash.mem[store.nvm.newest][NVM_WORD + 3] ^= 0x01;  /* corrupt the only written copy */

    reboot();
    TEST_ASSERT_EQUAL(NVM_COPY_BAD_CRC, store.boot_report.state[0]);
    TEST_ASSERT_EQUAL_HEX8(DTC_ST_TF | DTC_ST_PDTC | DTC_ST_CDTC,
                           dtc_status(diag_store_dtcs(&store), DTC_IDX_NVM_INVALID));
    freeze_frame_t ff;
    TEST_ASSERT_TRUE(dtc_get_ff(diag_store_dtcs(&store), DTC_IDX_NVM_INVALID, &ff));
    TEST_ASSERT_EQUAL_UINT32(50, ff.timestamp_ms);
    TEST_ASSERT_TRUE(diag_store_save_pending(&store));
}

static void test_clear_is_pending_until_the_save_finishes(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    confirm_dtc(&store, DTC_IDX_BUS_OFF);
    TEST_ASSERT_TRUE(diag_store_start_clear(&store));
    TEST_ASSERT_EQUAL_HEX8(0, dtc_status(diag_store_dtcs(&store), DTC_IDX_BUS_OFF));
    TEST_ASSERT_EQUAL(UDS_CLEAR_PENDING, diag_store_clear_status(&store));

    TEST_ASSERT_TRUE(diag_store_run_save(&store));
    TEST_ASSERT_EQUAL(UDS_CLEAR_OK, diag_store_clear_status(&store));

    reboot();
    TEST_ASSERT_EQUAL_HEX8(0, dtc_status(diag_store_dtcs(&store), DTC_IDX_BUS_OFF));
}

static void test_clear_reports_failed_when_flash_fails(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    TEST_ASSERT_TRUE(diag_store_start_clear(&store));
    fake_flash_cut_after(&flash, 0);
    TEST_ASSERT_FALSE(diag_store_run_save(&store));
    TEST_ASSERT_EQUAL(UDS_CLEAR_FAILED, diag_store_clear_status(&store));
}

static void test_save_running_when_clear_arrives_does_not_finish_the_clear(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    confirm_dtc(&store, DTC_IDX_BUS_OFF);
    diag_store_request_save(&store);
    TEST_ASSERT_TRUE(diag_store_run_save(&store));  /* an ordinary save, before the clear */
    TEST_ASSERT_TRUE(diag_store_start_clear(&store));
    TEST_ASSERT_EQUAL(UDS_CLEAR_PENDING, diag_store_clear_status(&store));
    TEST_ASSERT_TRUE(diag_store_save_pending(&store));
}

static void test_dtc_change_during_the_flash_write_stays_queued(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    diag_store_request_save(&store);
    diag_save_job_t job;
    TEST_ASSERT_TRUE(diag_store_begin_save(&store, &job));

    confirm_dtc(&store, DTC_IDX_PEER_TIMEOUT);          /* the Ctrl task runs while flash is written */
    diag_store_request_save(&store);
    TEST_ASSERT_TRUE(diag_store_write(&store, &job));
    diag_store_end_save(&store, &job, true);

    TEST_ASSERT_TRUE(diag_store_save_pending(&store));
    TEST_ASSERT_TRUE(diag_store_run_save(&store));
    reboot();
    TEST_ASSERT_EQUAL_HEX8(DTC_ST_PDTC | DTC_ST_CDTC, dtc_status(diag_store_dtcs(&store), DTC_IDX_PEER_TIMEOUT));
}

static void test_clear_arriving_during_a_write_is_finished_by_the_next_save(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    diag_store_request_save(&store);
    diag_save_job_t job;
    TEST_ASSERT_TRUE(diag_store_begin_save(&store, &job));
    TEST_ASSERT_TRUE(diag_store_start_clear(&store));
    TEST_ASSERT_TRUE(diag_store_write(&store, &job));
    diag_store_end_save(&store, &job, true);
    TEST_ASSERT_EQUAL(UDS_CLEAR_PENDING, diag_store_clear_status(&store));

    TEST_ASSERT_TRUE(diag_store_run_save(&store));
    TEST_ASSERT_EQUAL(UDS_CLEAR_OK, diag_store_clear_status(&store));
}

static void test_begin_save_without_request_returns_false(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    diag_save_job_t job;
    TEST_ASSERT_FALSE(diag_store_begin_save(&store, &job));
}

static void test_failed_save_is_queued_again(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    diag_store_request_save(&store);
    diag_save_job_t job;
    TEST_ASSERT_TRUE(diag_store_begin_save(&store, &job));
    diag_store_end_save(&store, &job, false);
    TEST_ASSERT_TRUE(diag_store_save_pending(&store));
}

static void test_idle_only_when_nothing_requested_or_running(void)
{
    diag_store_boot(&store, fake_flash_ops(&flash), 50);
    TEST_ASSERT_TRUE(diag_store_idle(&store));
    diag_store_request_save(&store);
    TEST_ASSERT_FALSE(diag_store_idle(&store));
    diag_save_job_t job;
    TEST_ASSERT_TRUE(diag_store_begin_save(&store, &job));
    TEST_ASSERT_FALSE(diag_store_idle(&store));          /* flash write in flight */
    diag_store_end_save(&store, &job, true);
    TEST_ASSERT_TRUE(diag_store_idle(&store));
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_first_boot_on_blank_flash_starts_clean);
    RUN_TEST(test_saved_dtc_survives_reboot);
    RUN_TEST(test_run_save_without_request_touches_no_flash);
    RUN_TEST(test_lost_data_confirms_nvm_invalid_and_saves_it);
    RUN_TEST(test_clear_is_pending_until_the_save_finishes);
    RUN_TEST(test_clear_reports_failed_when_flash_fails);
    RUN_TEST(test_save_running_when_clear_arrives_does_not_finish_the_clear);
    RUN_TEST(test_dtc_change_during_the_flash_write_stays_queued);
    RUN_TEST(test_clear_arriving_during_a_write_is_finished_by_the_next_save);
    RUN_TEST(test_begin_save_without_request_returns_false);
    RUN_TEST(test_failed_save_is_queued_again);
    RUN_TEST(test_idle_only_when_nothing_requested_or_running);
    return UNITY_END();
}
