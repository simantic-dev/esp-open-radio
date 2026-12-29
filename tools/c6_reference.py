#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""c6_reference.py -- rewrite two parts of docs/chips/esp32c6.md: Appendix D (every writable BTBB and BTMAC word) from the raw files in docs/reference and
Table 4-7 of the document, and the listing of Section 6.6 from examples/bare-radio without its ESP32-C5 branches. Run it after any of them changes."""
import re
P = "docs/chips/esp32c6.md"; doc = open(P).read()
def table(name): return {int(t[1], 16): (int(t[2], 16), int(t[4], 16)) for t in map(str.split, open("docs/reference/" + name)) if t[:1] == ["MACW"] and int(t[4], 16)}
bb = {o: v for o, v in table("e253-c6-bt-baseband-table.txt").items() if o < 0x200 or 0x800 <= o < 0x900 or 0xc00 <= o < 0xcfc}
mac = table("e262-c6-bt-mac-table.txt")

# E263: every word set to ones, zeros, inverted on a working link; "stops" is at most 2 of 12 packets good, "fewer" 3 to 9
seen = {}; part = None
for l in open("docs/reference/e263-c6-words.txt"):
    if l.startswith("# e263_c6_words.py"): part = tuple(l.split()[2:4])
    m = re.match(r"\+0x(\w+) (ones|zeros|inverted) .*?: good (\d+)", l)
    if m and part and part[0] == "bb" and int(m[3]) < 10: seen.setdefault((int(m[1], 16), part[1], "stops" if int(m[3]) < 3 else "gets worse"), []).append(m[2])
known = {0x008: "**[19] = 0: transmit** (3.3)", 0x00c: "**[29:24] = `0x3E`: receive** (3.3)", 0x050: "**[9] = 0: receive right after a transmit** (3.3)",
         0x8c8: "**[31:16] = 0: weak senders** (3.3)", 0x8c0: "[9], [7:5]: weak packets are noticed (3.4)"}
def effect(o):
    e = [known[o]] if o in known else []
    for way, name in (("rx", "receive"), ("tx", "transmit")):
        for how in ("stops", "gets worse"):
            if (o, way, how) in seen: e.append(f"{name} {how} ({', '.join(seen[o, way, how])})")
    return "; ".join(e) or "none seen"

func = {}
for l in doc.split("**Table 4-7")[1].split("\n\n")[1].splitlines()[2:]:
    c = [x.strip() for x in l.strip("|").split("|")]
    o = [int(x, 16) for x in re.findall(r"`\+0x(\w+)`", c[0])]
    for a in (range(o[0], o[1] + 1, 4) if ".." in c[0] else o): func[a] = f"{c[3]} ({c[4]})"
func.update({0x100: "Event: Ready (4.1)", 0x104: "Event: Address (4.1)", 0x10c: "Event: End (4.1)", 0x110: "Event: Disabled (4.1)", 0x304: "Interrupt enable set (4.1)", 0x51c: "Access address 0, low 24 bits (4.3)",
    0x524: "Access addresses 0 to 3, top bytes (4.3, 4.7)", 0x528: "Access addresses 4 to 7, top bytes (4.7)", 0x640: "Device address filter enables (4.8)", 0x730: "Direction bit of the nonce (4.9)",
    0x830: "[19:0] transmit buffer address (4.3)", 0x834: "[19:0] receive buffer address (4.3)", 0x844: "[31:20] buffer megabyte, both directions (4.3)", 0xffc: "Date-like word"})
h = lambda v: f"`0x{v:08X}`"
out = [f"""Every word with writable bits, after the block's reset bits. Written by `tools/c6_reference.py` from the raw files.

### D.1 BTBB, {len(bb)} words

"Effect" is what happened on a working link when all writable bits of one word were set to ones, to zeros, or inverted (E263): "stops" is at most 2 of 12 packets
received, "gets worse" 3 to 9. "None seen" is not proof that a word does nothing: other values, single bits and weak senders were not tried. Do not change a
word marked "stops" without a reason.

**Table D-1: BTBB words**

| Offset | Reset | Writable bits | Effect |
|---|---|---|---|""", *(f"| `+0x{o:03X}` | {h(d)} | {h(w)} | {effect(o)} |" for o, (d, w) in sorted(bb.items())), f"""
### D.2 BTMAC, {len(mac)} words

"No effect seen" means: each bit toggled before a start command changed no event, and the whole word set to ones, zeros and inverted on a working link changed
no packet in either direction (E263).

**Table D-2: BTMAC words**

| Offset | Reset | Writable bits | Function (section) |
|---|---|---|---|""", *(f"| `+0x{o:03X}` | {h(d)} | {h(w)} | {func.get(o, 'no effect seen')} |" for o, (d, w) in sorted(mac.items()))]
code = open("examples/bare-radio/main/main.c").read()
code = re.sub(r"#if CONFIG_IDF_TARGET_ESP32C5\n.*?#else\n(.*?)#endif\n", r"\1", code, flags=re.S); assert "ESP32C5" not in code
doc = re.sub(r"(tools/c6_reference.py -->\n```c\n).*?```", lambda m: m[1] + code + "```", doc, flags=re.S)
head = "## Appendix D: Every writable register\n"
open(P, "w").write(doc.split(head)[0].rstrip("\n") + "\n\n" + head + "\n" + "\n".join(out) + "\n")
print(len(bb), "BTBB;", len({o for o, w, k in seen if w == "rx" and k == "stops"}), "stop receive,", len({o for o, w, k in seen if w == "tx" and k == "stops"}), "stop transmit;", len(mac), "BTMAC,", sum(o in func for o in mac), "with a function")
