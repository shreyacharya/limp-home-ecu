#include "unity.h"
#include "app_ctrl.h"

/* ---- spy io ---------------------------------------------------------- */

static uint16_t          last_output;
static ctrl_transition_t changes[16];
static int               change_count;
static int               recovery_count;
static int               save_count;

static void spy_set_output(uint16_t output_pm, void *ctx) { (void)ctx; last_output = output_pm; }
static void spy_start_recovery(void *ctx) { (void)ctx; recovery_count++; }
static void spy_request_save(void *ctx) { (void)ctx; save_count++; }

static void spy_state_changed(const ctrl_transition_t *change, void *ctx)
{
    (void)ctx;
    if (change_count < 16) {
        changes[change_count] = *change;
    }
    change_count++;
}

static const ctrl_io_t spy_io = {
    .set_output = spy_set_output,
    .state_changed = spy_state_changed,
    .start_busoff_recovery = spy_start_recovery,
    .request_nvm_save = spy_request_save,
    .ctx = NULL,
};

/* ---- fixture --------------------------------------------------------- */

static app_ctrl_t ctrl;
static dtc_mgr_t  dtcs;
static ctrl_bus_t bus;
static uint32_t   now;
static uint8_t    hb_counter;
static bool       peer_alive;

void setUp(void)
{
    last_output = 0xFFFF;
    change_count = 0;
    recovery_count = 0;
    save_count = 0;
    bus = (ctrl_bus_t){0};
    now = 0;
    hb_counter = 0;
    peer_alive = true;
    dtc_init(&dtcs);
    app_ctrl_init(&ctrl, &spy_io, &dtcs, now);
}

void tearDown(void) {}

/* Step the controller every 10 ms; a live peer sends a fresh heartbeat every 100 ms. */
static void run_for(uint32_t duration_ms)
{
    uint32_t end = now + duration_ms;
    while (now != end) {
        now += CTRL_PERIOD_MS;
        if (peer_alive && now % 100u == 0u) {
            app_ctrl_on_peer_hb(&ctrl, ++hb_counter, now);
        }
        app_ctrl_step(&ctrl, &bus, now);
    }
}

static void enter_busoff_and_recover(void)
{
    bus.bus_off = true;
    run_for(200);
    bus.bus_off = false;
    run_for(10);
}

/* ---- tests ----------------------------------------------------------- */

static void test_normal_drives_output_to_setpoint(void)
{
    app_ctrl_on_setpoint(&ctrl, 800, now);
    run_for(100);
    TEST_ASSERT_EQUAL_UINT16(800, last_output);
    TEST_ASSERT_EQUAL(0, change_count);
}

static void test_heartbeat_loss_goes_limp_and_clamps_output(void)
{
    app_ctrl_on_setpoint(&ctrl, 800, now);
    run_for(1000);
    peer_alive = false;                      /* last heartbeat at t=1000 */
    run_for(290);
    TEST_ASSERT_EQUAL(0, change_count);
    run_for(10);                             /* t=1300: 300 ms without a fresh heartbeat */
    TEST_ASSERT_EQUAL(1, change_count);
    TEST_ASSERT_EQUAL(ECU_NORMAL, changes[0].from);
    TEST_ASSERT_EQUAL(ECU_LIMP, changes[0].to);
    TEST_ASSERT_EQUAL_HEX8(FAULT_PEER_TIMEOUT, changes[0].fault_bits);
    TEST_ASSERT_EQUAL_UINT32(1300, changes[0].time_ms);
    TEST_ASSERT_EQUAL_UINT16(FSM_LIMP_CLAMP_PM, last_output);
}

static void test_lasting_heartbeat_loss_goes_safe_off_then_heals(void)
{
    app_ctrl_on_setpoint(&ctrl, 800, now);
    run_for(1000);
    peer_alive = false;
    run_for(300 + FSM_LIMP_TO_SAFE_MS);
    TEST_ASSERT_EQUAL(ECU_SAFE_OFF, changes[change_count - 1].to);
    TEST_ASSERT_EQUAL_UINT16(0, last_output);

    peer_alive = true;
    run_for(FSM_HEAL_SAFE_MS + FSM_HEAL_LIMP_MS + 100);
    TEST_ASSERT_EQUAL(ECU_NORMAL, changes[change_count - 1].to);
    TEST_ASSERT_EQUAL_UINT16(800, last_output);
}

static void test_implausible_setpoint_keeps_last_plausible_value_in_limp(void)
{
    app_ctrl_on_setpoint(&ctrl, 200, now);
    run_for(100);
    app_ctrl_on_setpoint(&ctrl, 1001, now);
    run_for(10);
    TEST_ASSERT_EQUAL(ECU_LIMP, changes[0].to);
    TEST_ASSERT_EQUAL_HEX8(FAULT_SETPOINT_IMPLAUSIBLE, changes[0].fault_bits);
    TEST_ASSERT_EQUAL_UINT16(200, last_output);

    ecu_status_sig_t status;
    app_ctrl_get_status(&ctrl, &status);
    TEST_ASSERT_EQUAL_UINT16(200, status.setpoint_pm);
}

static void test_no_peer_timeout_dtc_during_startup_grace(void)
{
    peer_alive = false;
    run_for(HB_GRACE_MS - CTRL_PERIOD_MS);
    TEST_ASSERT_EQUAL_INT8(0, dtcs.entries[DTC_IDX_PEER_TIMEOUT].fdc);
    TEST_ASSERT_EQUAL(0, change_count);
}

static void test_peer_timeout_confirms_dtc_with_freeze_frame_and_requests_save(void)
{
    app_ctrl_on_setpoint(&ctrl, 800, now);
    run_for(1000);
    peer_alive = false;
    run_for(300);                            /* first failing step at t=1300 */
    run_for(70);                             /* healthy running left FDC at -128: 8th fail (t=1370) reaches +127 */

    uint8_t status = dtc_status(&dtcs, DTC_IDX_PEER_TIMEOUT);
    TEST_ASSERT_EQUAL_HEX8(DTC_ST_TF | DTC_ST_PDTC | DTC_ST_CDTC, status);
    freeze_frame_t ff;
    TEST_ASSERT_TRUE(dtc_get_ff(&dtcs, DTC_IDX_PEER_TIMEOUT, &ff));
    TEST_ASSERT_EQUAL_UINT32(1370, ff.timestamp_ms);
    TEST_ASSERT_EQUAL_UINT8(ECU_LIMP, ff.ecu_state);
    TEST_ASSERT_EQUAL_UINT16(800, ff.setpoint_pm);
    TEST_ASSERT_EQUAL_UINT16(FSM_LIMP_CLAMP_PM, ff.output_pm);
    TEST_ASSERT_EQUAL(1, save_count);
}

static void test_busoff_starts_recovery_after_backoff_and_fails_dtc(void)
{
    bus.bus_off = true;
    bus.tec = 255;
    run_for(BO_BACKOFF_MS - CTRL_PERIOD_MS);
    TEST_ASSERT_EQUAL(0, recovery_count);
    run_for(CTRL_PERIOD_MS * 2);
    TEST_ASSERT_EQUAL(1, recovery_count);
    TEST_ASSERT_BITS_HIGH(DTC_ST_CDTC, dtc_status(&dtcs, DTC_IDX_BUS_OFF));

    freeze_frame_t ff;
    TEST_ASSERT_TRUE(dtc_get_ff(&dtcs, DTC_IDX_BUS_OFF, &ff));
    TEST_ASSERT_EQUAL_UINT8(255, ff.tec);
    TEST_ASSERT_EQUAL_UINT8(1, ff.busoff_count);
}

static void test_busoff_dtc_passes_only_after_1s_error_active(void)
{
    enter_busoff_and_recover();
    int8_t fdc_failed = dtcs.entries[DTC_IDX_BUS_OFF].fdc;
    TEST_ASSERT_EQUAL_INT8(DTC_FDC_MAX, fdc_failed);

    bus.error_passive = true;                /* error-passive is not "healed" */
    run_for(2000);
    TEST_ASSERT_EQUAL_INT8(DTC_FDC_MAX, dtcs.entries[DTC_IDX_BUS_OFF].fdc);

    bus.error_passive = false;
    run_for(CTRL_BUSOFF_HEALED_MS);          /* first error-active sample + 990 ms */
    TEST_ASSERT_EQUAL_INT8(DTC_FDC_MAX, dtcs.entries[DTC_IDX_BUS_OFF].fdc);
    run_for(CTRL_PERIOD_MS);                 /* 1000 ms after the first error-active sample */
    TEST_ASSERT_EQUAL_INT8(DTC_FDC_MAX - DTC_FDC_PASS_STEP, dtcs.entries[DTC_IDX_BUS_OFF].fdc);
}

static void test_three_busoffs_within_60s_force_safe_off(void)
{
    app_ctrl_on_setpoint(&ctrl, 800, now);
    enter_busoff_and_recover();
    enter_busoff_and_recover();
    TEST_ASSERT_EQUAL(0, change_count);
    bus.bus_off = true;
    run_for(10);
    TEST_ASSERT_EQUAL(1, change_count);
    TEST_ASSERT_EQUAL(ECU_SAFE_OFF, changes[0].to);
    TEST_ASSERT_EQUAL_HEX8(FAULT_BUSOFF_ESCALATED, changes[0].fault_bits);
    TEST_ASSERT_EQUAL_UINT16(0, last_output);
}

static void test_status_reports_bus_counters_and_confirmed_dtcs(void)
{
    app_ctrl_on_setpoint(&ctrl, 500, now);
    bus.tec = 12;
    bus.rec = 3;
    peer_alive = false;
    run_for(HB_GRACE_MS + 100);              /* peer never seen: timeout confirmed */

    ecu_status_sig_t status;
    app_ctrl_get_status(&ctrl, &status);
    TEST_ASSERT_EQUAL(ECU_LIMP, status.state);
    TEST_ASSERT_EQUAL_UINT16(FSM_LIMP_CLAMP_PM, status.output_pm);
    TEST_ASSERT_EQUAL_UINT16(500, status.setpoint_pm);
    TEST_ASSERT_EQUAL_UINT8(12, status.tec);
    TEST_ASSERT_EQUAL_UINT8(3, status.rec);
    TEST_ASSERT_EQUAL_UINT8(0, status.busoff_count);
    TEST_ASSERT_EQUAL_UINT8(1, status.dtc_confirmed);
}

int main(void)
{
    UNITY_BEGIN();
    RUN_TEST(test_normal_drives_output_to_setpoint);
    RUN_TEST(test_heartbeat_loss_goes_limp_and_clamps_output);
    RUN_TEST(test_lasting_heartbeat_loss_goes_safe_off_then_heals);
    RUN_TEST(test_implausible_setpoint_keeps_last_plausible_value_in_limp);
    RUN_TEST(test_no_peer_timeout_dtc_during_startup_grace);
    RUN_TEST(test_peer_timeout_confirms_dtc_with_freeze_frame_and_requests_save);
    RUN_TEST(test_busoff_starts_recovery_after_backoff_and_fails_dtc);
    RUN_TEST(test_busoff_dtc_passes_only_after_1s_error_active);
    RUN_TEST(test_three_busoffs_within_60s_force_safe_off);
    RUN_TEST(test_status_reports_bus_counters_and_confirmed_dtcs);
    return UNITY_END();
}
