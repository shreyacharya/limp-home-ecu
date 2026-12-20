"""Pure decoders for the ECU's CAN messages and UDS responses.

No CAN library is imported here, so these helpers are unit-tested in CI
without hardware. Byte layouts follow the design spec:
CAN signals are little-endian, UDS DID values are big-endian.
"""
from dataclasses import dataclass, field
from enum import IntEnum

TASK_COUNT = 6
ECU_STATUS_LEN = 64
NEGATIVE_RESPONSE = 0x7F


class EcuState(IntEnum):
    NORMAL = 0
    LIMP = 1
    SAFE_OFF = 2


@dataclass
class EcuStatus:
    """Decoded ECU_STATUS frame (ID 0x100)."""
    state: EcuState
    counter: int
    output_pm: int
    setpoint_pm: int
    tec: int
    rec: int
    busoff_count: int
    dtc_confirmed: int
    max_exec_us: list = field(default_factory=list)
    stack_hwm: list = field(default_factory=list)


def _u16_le(data: bytes, offset: int) -> int:
    return int.from_bytes(data[offset:offset + 2], "little")


def decode_status(data: bytes) -> EcuStatus:
    """Decode the 64-byte ECU_STATUS payload."""
    if len(data) < ECU_STATUS_LEN:
        raise ValueError(f"ECU_STATUS needs {ECU_STATUS_LEN} bytes, got {len(data)}")
    task_stats = [data[10 + 4 * task: 14 + 4 * task] for task in range(TASK_COUNT)]
    return EcuStatus(
        state=EcuState(data[0]),
        counter=data[1],
        output_pm=_u16_le(data, 2),
        setpoint_pm=_u16_le(data, 4),
        tec=data[6],
        rec=data[7],
        busoff_count=data[8],
        dtc_confirmed=data[9],
        max_exec_us=[_u16_le(stats, 0) for stats in task_stats],
        stack_hwm=[_u16_le(stats, 2) for stats in task_stats],
    )


def parse_negative(response: bytes):
    """(sid, nrc) for a negative response, None for a positive one."""
    if len(response) >= 3 and response[0] == NEGATIVE_RESPONSE:
        return response[1], response[2]
    return None


def parse_19_02(response: bytes) -> list:
    """[(dtc_code, status), ...] from a 0x19 0x02 response."""
    if len(response) < 3 or response[0] != 0x59 or response[1] != 0x02:
        raise ValueError(f"not a 19 02 positive response: {response.hex(' ')}")
    records = response[3:]
    return [
        (int.from_bytes(records[i:i + 3], "big"), records[i + 3])
        for i in range(0, len(records) - 3, 4)
    ]


def parse_did_u16_list(response: bytes, did: int) -> list:
    """Big-endian u16 values of one DID from a 0x22 response."""
    expected_header = bytes([0x62, did >> 8, did & 0xFF])
    if response[:3] != expected_header:
        raise ValueError(f"not a 22 {did:04X} response: {response.hex(' ')}")
    values = response[3:]
    return [int.from_bytes(values[i:i + 2], "big") for i in range(0, len(values) - 1, 2)]


PEER_FRAME_LEN = 8


def encode_peer_hb(counter: int) -> bytes:
    """PEER_HB (0x080): classic 8 bytes, b0 rolling counter, b1 peer status (0 = ok)."""
    return bytes([counter & 0xFF]) + bytes(PEER_FRAME_LEN - 1)


def encode_setpoint(setpoint_pm: int, counter: int = 0) -> bytes:
    """CMD_SETPOINT (0x200): b0-1 setpoint in per mille (little-endian), b2 counter.

    Values above 1000 are sent unchanged: the ECU must flag them as implausible.
    """
    payload = (setpoint_pm & 0xFFFF).to_bytes(2, "little") + bytes([counter & 0xFF])
    return payload + bytes(PEER_FRAME_LEN - len(payload))


SNAPSHOT_HEADER_LEN = 6        # 59 04, DTC (3 bytes), status
SNAPSHOT_RECORD_HEADER = 4     # record number, DID count, DID 0x0200
FREEZE_FRAME_LEN = 12


@dataclass
class Snapshot:
    """Freeze frame from a 0x19 0x04 response (record 1, DID 0x0200, little-endian fields)."""
    dtc: int
    status: int
    timestamp_ms: int
    ecu_state: EcuState
    setpoint_pm: int
    output_pm: int
    tec: int
    rec: int
    busoff_count: int


def parse_19_04(response: bytes):
    """The freeze frame of a 0x19 0x04 response, or None if the DTC has no snapshot."""
    if len(response) < SNAPSHOT_HEADER_LEN or response[0] != 0x59 or response[1] != 0x04:
        raise ValueError(f"not a 19 04 positive response: {response.hex(' ')}")
    if len(response) < SNAPSHOT_HEADER_LEN + SNAPSHOT_RECORD_HEADER + FREEZE_FRAME_LEN:
        return None
    ff = response[SNAPSHOT_HEADER_LEN + SNAPSHOT_RECORD_HEADER:]
    return Snapshot(
        dtc=int.from_bytes(response[2:5], "big"),
        status=response[5],
        timestamp_ms=int.from_bytes(ff[0:4], "little"),
        ecu_state=EcuState(ff[4]),
        setpoint_pm=_u16_le(ff, 5),
        output_pm=_u16_le(ff, 7),
        tec=ff[9],
        rec=ff[10],
        busoff_count=ff[11],
    )


ECU_EVENT_MIN_LEN = 8


@dataclass
class EcuEvent:
    """Decoded ECU_EVENT frame (ID 0x300): one state change, stamped with the ECU's ms clock."""
    from_state: EcuState
    to_state: EcuState
    fault_bits: int
    timestamp_ms: int


def decode_event(data: bytes) -> EcuEvent:
    if len(data) < ECU_EVENT_MIN_LEN:
        raise ValueError(f"ECU_EVENT too short: {len(data)} bytes")
    return EcuEvent(EcuState(data[0]), EcuState(data[1]), data[2], int.from_bytes(data[4:8], "little"))
