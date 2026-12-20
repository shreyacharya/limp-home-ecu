"""HIL scenarios (spec §6, §7, §10, §13). Run on the bench:

    pytest tools/hil -v --channel can0
    pytest tools/hil -v -m manual --manual
"""
import json
import random
import time
from pathlib import Path

import pytest

from protocol import EcuState, parse_19_02, parse_19_04, parse_did_u16_list

DTC_PEER_TIMEOUT = 0xC10000
DTC_SETPOINT_IMPLAUSIBLE = 0x9A0064
DTC_ST_CONFIRMED = 0x08
LIMP_OUTPUT_MAX_PM = 300

HB_TIMEOUT_S = 0.300
LIMP_HEAL_S = 2.0
SAFE_OFF_AFTER_S = 5.0
SAFE_OFF_HEAL_S = 5.0
CTRL_PERIOD_S = 0.010              # the FSM steps every 10 ms
COM_TICK_S = 0.010                 # ECU_EVENT leaves on the next Com tick
HOST_SLACK_S = 0.010               # bus time and host receive scheduling
EARLY_S = 0.005                    # tolerance below a lower bound (timestamp resolution)
# Host-timed windows: from our heartbeat echo to the ECU_EVENT receive time.
HOST_LATE_S = CTRL_PERIOD_S + COM_TICK_S + HOST_SLACK_S
# ECU-timed windows: two ECU_EVENT timestamps, both taken on a Ctrl step.
ECU_LATE_MS = 10
TIMING_WINDOW_S = 0.5              # how much longer than expected a wait may take before failing
SAVE_AND_BOOT_S = 6.0              # worst-case sector erase (BSP_FLASH_ERASE_MAX_MS) plus boot

TASK_BUDGET_US = [50, 200, 500, 300, 1000, 0xFFFF]   # spec §8, task order wdg..nvm; Nvm is not real-time
STACK_MARGIN_WORDS = 64
SOAK_S = 600
RESULTS = Path(__file__).resolve().parents[2] / "docs" / "results"


def dtcs(hil, mask: int = 0x0D) -> dict:
    """{dtc_code: status} from 19 02 <mask>."""
    return dict(parse_19_02(hil.uds(bytes([0x19, 0x02, mask]))))


def host_window(start: float, end: float, expected_s: float):
    assert expected_s - EARLY_S <= end - start <= expected_s + HOST_LATE_S, f"{end - start:.3f} s"


def ecu_window(start, end, expected_s: float):
    expected_ms = round(expected_s * 1000)
    elapsed_ms = end.event.timestamp_ms - start.event.timestamp_ms
    assert expected_ms <= elapsed_ms <= expected_ms + ECU_LATE_MS, f"{elapsed_ms} ms"


def lose_heartbeat_into_limp(hil, peer):
    """Stop the heartbeat; return (time of the last HB, the NORMAL->LIMP event)."""
    last_hb = peer.stop_hb()
    limp = hil.wait_for_event(EcuState.LIMP, HB_TIMEOUT_S + TIMING_WINDOW_S)
    assert limp is not None, "no LIMP after heartbeat loss"
    return last_hb, limp


def test_normal_output_follows_setpoint(hil, peer):
    peer.set_setpoint(800)
    timed = hil.wait_for(lambda s: s.output_pm == 800, 0.100)
    assert timed is not None and timed.status.state == EcuState.NORMAL


def test_hb_loss_enters_limp_within_320ms(hil, peer):
    peer.set_setpoint(800)
    last_hb, limp = lose_heartbeat_into_limp(hil, peer)
    host_window(last_hb, limp.time, HB_TIMEOUT_S)
    status = hil.wait_for_state(EcuState.LIMP, TIMING_WINDOW_S)
    assert status is not None and status.status.output_pm <= LIMP_OUTPUT_MAX_PM


def test_frozen_counter_enters_limp(hil, peer):
    last_fresh = peer.freeze_hb()
    limp = hil.wait_for_event(EcuState.LIMP, HB_TIMEOUT_S + TIMING_WINDOW_S)
    assert limp is not None
    host_window(last_fresh, limp.time, HB_TIMEOUT_S)


def test_limp_heals_after_2s(hil, peer):
    lose_heartbeat_into_limp(hil, peer)
    resumed = peer.resume()
    normal = hil.wait_for_event(EcuState.NORMAL, LIMP_HEAL_S + TIMING_WINDOW_S)
    assert normal is not None
    host_window(resumed, normal.time, LIMP_HEAL_S)


def test_safe_off_after_5s_and_heal_path(hil, peer):
    peer.set_setpoint(800)
    _, limp = lose_heartbeat_into_limp(hil, peer)
    safe = hil.wait_for_event(EcuState.SAFE_OFF, SAFE_OFF_AFTER_S + TIMING_WINDOW_S)
    assert safe is not None
    ecu_window(limp, safe, SAFE_OFF_AFTER_S)
    status = hil.wait_for_state(EcuState.SAFE_OFF, TIMING_WINDOW_S)
    assert status is not None and status.status.output_pm == 0

    resumed = peer.resume()
    back_to_limp = hil.wait_for_event(EcuState.LIMP, SAFE_OFF_HEAL_S + TIMING_WINDOW_S)
    assert back_to_limp is not None
    host_window(resumed, back_to_limp.time, SAFE_OFF_HEAL_S)
    normal = hil.wait_for_event(EcuState.NORMAL, LIMP_HEAL_S + TIMING_WINDOW_S)
    assert normal is not None
    ecu_window(back_to_limp, normal, LIMP_HEAL_S)


def test_bad_setpoint_limp_and_dtc(hil, peer):
    peer.set_setpoint(1500)
    assert hil.wait_for_event(EcuState.LIMP, TIMING_WINDOW_S) is not None
    time.sleep(0.2)   # let the debounce confirm the DTC
    assert DTC_SETPOINT_IMPLAUSIBLE in dtcs(hil)


def test_dtc_readout_and_freeze_frame(hil, peer):
    lose_heartbeat_into_limp(hil, peer)
    time.sleep(0.2)
    status = dtcs(hil).get(DTC_PEER_TIMEOUT)
    assert status is not None and status & DTC_ST_CONFIRMED
    snapshot = parse_19_04(hil.uds(bytes([0x19, 0x04, 0xC1, 0x00, 0x00, 0x01])))
    assert snapshot is not None
    # The FSM enters LIMP in the first timed-out step, 30 ms before the 4th report confirms the DTC.
    assert snapshot.ecu_state == EcuState.LIMP


def test_dtc_persists_over_reset(hil, peer):
    lose_heartbeat_into_limp(hil, peer)
    time.sleep(0.5)   # confirmation plus the flash save
    peer.resume()
    assert hil.uds(bytes([0x10, 0x03]))[:2] == bytes([0x50, 0x03])
    assert hil.uds(bytes([0x11, 0x01])) == bytes([0x51, 0x01])
    time.sleep(SAVE_AND_BOOT_S)   # the ECU finishes the DTC save before it resets
    assert DTC_PEER_TIMEOUT in dtcs(hil, DTC_ST_CONFIRMED)


def test_clear_dtc(hil, peer):
    lose_heartbeat_into_limp(hil, peer)
    time.sleep(0.2)
    peer.resume()
    assert hil.wait_for_event(EcuState.NORMAL, LIMP_HEAL_S + TIMING_WINDOW_S) is not None
    assert hil.uds(bytes([0x14, 0xFF, 0xFF, 0xFF])) == bytes([0x54])
    assert hil.uds(bytes([0x19, 0x02, 0x0D])) == bytes([0x59, 0x02, 0x0D])


@pytest.mark.parametrize("request_hex, expected_hex", [
    ("22 FF FF", "7F 22 31"),   # unknown DID
    ("11 01", "7F 11 7F"),      # reset not allowed in the default session
    ("10 05", "7F 10 12"),      # unsupported session
    ("3E", "7F 3E 13"),         # missing sub-function
])
def test_nrcs(hil, peer, request_hex, expected_hex):
    assert hil.uds(bytes.fromhex(request_hex)) == bytes.fromhex(expected_hex)


def test_functional_request_suppresses_negative_response(hil, peer):
    assert hil.uds(bytes.fromhex("22 FF FF"), functional=True, timeout=0.2) == b""


@pytest.mark.manual
def test_busoff_recovery(hil, peer):
    before = hil.uds(bytes([0x22, 0x01, 0x01]))
    input("Short CAN_H to CAN_L for about 1 s, remove the short, then press Enter... ")
    assert hil.read_status(timeout=1.0) is not None, "status frames did not resume"
    after = hil.uds(bytes([0x22, 0x01, 0x01]))
    assert after[:3] == bytes([0x62, 0x01, 0x01])
    assert after[-1] == before[-1] + 1   # last byte: bus-off count


@pytest.mark.manual
def test_soak_10min(hil, peer):
    end = time.time() + SOAK_S
    rng = random.Random(1)
    while time.time() < end:
        time.sleep(rng.uniform(5, 20))
        if rng.random() < 0.3:
            peer.stop_hb()
            time.sleep(rng.uniform(0.1, 0.5))
            peer.resume()
    peer.resume()
    hwm = parse_did_u16_list(hil.uds(bytes([0x22, 0x01, 0x02])), 0x0102)
    max_exec = parse_did_u16_list(hil.uds(bytes([0x22, 0x01, 0x03])), 0x0103)
    RESULTS.mkdir(parents=True, exist_ok=True)
    (RESULTS / "soak.json").write_text(json.dumps({"stack_hwm_words": hwm, "max_exec_us": max_exec}, indent=2))
    assert all(words > STACK_MARGIN_WORDS for words in hwm)
    assert all(us <= budget for us, budget in zip(max_exec, TASK_BUDGET_US))
