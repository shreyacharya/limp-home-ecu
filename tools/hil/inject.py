"""Manual fault injection from the command line.

    python inject.py peer                 # run a healthy peer until Ctrl+C
    python inject.py stop-hb              # peer for 2 s, then stop the heartbeat
    python inject.py freeze-hb            # peer for 2 s, then freeze the counter
    python inject.py bad-setpoint         # peer with setpoint 1500 (implausible)
    python inject.py uds 22 F1 90         # one UDS request, print the response
"""
import argparse
import time

from hil_lib import Peer, open_bus

HEALTHY_LEAD_S = 2.0


def run_peer(hil, action: str):
    peer = Peer(hil).start()
    try:
        if action == "bad-setpoint":
            peer.set_setpoint(1500)
        elif action in ("stop-hb", "freeze-hb"):
            time.sleep(HEALTHY_LEAD_S)
            (peer.stop_hb if action == "stop-hb" else peer.freeze_hb)()
            print(f"{action}: done, watching status (Ctrl+C to quit)")
        while True:
            timed = hil.read_status(timeout=1.0)
            if timed is not None:
                s = timed.status
                print(f"state={s.state.name:<8} output={s.output_pm:4}  tec={s.tec} rec={s.rec} "
                      f"busoff={s.busoff_count} dtcs={s.dtc_confirmed}")
                time.sleep(0.5)
    except KeyboardInterrupt:
        pass
    finally:
        peer.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("action", choices=["peer", "stop-hb", "freeze-hb", "bad-setpoint", "uds"])
    parser.add_argument("request", nargs="*", help="UDS request bytes in hex (for 'uds')")
    parser.add_argument("--channel", default="can0")
    parser.add_argument("--interface", default="socketcan")
    parser.add_argument("--functional", action="store_true", help="send the UDS request on 0x7DF")
    args = parser.parse_args()

    hil = open_bus(args.channel, args.interface)
    try:
        if args.action == "uds":
            request = bytes.fromhex("".join(args.request))
            response = hil.uds(request, functional=args.functional)
            print(response.hex(" ").upper() if response else "(no response)")
        else:
            run_peer(hil, args.action)
    finally:
        hil.close()


if __name__ == "__main__":
    main()
