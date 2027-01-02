# SPDX-License-Identifier: MIT
"""Passive C6 channel controls. Use a dedicated board with known identity."""
import argparse

from bench import board, read


def run(port, expected, order, reference=False, gate=False):
    mode = "reference" if reference else "pair"
    if gate:
        mode = "gate_ref" if reference else "gate"
    with board(port, expected, mode) as rx:
        rx.write((order + "\n").encode())
        for _ in range(320):
            line = read(rx, ("EDGE ", "FLAGS ", "TUNE ", "COUNT ", "BANK ", "BURST ", "DRIVE ", "ENTRY ", "PATH ", "REF ", "CODE ", "STEP ", "BIT ", "POWER ", "MASK ", "OBS ", "COMPLETE"))
            print(line, flush=True)
            if line == "COMPLETE":
                break
        else:
            raise RuntimeError("incomplete comparison")
    print("reset C6", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port")
    parser.add_argument("expected")
    parser.add_argument("order", choices=("forward", "reverse"))
    parser.add_argument("--reference", action="store_true", help="use the PHY-assisted control image")
    parser.add_argument("--gate", action="store_true", help="compare channel bit 23")
    probe = parser.add_mutually_exclusive_group()
    probe.add_argument("--edges", dest="probe", action="store_const", const="edges", help="time the C6 comparison event")
    probe.add_argument("--count", dest="probe", action="store_const", const="count", help="test C6 packet events after PHY startup")
    probe.add_argument("--path", dest="probe", action="store_const", const="path", help="clear selected fields after PHY startup")
    probe.add_argument("--drive", dest="probe", action="store_const", const="drive", help="drive individual bits at 0x600A00D8")
    probe.add_argument("--burst", dest="probe", action="store_const", const="burst", help="test analog master command pairs")
    args = parser.parse_args()
    if args.probe:
        if not args.gate or (args.probe in ("path", "count", "edges") and not args.reference):
            parser.error("use --gate for probes. Add --reference for --path, --count or --edges")
        args.order = args.probe + ("_reverse" if args.order == "reverse" else "")
    run(args.port, args.expected, args.order, args.reference, args.gate)
