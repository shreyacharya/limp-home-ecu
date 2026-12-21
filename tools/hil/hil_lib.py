"""Bus access for the HIL suite: a simulated peer node, ECU_STATUS capture and UDS requests.

One python-can bus is shared through a can.Notifier: a listener queues every
ECU_STATUS frame with its receive timestamp, and each UDS request runs on its own
ISO-TP stack (CAN-FD, 64-byte frames, bit-rate switch) attached to the same notifier.
"""
import queue
import threading
import time
from dataclasses import dataclass

import can
import isotp

from protocol import (NEGATIVE_RESPONSE, EcuState, EcuStatus, decode_status, encode_peer_hb,
                      encode_setpoint)

PEER_HB_ID = 0x080
STATUS_ID = 0x100
SETPOINT_ID = 0x200
UDS_FUNCTIONAL_ID = 0x7DF
UDS_PHYSICAL_ID = 0x7E0
UDS_RESPONSE_ID = 0x7E8

PEER_PERIOD_S = 0.100
P2_S = 0.050
P2_STAR_S = 5.0
RESPONSE_PENDING = 0x78
TESTER_MARGIN_S = 0.150   # bus and host scheduling on top of P2


@dataclass
class TimedStatus:
    """One ECU_STATUS frame and the time it was received (time.time() scale)."""
    time: float
    status: EcuStatus


class _StatusListener(can.Listener):
    def __init__(self):
        self.frames = queue.Queue()

    def on_message_received(self, msg):
        if msg.arbitration_id == STATUS_ID and not msg.is_error_frame:
            self.frames.put(TimedStatus(msg.timestamp, decode_status(bytes(msg.data))))


class Hil:
    """The tester side of the bus."""

    def __init__(self, bus: can.BusABC):
        self.bus = bus
        self._status = _StatusListener()
        self.notifier = can.Notifier(bus, [self._status])

    def close(self):
        self.notifier.stop()
        self.bus.shutdown()

    def flush_status(self):
        """Forget the status frames received so far."""
        while not self._status.frames.empty():
            self._status.frames.get_nowait()

    def read_status(self, timeout: float = 0.1):
        """The next ECU_STATUS frame, or None within @p timeout seconds."""
        try:
            return self._status.frames.get(timeout=timeout)
        except queue.Empty:
            return None

    def wait_for(self, predicate, timeout: float):
        """The first status frame for which predicate(status) is true, or None."""
        deadline = time.time() + timeout
        while (remaining := deadline - time.time()) > 0:
            timed = self.read_status(remaining)
            if timed is not None and predicate(timed.status):
                return timed
        return None

    def wait_for_state(self, state: EcuState, timeout: float):
        return self.wait_for(lambda s: s.state == state, timeout)

    def uds(self, request: bytes, functional: bool = False, timeout: float = 2.0) -> bytes:
        """Send one request; return the final response (b"" when none arrives).

        Response-pending (7F xx 78) answers are skipped, waiting up to P2* for the next one.
        """
        address = isotp.Address(isotp.AddressingMode.Normal_11bits,
                                txid=UDS_FUNCTIONAL_ID if functional else UDS_PHYSICAL_ID,
                                rxid=UDS_RESPONSE_ID)
        params = {"tx_data_length": 64, "can_fd": True, "bitrate_switch": True,
                  "tx_padding": 0xCC, "blocking_send": True}
        stack = isotp.NotifierBasedCanStack(self.bus, self.notifier, address=address, params=params)
        stack.start()
        try:
            stack.send(request)
            wait = timeout
            while True:
                response = stack.recv(block=True, timeout=wait)
                if response is None:
                    return b""
                response = bytes(response)
                if not _is_pending(response, request):
                    return response
                wait = P2_STAR_S + TESTER_MARGIN_S
        finally:
            stack.stop()


def _is_pending(response: bytes, request: bytes) -> bool:
    return (len(response) == 3 and response[0] == NEGATIVE_RESPONSE and response[1] == request[0]
            and response[2] == RESPONSE_PENDING)


def open_bus(channel: str = "can0", interface: str = "socketcan") -> Hil:
    """Open a CAN-FD bus (500 kbit/s / 2 Mbit/s is configured on the interface itself)."""
    return Hil(can.Bus(channel=channel, interface=interface, fd=True))


class Peer:
    """Simulated peer node: PEER_HB every 100 ms, CMD_SETPOINT on demand.

    stop_hb() stops the heartbeat, freeze_hb() keeps sending with a frozen counter,
    resume() restarts normal heartbeats at once and returns the time of the first one.
    """

    def __init__(self, hil: Hil):
        self._bus = hil.bus
        self._lock = threading.Lock()
        self._counter = 0
        self._sending = True
        self._frozen = False
        self._setpoint_counter = 0
        self.last_hb_time = 0.0
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, name="peer", daemon=True)

    def start(self):
        self._thread.start()
        return self

    def close(self):
        self._stop.set()
        self._thread.join(timeout=1.0)

    def _send(self, arbitration_id: int, data: bytes):
        self._bus.send(can.Message(arbitration_id=arbitration_id, data=data, is_extended_id=False,
                                   is_fd=False))

    def _send_hb_locked(self):
        if not self._frozen:
            self._counter = (self._counter + 1) & 0xFF
        self._send(PEER_HB_ID, encode_peer_hb(self._counter))
        self.last_hb_time = time.time()

    def _run(self):
        next_time = time.monotonic()
        while not self._stop.is_set():
            with self._lock:
                if self._sending:
                    self._send_hb_locked()
            next_time += PEER_PERIOD_S
            self._stop.wait(max(0.0, next_time - time.monotonic()))

    def stop_hb(self) -> float:
        """Stop the heartbeat; return the time of the last one sent."""
        with self._lock:
            self._sending = False
            return self.last_hb_time

    def freeze_hb(self) -> float:
        """Keep sending, with the counter frozen; return the time of the last fresh heartbeat."""
        with self._lock:
            self._frozen = True
            return self.last_hb_time

    def resume(self) -> float:
        """Normal heartbeats again, the first one right now; return its time."""
        with self._lock:
            self._sending = True
            self._frozen = False
            self._send_hb_locked()
            return self.last_hb_time

    def set_setpoint(self, setpoint_pm: int):
        with self._lock:
            self._setpoint_counter = (self._setpoint_counter + 1) & 0xFF
            self._send(SETPOINT_ID, encode_setpoint(setpoint_pm, self._setpoint_counter))
