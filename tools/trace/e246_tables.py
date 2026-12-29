#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E246: writes Appendix D of docs/chips/esp32s3-analog.md (everything after its "## Appendix D" line) from the raw files
docs/reference/e246-s3-*.txt. usage: e246_tables.py   (run from anywhere; rewrites the manual in place)
Field names are the published ones of ESP-IDF v5.4.4, components/soc/esp32s3/include/soc/regi2c_*.h."""
import re, os, collections
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."); REF = os.path.join(ROOT, "docs", "reference"); MD = os.path.join(ROOT, "docs", "chips", "esp32s3-analog.md")
def lines(name):
    p = os.path.join(REF, name); return open(p).read().splitlines() if os.path.exists(p) else []

# published fields: (block, reg) -> [(msb, lsb, name)]
PUB = collections.defaultdict(list)
def pub(block, text):
    for reg, msb, lsb, name in re.findall(r"(\d+)\[(\d+):(\d+)\] (\w+)", text): PUB[block, int(reg)].append((int(msb), int(lsb), name))
pub(0x66, "0[3:0] IR_CAL_DELAY 0[7:4] IR_CAL_CK_DIV 1[3:0] IR_CAL_EXT_CAP 1[4:4] IR_CAL_ENX_CAP 1[5:5] IR_CAL_RSTB 1[6:6] IR_CAL_START 1[7:7] IR_CAL_UNSTOP "
          "2[3:0] OC_REF_DIV 2[6:4] OC_DCHGP 2[7:7] OC_ENB_FCAL 3[7:0] OC_DIV_7_0 4[0:0] RSTB_DIV_ADC 4[1:1] MODE_HF 4[3:2] DIV_ADC 4[4:4] DIV_DAC 4[5:5] DIV_CPU "
          "4[6:6] OC_ENB_VCON 4[7:7] OC_TSCHGP 5[2:0] OC_DR1 5[6:4] OC_DR3 5[7:7] EN_USB 6[2:0] OC_DCUR 6[3:3] INC_CUR 6[5:4] OC_DHREF_SEL 6[7:6] OC_DLREF_SEL "
          "8[3:0] OR_CAL_CAP 8[4:4] OR_CAL_UDF 8[5:5] OR_CAL_OVF 8[6:6] OR_CAL_END 8[7:7] OR_LOCK 9[1:0] OC_VCO_DBIAS 9[3:2] BBADC_DELAY2 9[5:4] BBADC_DVDD "
          "9[7:6] BBADC_DREF 10[1:0] BBADC_DCUR 10[2:2] BBADC_INPUT_SHORT 10[3:3] ENT_PLL 10[5:4] DTEST 10[7:6] ENT_ADC")
pub(0x61, "0[0:0] ULP_IR_RESETB 3[0:0] ULP_O_DONE_FLAG 3[3:3] ULP_BG_O_DONE_FLAG 5[2:0] BOD_THRESHOLD 5[6:6] ULP_IR_FORCE_CODE 6[7:0] ULP_EXT_CODE")
pub(0x6d, "4[4:0] EXT_RTC_DREG 4[7:7] ENX_RTC_DREG 5[4:0] EXT_RTC_DREG_SLEEP 5[7:7] ENX_RTC_DREG_SLEEP 6[4:0] EXT_DIG_DREG 6[7:7] ENX_DIG_DREG "
          "7[4:0] EXT_DIG_DREG_SLEEP 7[7:7] ENX_DIG_DREG_SLEEP 9[7:7] OR_EN_CONT_CAL 13[2:2] XPD_RTC_REG 13[3:3] XPD_DIG_REG")
pub(0x69, "0[7:0] SAR1_INITIAL_CODE_LOW 1[3:0] SAR1_INITIAL_CODE_HIGH 2[2:0] SAR1_SAMPLE_CYCLE 2[6:4] SAR1_DREF 3[7:0] SAR2_INITIAL_CODE_LOW "
          "4[3:0] SAR2_INITIAL_CODE_HIGH 5[6:4] SAR2_DREF 6[3:0] TSENS_DAC 7[1:0] DTEST_RTC 7[2:2] ENT_TSENS 7[3:3] ENT_RTC 7[4:4] ENCAL_REF 7[5:5] SAR1_ENCAL_GND 7[7:7] SAR2_ENCAL_GND")

def effect(txt):
    """One live result line -> a short phrase."""
    if "FIRMWARE STOPS" in txt: return "firmware stops"
    if "NO SAMPLES" in txt: return "samples stop"
    if "railed +16380" in txt: return "samples at the rail"
    if "-inf dB" in txt: return "samples stop changing"
    g = lambda pat: float(re.search(pat, txt)[1]); out = []
    gi, db, mi, mq, co, l1 = g(r"gain index ([-+\d.]+)"), g(r"noise power ([-+\d.inf]+) dB"), g(r"mean I ([-+\d.]+)"), g(r"Q ([-+\d.]+)  noise"), g(r"correlation ([-+\d.]+)  gain"), g(r"lag-1 correlation ([-+\d.]+)")
    ra, rb = g(r"sd ratio ([\d.]+)"), g(r"before ([\d.]+)\)")
    if gi: out.append(f"gain index {gi:+.0f}")
    if abs(db) >= 1: out.append(f"noise {db:+.1f} dB")
    if abs(mi) >= 12 or abs(mq) >= 12: out.append(f"DC I {mi:+.0f} Q {mq:+.0f}")
    if abs(co) >= 0.05: out.append(f"I-Q correlation {co:+.2f}")
    if abs(ra - rb) >= 0.15 * rb: out.append(f"I/Q balance {rb:.2f} to {ra:.2f}")
    if abs(l1) >= 0.03: out.append(f"spectrum (lag-1 {l1:+.2f})")
    return ", ".join(out) or "small (" + re.search(r"\[([^;\]]+);", txt)[1] + ")"

def sig(e):
    """Kinds of change in a phrase, with the sign where it has one: two passes agree if they share one."""
    return set(re.findall(r"(gain index [-+]|noise [-+]|DC|I-Q correlation [-+]|I/Q balance|spectrum \(lag-1 [-+]|samples stop|firmware stops)", e))

CH1 = {}   # the same bit on channel 1
for _l in lines("e246-s3-recheck-ch1.txt"):
    _m = re.match(r"\s+(ana|fe|rf) (\S+)\[(\d+)\] inverted: (.*)", _l)
    if _m: CH1[_m[1], _m[2], int(_m[3])] = effect(_m[4] if "[" in _m[4] else _m[4] + "  [x; 4 of 4]")

def live(name):
    """{(kind, where): {bit: phrase}} and the summary lines."""
    hits, summ = collections.defaultdict(dict), []
    for l in lines(name):
        m = re.match(r"\s+HIT (ana|fe|rf) (\S+)\[(\d+)\] inverted: (.*)", l)
        if m:
            e = effect(m[4]); c = CH1.get((m[1], m[2], int(m[3])))
            hits[m[1], m[2]][int(m[3])] = e + (" (channel 14 only)" if c and not e.startswith("small") and not sig(e) & sig(c) else "")
        elif l.startswith("## ") and "bits change" in l and ", 0 no change, 0 stop the firmware, 105" not in l: summ.append(l[3:])   # the first run of block 0x61 could not read it back
    return hits, summ

def group(d):
    """{bit: phrase} -> '[3:1] phrase; [7] phrase' with runs of equal phrases joined."""
    out, ks = [], sorted(d)
    i = 0
    while i < len(ks):
        j = i
        while j + 1 < len(ks) and ks[j + 1] == ks[j] + 1 and d[ks[j + 1]] == d[ks[i]]: j += 1
        out.append((f"[{ks[j]}:{ks[i]}]" if j > i else f"[{ks[i]}]") + " " + d[ks[i]]); i = j + 1
    return "; ".join(out)

def main():
    cls, bad = {}, {}
    for l in lines("e246-s3-classify.txt"):
        m = re.match(r"\s+(\w\w)\.(\d+)\s+power-on (\w\w)  holds (\w\w)  (steady|moves alone: \S+)", l)
        if m: cls[int(m[1], 16), int(m[2])] = (m[3], int(m[4], 16), m[5])
        m = re.match(r"\s+(\w\w)\.(\d+)\s+NO ANSWER after bit (\d+) was inverted, bits below it hold (\w\w)", l)
        if m: bad[int(m[1], 16), int(m[2])] = (int(m[3]), m[4])
    rest = collections.defaultdict(dict)
    for l in lines("e246-s3-couple.txt"):
        m = re.match(r"\s+(\w\w)\.(\d+)\[(\d)\] inverted: (.*?)(?:  \(3 of 3\))?$", l)
        if m: rest[int(m[1], 16), int(m[2])][int(m[3])] = "firmware stops" if "FIRMWARE" in m[4] else "moves " + ", ".join(sorted(set(re.findall(r"(\w\w\.\d+|(?:fe|rf|bb)\+0x\w+) changes", m[4]))))
    la, sa = live("e246-s3-live-analog.txt"); lf, sf = live("e246-s3-live-front-end.txt"); lr, sr = live("e246-s3-live-rf.txt")
    o = ["## Appendix D: Every register", "",
         "Written by `tools/trace/e246_tables.py` from the raw files `docs/reference/e246-s3-*.txt`. All rows MEASURED on the board of Section 8.1.", "",
         "- **Power-on**: read in download mode straight after a reset through the UART bridge, the four analog power bits set by us.",
         "- **Holds**: mask of the bits that read back inverted after being written inverted, one at a time.",
         "- **At rest**: other registers that read differently (3 of 3) with the bit inverted, firmware running, no vendor radio call.",
         "- **Receiver live**: what the received samples do with the bit inverted alone while the vendor receive test runs on Wi-Fi channel 14",
         "  (4 of 4 against a baseline taken just before). No entry means no change that repeated. `small` means a statistic left its range by less than the thresholds of Section 8.2.",
         "  `(channel 14 only)`: the re-run on channel 1 showed no change of the same kind and sign. Block `0x61` and the RF page were not re-run.", ""]
    for b in (0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x69, 0x6a, 0x6b, 0x6d):
        regs = [r for (bb, r) in list(cls) + list(bad) if bb == b and ((bb, r) in bad or cls[bb, r][1] or cls[bb, r][0] != "00" or cls[bb, r][2] != "steady")]
        regs = [r for r in range(max(regs) + 1) if (b, r) in cls or (b, r) in bad]
        o += [f"### D.{(0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x69, 0x6a, 0x6b, 0x6d).index(b) + 1} Analog block 0x{b:02X}, {len(regs)} registers", "",
              "| Reg | Power-on | Holds | Published field | At rest | Receiver live |", "|---|---|---|---|---|---|"]
        for r in regs:
            if (b, r) in bad: po, hold = {5: "`00` (E210)", 8: "`53` (E210)"}[r], f"`{bad[b, r][1].upper()}` below bit {bad[b, r][0]}; the loader stops answering when bit [{bad[b, r][0]}] is inverted"
            else:
                po, h, st = cls[b, r]; po = f"`{po.upper()}`" + ("" if st == "steady" else ", moves alone") + (", differs from reset to reset" if (b, r) == (0x61, 4) else ""); hold = f"`{h:02X}`" if st == "steady" else "none (status)"
            f = "; ".join(f"[{m}:{l}] `{n}`" if m != l else f"[{m}] `{n}`" for m, l, n in sorted(PUB[b, r], reverse=True))
            o.append(f"| {r} | {po} | {hold} | {f} | {group(rest[b, r])} | {group(la['ana', f'{b:02x}.{r}'])} |")
        o.append("")
    words = collections.defaultdict(dict); base = None
    for l in lines("e246-s3-words.txt"):
        m = re.match(r"## (\w{8}),", l)
        if m: base = m[1]
        m = re.match(r"\s+\+(0x\w+) holds (\w{8})(.*)", l)
        if m: words[base][m[1]] = (m[2], "moves alone" if "MOVES" in m[3] else ("reads `" + re.search(r"held: (\w+)", m[3])[1].upper() + "` in bits that do not hold" if "held:" in m[3] else ""))
    for n, (base, title, lv, tag) in enumerate((("60006000", "Front end, `0x60006000`", lf, "fe"), ("6001c000", "RF block, `0x6001C000`", lr, "rf"), ("6001d000", "Block at `0x6001D000`", {}, "bb")), 12):
        o += [f"### D.{n} {title}, {len(words[base])} words", "", "Words not listed hold no bit and read zero." + (" The receiver-live column covers offsets up to `+0x3FC`." if tag == "rf" else "") + (" Not swept with the receiver live." if tag == "bb" else ""), "",
              "| Offset | Holds | Note | Receiver live |", "|---|---|---|---|"]
        for off, (h, note) in words[base].items(): o.append(f"| `+0x{int(off, 16):03X}` | `{h.upper()}` | {note} | {group(lv.get((tag, f'+{int(off, 16):#05x}'), {}))} |")
        o.append("")
    o += ["### D.15 Sweep totals", "", "| Sweep | Result |", "|---|---|"] + [f"| {s.split(':')[0]} | {s.split(': ', 1)[1]} |" for s in sa + sf + sr] + [""]
    md = open(MD).read(); i = md.index("## Appendix D: Every register"); open(MD, "w").write(md[:i] + "\n".join(o))
    print(f"appendix written: {len(o)} lines")

if __name__ == "__main__":
    assert effect("mean I +6 Q -39  noise power +1.6 dB  I/Q sd ratio 1.14 (before 1.23)  I-Q correlation -0.026  gain index +0  lag-1 correlation +0.004  railed +0  [mI mQ; 4 of 4]") == "noise +1.6 dB, DC I +6 Q -39"
    assert group({1: "a", 2: "a", 3: "a", 5: "b"}) == "[3:1] a; [5] b"
    main()
