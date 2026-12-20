"""Fixtures for the HIL suite (test_hil.py).

The CAN libraries are imported inside the fixtures, so test_protocol.py still runs
in CI with only pytest installed. Without a reachable bus the HIL tests are skipped.
"""
import pytest

RECOVER_TO_NORMAL_S = 10.0   # SAFE_OFF -> LIMP (5 s) -> NORMAL (2 s), plus margin


def pytest_addoption(parser):
    parser.addoption("--channel", default="can0", help="CAN channel of the tester")
    parser.addoption("--interface", default="socketcan", help="python-can interface")
    parser.addoption("--manual", action="store_true", help="also run tests that need an operator")


def pytest_configure(config):
    config.addinivalue_line("markers", "manual: needs an operator at the bench (run with --manual)")


def pytest_collection_modifyitems(config, items):
    if config.getoption("--manual"):
        return
    skip = pytest.mark.skip(reason="needs --manual")
    for item in items:
        if "manual" in item.keywords:
            item.add_marker(skip)


@pytest.fixture(scope="session")
def hil(request):
    import can
    from hil_lib import open_bus
    try:
        tester = open_bus(request.config.getoption("--channel"), request.config.getoption("--interface"))
    except (OSError, can.CanError, ValueError) as error:
        pytest.skip(f"no CAN bus: {error}")
    yield tester
    tester.close()


@pytest.fixture
def peer(hil):
    from hil_lib import Peer
    node = Peer(hil).start()
    node.set_setpoint(0)
    yield node
    node.close()


@pytest.fixture(autouse=True)
def ecu_in_normal(request):
    """Before every HIL test: healthy peer, ECU in NORMAL, default session, no DTCs."""
    if "hil" not in request.fixturenames:
        yield
        return
    from protocol import EcuState
    tester = request.getfixturevalue("hil")
    node = request.getfixturevalue("peer")
    node.resume()
    if tester.wait_for_state(EcuState.NORMAL, RECOVER_TO_NORMAL_S) is None:
        pytest.fail("ECU did not reach NORMAL with a healthy peer")
    assert tester.uds(bytes([0x10, 0x01]))[:2] == bytes([0x50, 0x01])
    assert tester.uds(bytes([0x14, 0xFF, 0xFF, 0xFF])) == bytes([0x54])
    tester.flush_status()
    yield
