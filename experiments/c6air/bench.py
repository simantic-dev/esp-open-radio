# SPDX-License-Identifier: MIT
"""RAM-only S3 or C5 test advertiser and C6 receiver. Dedicated idle UART0 (C6) and USB (reference)."""
import argparse
import hashlib
import time
from contextlib import contextmanager
from pathlib import Path


def crc24(data, seed=0x555555):
    """E263. First bit in bit 23, as at BTMAC+0x40c."""
    reg = seed
    for b in data:
        for i in range(8):
            feedback = ((reg >> 23) ^ (b >> i)) & 1
            reg = ((reg << 1) & 0xffffff) ^ (0x65b if feedback else 0)
    return reg


def read(port, key, timeout=3):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        line = port.readline().decode(errors="replace").strip()
        if line.startswith(("FAIL", "E (", "Guru", "assert failed")):
            raise RuntimeError(line)
        if line.startswith(key):
            return line
    raise TimeoutError(key)


@contextmanager
def board(port, expected, mode):
    import esptool.cmds

    tx = mode in ("tx", "s3")
    image = Path("build") / mode / "c6air.bin"
    model = {"tx": "ESP32-C5", "s3": "ESP32-S3"}.get(mode, "ESP32-C6")
    chip = esptool.get_default_connected_device([port], port=port, connect_attempts=3,
                                                initial_baud=115200, chip="auto")
    try:
        if chip.CHIP_NAME != model or chip.read_mac() != tuple(bytes.fromhex(expected.replace(":", ""))):
            raise ValueError("wrong board")
        print("image", mode, chip.get_chip_description(), hashlib.sha256(image.read_bytes()).hexdigest(), flush=True)
        if not tx:
            chip.change_baud(921600)
        esptool.cmds.load_ram(chip, argparse.Namespace(filename=str(image)))
        uart = chip._port
        uart.baudrate = 115200
        uart.timeout = 0.15
        time.sleep(0.9)
        uart.write(b"\nid\n")
        identity = read(uart, "ID ")
        print(identity, flush=True)
        label = mode if mode in ("noinit", "open", "center", "pair", "reference", "gate", "gate_ref") else "phy"
        if identity != f"ID {model.lower().replace('-', '')} {label}":
            raise ValueError("wrong build")
        yield uart
    finally:
        try:
            if tx:
                chip.hard_reset()
            else:
                chip.hard_reset(uses_usb=False)
        finally:
            chip._port.close()


def check_packet(line, channel, tag):
    _, ch, payload, crc, level, valid = line.split()
    data = bytes.fromhex(payload)
    prefix = bytes.fromhex("42110601c6eeffc00201060708") + b"OR6-" + tag.encode()
    if (int(ch) != channel or data[:-1] != prefix or not 65 <= data[-1] <= 88
            or crc24(data) != int(crc, 16) or valid != "1"):
        raise ValueError(f"packet validation failed {line}")
    return chr(data[-1]), int(level)


def trial(tx, rx, source, channel, tag, command="air"):
    print("arm", source, channel, tag, flush=True)
    detune = command == "off"
    print("command", command, flush=True)
    print("receiver_MHz", {37: 2402, 38: 2426, 39: 2480}[channel] + 2 * detune, flush=True)
    rx.write(f"{command} {channel}{tag}\n".encode())
    time.sleep(0.025)
    if source:
        tx.write(f"air {source}{tag}\n".encode())
    hits = {}
    for _ in range(46):
        line = read(rx, ("P ", "RX ", "SET ", "END ", "ACK "))
        print(line, flush=True)
        if line.startswith(("SET ", "END ", "ACK ")):
            continue
        if line.startswith("RX "):
            break
        seq, level = check_packet(line, channel, tag)
        if seq in hits:
            raise ValueError("duplicate sequence")
        hits[seq] = level
    else:
        raise RuntimeError("missing RX result")
    if command == "bit" and read(rx, "RESTORED ") != "RESTORED bit25":
        raise ValueError("channel control restore")
    if source and read(tx, "TX ") != f"TX {source} {tag} 24":
        raise RuntimeError("transmission count")
    result = line.split()
    if result[1:3] != [str(channel), tag] or int(result[-1]) != len(hits):
        raise ValueError("RX count mismatch")
    if (source != channel or detune) and hits:
        raise ValueError("matched wrong channel")
    print("checked", source, channel, tag, len(hits), "".join(hits) or "-", flush=True)
    return len(hits)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("c6", "mac6", "peer", "peer_mac"):
        parser.add_argument(name)
    parser.add_argument("mode", choices=["rx", "noinit", "open", "center"])
    parser.add_argument("--source", choices=("s3", "tx"), default="s3")
    parser.add_argument("--reverse", action="store_true")
    controls = parser.add_mutually_exclusive_group()
    controls.add_argument("--bit25", action="store_true", help="Clear and restore the channel control")
    controls.add_argument("--tune", action="store_true", help="Change only the receive frequency")
    args = parser.parse_args()
    if (args.tune or args.bit25) and args.mode != "rx":
        parser.error("control requires initialized RX")
    with board(args.c6, args.mac6, args.mode) as rx, board(args.peer, args.peer_mac, args.source) as tx:
        pairs = [(0, 37), (37, 37), (37, 38), (38, 38), (39, 39), (39, 37), (0, 39)]
        if args.mode in ("open", "center"):
            pairs = [(0, 37), (37, 37), (37, 38), (38, 38), (0, 38)]
        if args.tune or args.bit25:
            pairs = [(37, 37)] * 3 + [(38, 38)] * 3
        for i, (source, channel) in enumerate(reversed(pairs) if args.reverse else pairs):
            cmd = "bit" if args.bit25 else "off" if args.tune else "air"
            trial(tx, rx, source, channel, chr(65 + i + (7 if args.reverse else 0)), cmd if i % 3 == 1 else "air")
    print("reset both")


if __name__ == "__main__":
    main()
