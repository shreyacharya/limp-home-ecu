"""Unit tests for the pure decode helpers (no CAN hardware needed)."""
import pytest

from protocol import EcuState, decode_status, parse_19_02, parse_did_u16_list, parse_negative, encode_peer_hb, encode_setpoint, parse_19_04, decode_event


def ecu_status_bytes():
    """The same ECU_STATUS vector as tests/test_app_signals.c."""
    data = bytearray(64)
    data[0:10] = bytes([1, 7, 0x23, 0x01, 0xE8, 0x03, 9, 3, 2, 1])
    data[10:14] = bytes([0xB8, 0x0B, 0x40, 0x00])
    data[30:34] = bytes([0x22, 0x11, 0x44, 0x33])
    return bytes(data)


def test_decode_status_fields():
    status = decode_status(ecu_status_bytes())
    assert status.state == EcuState.LIMP
    assert status.counter == 7
    assert status.output_pm == 0x0123
    assert status.setpoint_pm == 1000
    assert (status.tec, status.rec, status.busoff_count, status.dtc_confirmed) == (9, 3, 2, 1)
    assert status.max_exec_us[0] == 0x0BB8
    assert status.stack_hwm[0] == 0x0040
    assert status.max_exec_us[5] == 0x1122
    assert status.stack_hwm[5] == 0x3344


def test_decode_status_rejects_short_frame():
    with pytest.raises(ValueError):
        decode_status(bytes(10))


def test_parse_19_02_single_dtc():
    assert parse_19_02(bytes([0x59, 0x02, 0x0D, 0xC1, 0x00, 0x00, 0x0D])) == [(0xC10000, 0x0D)]


def test_parse_19_02_no_records():
    assert parse_19_02(bytes([0x59, 0x02, 0x0D])) == []


def test_parse_19_02_rejects_negative_response():
    with pytest.raises(ValueError):
        parse_19_02(bytes([0x7F, 0x19, 0x31]))


def test_parse_did_u16_list_is_big_endian():
    response = bytes([0x62, 0x01, 0x02]) + bytes([0x01, 0x00, 0x01, 0x01, 0x01, 0x02, 0x01, 0x03, 0x01, 0x04, 0x01, 0x05])
    assert parse_did_u16_list(response, 0x0102) == [0x100, 0x101, 0x102, 0x103, 0x104, 0x105]


def test_parse_negative():
    assert parse_negative(bytes([0x7F, 0x22, 0x31])) == (0x22, 0x31)
    assert parse_negative(bytes([0x62, 0xF1, 0x90])) is None


def test_encode_peer_hb_is_classic_8_bytes_with_counter_first():
    assert encode_peer_hb(0x2A) == bytes([0x2A, 0, 0, 0, 0, 0, 0, 0])


def test_encode_peer_hb_wraps_counter():
    assert encode_peer_hb(256)[0] == 0


def test_encode_setpoint_little_endian_with_counter():
    assert encode_setpoint(800, counter=3) == bytes([0x20, 0x03, 0x03, 0, 0, 0, 0, 0])


def test_encode_setpoint_keeps_implausible_value():
    assert encode_setpoint(1500)[:2] == bytes([0xDC, 0x05])


SNAPSHOT_RESPONSE = bytes([0x59, 0x04, 0xC1, 0x00, 0x00, 0x09,      # DTC, status
                           0x01, 0x01, 0x02, 0x00,                  # record 1, one DID: 0x0200
                           0x10, 0x27, 0x00, 0x00,                  # timestamp 10000 ms (LE)
                           0x01,                                    # state LIMP
                           0x20, 0x03, 0x2C, 0x01,                  # setpoint 800, output 300
                           0x05, 0x06, 0x02])                       # tec, rec, bus-off count


def test_parse_19_04_freeze_frame_fields():
    snap = parse_19_04(SNAPSHOT_RESPONSE)
    assert snap.dtc == 0xC10000 and snap.status == 0x09
    assert snap.timestamp_ms == 10000 and snap.ecu_state == EcuState.LIMP
    assert (snap.setpoint_pm, snap.output_pm) == (800, 300)
    assert (snap.tec, snap.rec, snap.busoff_count) == (5, 6, 2)


def test_parse_19_04_without_snapshot_returns_none():
    assert parse_19_04(SNAPSHOT_RESPONSE[:6]) is None


def test_parse_19_04_rejects_negative_response():
    with pytest.raises(ValueError):
        parse_19_04(bytes([0x7F, 0x19, 0x31]))


def test_decode_event_fields():
    data = bytes([0x00, 0x01, 0x01, 0x00, 0x10, 0x27, 0x00, 0x00]) + bytes(8)
    event = decode_event(data)
    assert (event.from_state, event.to_state) == (EcuState.NORMAL, EcuState.LIMP)
    assert event.fault_bits == 0x01 and event.timestamp_ms == 10000


def test_decode_event_rejects_short_frame():
    with pytest.raises(ValueError):
        decode_event(bytes(7))
