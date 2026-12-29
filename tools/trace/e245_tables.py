#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""E245: print Appendix D of docs/chips/esp32c6-analog.md (every register of every analog block) from the raw files
docs/reference/e245-c6-map.txt, e245-c6-fresh-restore.txt and e245-c6-couple.txt. usage: e245_tables.py > tables.md
The field names are the published ones of ESP-IDF v5.4.4, components/soc/esp32c6/include/soc/regi2c_*.h (register, msb, lsb)."""
import re, pathlib, collections
REF = pathlib.Path(__file__).resolve().parents[2] / "docs/reference"
PUB = {   # block: (header, title, {register: [(field, msb, lsb)]})
    0x61: ("regi2c_lp_bias.h, regi2c_brownout.h", "low-power bias and brown-out detector (`I2C_ULP`, `I2C_BOD`)", {
        0: [("IR_RESETB", 0, 0), ("IR_FORCE_XPD_CK", 2, 2), ("IR_FORCE_XPD_IPH", 4, 4), ("IR_DISABLE_WATCHDOG_CK", 6, 6)], 3: [("O_DONE_FLAG", 0, 0), ("BG_O_DONE_FLAG", 3, 3)],
        4: [("OCODE", 7, 0)], 5: [("BOD_THRESHOLD", 2, 0), ("IR_FORCE_CODE", 6, 6)], 6: [("EXT_CODE", 7, 0)]}),
    0x62: (None, "synthesiser, first block", {}), 0x63: (None, "synthesiser, second block", {}),
    0x66: ("regi2c_bbpll.h", "system PLL (`I2C_BBPLL`)", {
        0: [("IR_CAL_DELAY", 3, 0), ("IR_CAL_CK_DIV", 7, 4)], 1: [("IR_CAL_EXT_CAP", 3, 0), ("IR_CAL_ENX_CAP", 4, 4), ("IR_CAL_RSTB", 5, 5), ("IR_CAL_START", 6, 6), ("IR_CAL_UNSTOP", 7, 7)],
        2: [("OC_REF_DIV", 3, 0), ("OC_DCHGP", 6, 4), ("OC_ENB_FCAL", 7, 7)], 3: [("OC_DIV_7_0", 7, 0)],
        4: [("RSTB_DIV_ADC", 0, 0), ("MODE_HF", 1, 1), ("DIV_ADC", 3, 2), ("DIV_DAC", 4, 4), ("DIV_CPU", 5, 5), ("OC_ENB_VCON", 6, 6), ("OC_TSCHGP", 7, 7)],
        5: [("OC_DR1", 2, 0), ("OC_DR3", 6, 4), ("EN_USB", 7, 7)], 6: [("OC_DCUR", 2, 0), ("INC_CUR", 3, 3), ("OC_DHREF_SEL", 5, 4), ("OC_DLREF_SEL", 7, 6)],
        8: [("OR_CAL_CAP", 3, 0), ("OR_CAL_UDF", 4, 4), ("OR_CAL_OVF", 5, 5), ("OR_CAL_END", 6, 6), ("OR_LOCK", 7, 7)],
        9: [("OC_VCO_DBIAS", 1, 0), ("BBADC_DELAY2", 3, 2), ("BBADC_DVDD", 5, 4), ("BBADC_DREF", 7, 6)],
        10: [("BBADC_DCUR", 1, 0), ("BBADC_INPUT_SHORT", 2, 2), ("ENT_PLL", 3, 3), ("DTEST", 5, 4), ("ENT_ADC", 7, 6)]}),
    0x67: (None, "table of 32 bytes", {}),
    0x69: ("regi2c_saradc.h", "SAR ADC (`I2C_SAR_ADC`)", {
        0: [("SAR1_INITIAL_CODE_LOW", 7, 0)], 1: [("SAR1_INITIAL_CODE_HIGH", 3, 0)], 2: [("SAR1_SAMPLE_CYCLE", 2, 0), ("SAR1_DREF", 6, 4)],
        3: [("SAR2_INITIAL_CODE_LOW", 7, 0)], 4: [("SAR2_INITIAL_CODE_HIGH", 3, 0)], 5: [("SAR2_DREF", 6, 4)], 6: [("TSENS_DAC", 3, 0)],
        7: [("DTEST_RTC", 1, 0), ("ENT_TSENS", 2, 2), ("ENT_RTC", 3, 3), ("SAR1_ENCAL_REF", 4, 4), ("SAR1_ENCAL_GND", 5, 5), ("SAR2_ENCAL_REF", 6, 6), ("SAR2_ENCAL_GND", 7, 7)]}),
    0x6a: ("regi2c_bias.h", "bias (`I2C_BIAS`)", {1: [("DREG_1P1_PVT", 3, 0)]}),
    0x6b: (None, "on the transmit power bit", {}),
    0x6d: ("regi2c_dig_reg.h", "digital regulators (`I2C_DIG_REG`)", {
        4: [("EXT_RTC_DREG", 4, 0), ("ENX_RTC_DREG", 7, 7)], 5: [("EXT_RTC_DREG_SLEEP", 4, 0), ("ENIF_RTC_DREG", 7, 7)], 6: [("EXT_DIG_DREG", 4, 0), ("ENX_DIG_DREG", 7, 7)],
        7: [("EXT_DIG_DREG_SLEEP", 4, 0), ("ENIF_DIG_DREG", 7, 7)], 9: [("OR_EN_CONT_CAL", 7, 7)], 13: [("XPD_RTC_REG", 2, 2), ("XPD_DIG_REG", 3, 3)], 14: [("SCK_DCAP", 7, 0)]}),
}
maps, couple, lost = collections.defaultdict(dict), {}, collections.defaultdict(int)
for line in (REF / "e245-c6-map.txt").read_text().splitlines():
    if m := re.match(r"MAP (\w\w)\.(\d+)\s+reads (\S+)\s+moves by itself (\w\w)\s+holds (\w\w)\s+not written (\w\w)\s+ended the connection (\w\w)", line):
        maps[int(m[1], 16)][int(m[2])] = (m[3], int(m[4], 16), int(m[5], 16), int(m[6], 16), int(m[7], 16))
for line in (REF / "e245-c6-couple.txt").read_text().splitlines():
    if m := re.match(r"COUPLE (\w\w)\.(\d+) \(was \w\w, bits tried \w\w\): (.*)", line): couple[(int(m[1], 16), int(m[2]))] = m[3]

fresh = collections.defaultdict(lambda: collections.defaultdict(set))   # block -> register -> values over three connections
for line in (REF / "e245-c6-fresh-restore.txt").read_text().splitlines():
    if m := re.match(r"FRESH connection \d \(.*?\) (\w\w): ([0-9a-f ]+)", line):
        for r, v in enumerate(m[2].split()): fresh[int(m[1], 16)][r].add(v)

def follows(b, r):
    s = couple.get((b, r))
    if s is None: return "not tried"
    s, _, left = s.partition("   LEFT CHANGED after the register was restored: ")
    per = collections.defaultdict(list)   # bit -> ["0x62.12 00 to 08", ...]
    for m in re.finditer(r"\[(\d)\] (\d)->(\d): (\S+) (\S+) -> (\S+?)/", s):
        t = f"`0x{m[4][:2].upper()}{m[4][2:]}`" if "." in m[4] else f"`0x{m[4].upper()}`"; per[(int(m[1]), m[3])].append((t, m[5], m[6]))
    out = []
    for (k, to), eff in sorted(per.items()):
        gone = collections.Counter(t.split(".")[0] + "`" for t, _, new in eff if new == "ff" and "." in t)
        blocks = [t for t, n in gone.items() if n >= 4]   # a block that stops answering reads ff in every register
        rest = [f"{t} `{old}` to `{new}`" for t, old, new in eff if t.split(".")[0] + "`" not in blocks]
        out.append(f"[{k}] = {to}: " + ", ".join(rest + [f"block {t} reads `ff`" for t in blocks]))
    if left: out.append("stays after the register is restored: " + ", ".join(f"`0x{m[1][:2].upper()}{m[1][2:]}` `{m[2]}` to `{m[3]}`" for m in re.finditer(r"(\S+) (\S+) -> (\w+)", left.replace(" (cold start)", ""))))
    return "; ".join(out) or "nothing"

for b in sorted(maps):
    hdr, title, pub = PUB[b]; regs = maps[b]; used = [r for r, v in regs.items() if v[0] != "00" or v[2] or v[3]]
    print(f"### D.{sorted(maps).index(b) + 1} Block 0x{b:02X}, {title}\n")
    print(f"Registers 0 to {max(used)}; the others up to {max(regs)} read `00` and hold nothing." + (f" Field names: `{hdr}`." if hdr else " No published names.") + "\n")
    print(f"**Table D-{sorted(maps).index(b) + 1}: Block 0x{b:02X}**\n")
    print("| Register | Reset | Holds a write | Other bits | Published fields | What follows it at rest |\n|---|---|---|---|---|---|")
    rows = []
    for r in range(max(used) + 1):
        reads, live, holds, notw, ended = regs[r]
        other = []
        if 0xff & ~holds & ~notw & ~ended: other.append("read only `0x%02X`" % (0xff & ~holds & ~notw & ~ended))
        if notw & ~ended: other.append("not written (supply) `0x%02X`" % (notw & ~ended))
        if ended: other.append("ends the connection `0x%02X`" % ended)
        if live: other.append("moves by itself `0x%02X`" % live)
        fields = ", ".join(f"`{n}` [{hi}:{lo}]" if hi != lo else f"`{n}` [{hi}]" for n, hi, lo in pub.get(r, [])) or "none"
        reset = ", ".join(f"`{v}`" for v in sorted(fresh[b][r])) + (" (status)" if not holds and fresh[b][r] != {"00"} else "")
        rows.append((r, (reset, f"`0x{holds:02X}`", "; ".join(other) or "none", fields, follows(b, r) if holds else "n/a")))
    i = 0
    while i < len(rows):   # registers in a row that are alike share a line
        j = i
        while j + 1 < len(rows) and rows[j + 1][1] == rows[i][1]: j += 1
        name = f"`0x{b:02X}.{rows[i][0]}`" + (f" to `0x{b:02X}.{rows[j][0]}`" if j > i else "")
        print(f"| {name} | " + " | ".join(rows[i][1]) + " |"); i = j + 1
    print()
