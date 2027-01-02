# SPDX-License-Identifier: MIT
"""Passive C6 channel controls. Use a dedicated board with known identity."""
import argparse

from bench import board, read


def run(port, expected, order, reference=False):
    with board(port, expected, "reference" if reference else "pair") as rx:
        rx.write((order + "\n").encode())
        for _ in range(80):
            line = read(rx, ("REF ", "POWER ", "MASK ", "OBS ", "COMPLETE"))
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
    args = parser.parse_args()
    run(args.port, args.expected, args.order, args.reference)
