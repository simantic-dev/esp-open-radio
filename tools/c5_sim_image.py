#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Join the ESP32-C5's boot ROM to a merged flash image: the form in which the simulator boots a C5.

usage: c5_sim_image.py ROM_ELF FLASH_BIN OUT_ELF
  ROM_ELF    esp32c5_rev100_rom.elf, published by Espressif (github.com/espressif/esp-rom-elfs) and installed with ESP-IDF
             under ~/.espressif/tools/esp-rom-elfs. It is Espressif's: do not commit it or an OUT_ELF, or upload either.
  FLASH_BIN  open.bin or ctl.bin of tools/gen2_images.sh
The ROM is copied as bytes; nothing here reads its code."""
import pathlib, struct, sys

ROM, ROM_SIZE, FLASH = 0x40000000, 0x50000, 0x30000000


def rom_bytes(elf):
    """The ROM as the chip holds it. The start values of its variables are sections outside every loaded segment; the empty
    segments give their addresses in the ROM: packed, the .data.interface ones first, then the rest, each by RAM address."""
    u = lambda fmt, at: struct.unpack_from("<" + fmt, elf, at)
    phoff, shoff = u("II", 28)
    phsize, phnum, shsize, shnum, strndx = u("5H", 42)
    segs = [u("6I", phoff + i * phsize) for i in range(phnum)]  # type, offset, vaddr, paddr, filesz, memsz
    secs = [u("6I", shoff + i * shsize) for i in range(shnum)]  # name, type, flags, addr, offset, size
    name = lambda s: elf[secs[strndx][4] + s[0]:].split(b"\0", 1)[0]
    rom = bytearray(ROM_SIZE)
    for _, kind, _, addr, off, size in secs:
        if kind == 1 and size and ROM <= addr < ROM + ROM_SIZE:
            rom[addr - ROM:addr - ROM + size] = elf[off:off + size]
    data = sorted((s for s in secs if s[1] == 1 and s[5] and name(s).startswith(b".data")),
                  key=lambda s: (not name(s).startswith(b".data.interface"), s[3]))
    given = {pa for t, _, va, pa, size, _ in segs if t == 1 and not size and not va}
    at = min(given)
    end = min(pa for t, _, _, pa, size, _ in segs if t == 1 and size and pa > at and pa >= ROM)
    ours = {at}
    for s in data:
        rom[at - ROM:at - ROM + s[5]] = elf[s[4]:s[4] + s[5]]
        at += s[5]
        ours.add(at)
    wrong = {pa for pa in given if pa < end} - ours
    if wrong or at > end:
        sys.exit("the start values are not laid out as expected: " + ", ".join(map(hex, sorted(wrong))))
    return bytes(rom)


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    rom, flash = rom_bytes(pathlib.Path(sys.argv[1]).read_bytes()), pathlib.Path(sys.argv[2]).read_bytes()
    at = 52 + 2 * 32
    out = b"\x7fELF" + bytes([1, 1, 1]) + bytes(9) + struct.pack("<HHIIIIIHHHHHH", 2, 243, 1, ROM, 52, 0, 0, 52, 32, 2, 0, 0, 0)
    for addr, flags, blob in ((ROM, 5, rom), (FLASH, 6, flash)):
        out += struct.pack("<8I", 1, at, addr, addr, len(blob), len(blob), flags, 1)
        at += len(blob)
    pathlib.Path(sys.argv[3]).write_bytes(out + rom + flash)


if __name__ == "__main__":
    main()
