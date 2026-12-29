#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""c5_reference.py -- rewrite two parts of docs/chips/esp32c5.md: Appendix D (every writable BTBB and BTMAC word) from the raw files in
docs/reference and Table 4-7 of the document, and the listing of Section 6.6 from examples/bare-radio. Run it after any of them changes."""
import re
R = "docs/reference/"
rows = lambda name: open(R + name).read().splitlines()
doc = open("docs/chips/esp32c5.md").read()

# baseband: default and writable bits (E199), effect of all ones, zeros, inverted on receive (E250) and transmit (E252)
bb = {}; val = {}
for l in rows("e199-c5-bt-block.txt"):
    t = l.split()
    if t[:1] == ["PAGEW"]: val[int(t[1], 16) - 0x600a2000] = int(t[2], 16)
    if t[:1] == ["MASK"] and int(t[7], 16):
        o = int(t[1], 16) - 0x600a2000
        if o < 0x200 or 0x800 <= o < 0xa00 or 0xc00 <= o < 0xd00: bb[o] = int(t[7], 16)
rx, tx = {}, {}
for name, hit, out in (("e250-c5-baseband-probes.txt", r"packets 0 of", rx), ("e252-c5-sniffer.txt", r" 0 good", tx)):
    for l in rows(name):
        m = re.match(r"\+0x(\w+) <- (\w+) \(default (\w+)\):(.*)", l)
        if m and re.search(hit, m[4]):
            o, v, d = (int(m[i], 16) for i in (1, 2, 3)); w = bb[o]
            assert d == val.get(o, 0), hex(o)
            out.setdefault(o, []).append("ones" if v == d | w else "zeros" if v == d & ~w else "inverted")
twice = {0, 4, 0xc, 0x20, 0x38, 0x3c, 0x60, 0x64}   # seen in both runs of E250
better = {0x82c: "0", 0x844: "0x1FFFFFFF", 0x8a0: "0x3FFFFFFF", 0x8a8: "0x0001FFFF"}
def effect(o):
    e = []
    if o in rx: e.append(f"receive stops ({', '.join(rx[o])}{'' if o in twice else '; seen once'})")
    if o in tx: e.append(f"transmit stops ({', '.join(tx[o])})")
    if o in better: e.append(f"**`{better[o]}`: weak senders are received** (Section 3.4)")
    return "; ".join(e) or "none seen"

# MAC: default and writable bits (E213), function from Table 4-7
mac = {}
for l in rows("e213-c5-bt-mac-table.txt"):
    t = l.split()
    if t[:1] == ["MACW"] and int(t[4], 16): mac[int(t[1], 16)] = (int(t[2], 16), int(t[4], 16))
known = {}
for l in doc.split("**Table 4-7")[1].split("\n\n")[1].splitlines()[2:]:
    c = [x.strip() for x in l.strip("|").split("|")]
    o = [int(x, 16) for x in re.findall(r"`\+0x(\w+)`", c[0])]
    for a in (range(o[0], o[1] + 1, 4) if ".." in c[0] else o): known[a] = f"{c[3]} ({c[4]})"
known.update({0x640: "Device address filter enables (4.8)", 0x730: "Direction bit of the nonce (4.9)", 0x100: "Event: Ready (4.1)", 0x104: "Event: Address (4.1)", 0x10c: "Event: End (4.1)", 0x110: "Event: Disabled (4.1)", 0x304: "Interrupt enable set (4.1)",
    0x830: "[19:0] transmit buffer address (4.3)", 0x834: "[19:0] receive buffer address (4.3)", 0x844: "[31:20] buffer megabyte, both directions (4.3)"})
def function(o):
    if o in known: return known[o]
    if 0x600 <= o < 0x640: return "INFERRED: address list, eight entries"
    if 0x9a0 <= o < 0x9d0: return "INFERRED: six timed entries"
    if o == 0x990: return "[26:16] show in `+0xA90[30:20]`; no effect seen"
    if o == 0xffc: return "Date-like word"
    return "no effect seen"
h = lambda v: f"`0x{v:08X}`"
out = [f"""Every word with writable bits, after the block's reset bits. Written by `tools/c5_reference.py` from the raw files.

### D.1 BTBB, {len(bb)} words

"Effect" is what happened when all writable bits were set to ones, to zeros, or inverted, one word at a time: whether packets were
still received (E250) and still sent (E252). "None seen" is not proof that a word does nothing: other values, single
bits and small changes in quality were not tried. Do not change a word marked "stops" without a reason.

**Table D-1: BTBB words**

| Offset | Reset | Writable bits | Effect |
|---|---|---|---|"""]
out += [f"| `+0x{o:03X}` | {h(val.get(o, 0))} | {h(w)} | {effect(o)} |" for o, w in sorted(bb.items())]
out += [f"""
### D.2 BTMAC, {len(mac)} words

"No effect seen" means: each bit toggled before a start command changed no event (E214), and the whole word inverted changed neither
the packet's timing (E215) nor its first 8 bytes on air (E216). For receive, each
word was inverted while waiting for a first packet, and only `+0x530` made one arrive (E217). On a working link every word was set to ones, zeros and
inverted in both directions (E256): only words with a function in this table changed anything.

**Table D-2: BTMAC words**

| Offset | Reset | Writable bits | Function (section) |
|---|---|---|---|"""]
out += [f"| `+0x{o:03X}` | {h(d)} | {h(w)} | {function(o)} |" for o, (d, w) in sorted(mac.items())]
code = open("examples/bare-radio/main/main.c").read()
doc = re.sub(r"(tools/c5_reference.py -->\n```c\n).*?```", lambda m: m[1] + code + "```", doc, flags=re.S)
head = "## Appendix D: Every writable register\n"
open("docs/chips/esp32c5.md", "w").write(doc.split(head)[0].rstrip("\n") + "\n\n" + head + "\n" + "\n".join(out) + "\n")
named = sum(o in known for o in mac); print(len(bb), "BTBB;", len(rx), "stop receive,", len(tx), "stop transmit;", len(mac), "BTMAC,", named, "with a function")
