# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""Generate experiments/e57/main/e57_table.h from a SILICON store trace (experiments/e65) plus
the model's EM recording (firmware data, not hardware read-modify-write).

  kind 0  core-window register stores from silicon, in order, minus the EM
          mapping table (ours), the base-time capture, +0x0ec/+0x0f0 and START
  kind 2  baseband (0x60011000), coex (0x60035000), +0x530 and RF-allow-list
          stores from silicon, in order
  kind 1  EM stores from the model's EM-window recording, inserted as a block
          at the first silicon store of the SET_ADV_PARAMS phase (the entry,
          control structure, descriptor and payload are built by then)
  E67: with "silicon" as the EM argument, EM stores come from the same trace
          (experiments/e65 with the EM triggers armed), translated through the mapping
          table the blob wrote in that run, kept in sequence order (the blob's
          slot-0 entry included: experiments/e57 copies it into its own slot with its
          own start time). The "ours" log may be an experiments/e57 arm-12 (E66)
          silicon trace instead of a model log.
Usage: e57_table_silicon.py <e65 trace> <e55 p2 log (EM) | silicon> <ours mmio log or E66 trace (RF allow-list)> <out.h>
"""
import re, sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import importlib.util
spec = importlib.util.spec_from_file_location("d", os.path.join(os.path.dirname(os.path.abspath(__file__)), "e56_diff.py"))
d = importlib.util.module_from_spec(spec); sa = sys.argv; sys.argv = ["e56_diff.py", "none"]; spec.loader.exec_module(d); sys.argv = sa
trace, emlog, ourslog, out = sys.argv[1:5]
txt = open(trace, 'rb').read().decode('utf-8', 'replace').replace('\r', '')
full = [(int(a, 16), int(v, 16), int(ins, 16)) for c, a, v, pc, ins in re.findall(r'^([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8})$', txt, re.M)]
recs = [(a, v) for a, v, ins in full]
m = re.search(r'params \.\.(\d+)', txt); params_idx = int(m.group(1)) if m else len(recs)
m = re.search(r'data \.\.(\d+)', txt); data_idx = int(m.group(1)) if m else len(recs)
def width(ins):
    return (1 << ((ins >> 12) & 7)) if (ins & 3) == 3 else 4
# silicon EM: the blob's own mapping table (last value per entry), greatest base wins (E56)
sil_map = {}
for a, v, ins in full:
    if 0x60031204 <= a < 0x60031204 + 56 * 4 and v & 0x3ffff: sil_map[a] = v
sil_blocks = sorted(((((v & 0x3ffff) << 2) | 0x3fc00000), ((v >> 18) << 2)) for v in sil_map.values())
# a block spans up to the next block in RAM order (they are heap allocations, so
# the 8 KB trigger windows also caught the neighbours); the last one is capped
def sil_em(addr):
    for i, (ram, off) in enumerate(sil_blocks):
        span = min((sil_blocks[i + 1][0] - ram) if i + 1 < len(sil_blocks) else 0x400, 0x400)
        if ram <= addr < ram + span: return off + (addr - ram)
    return None
# RF allow-list: addresses the vendor writes that our own firmware does not, or leaves different (model recordings, address-level)
def final(pth, pat):
    f = {}
    for l in open(pth):
        r = re.match(pat, l)
        if r: f[int(r.group(1), 16)] = int(r.group(2), 16)
    return f
vend_rf = {a: v for a, v in recs if 0x6001c000 <= a < 0x6001d000}
ours_rf = final(ourslog, r'\[etw\] \d+ W 0x(6001[Cc][0-9A-Fa-f]{3}) w4 = 0x([0-9A-Fa-f]+)')
if not ours_rf: ours_rf = final(ourslog, r'[0-9a-f]{8} (6001c[0-9a-f]{3}) ([0-9a-f]{8}) ')   # E66 silicon trace
RF_ALLOW = {a for a in vend_rf if a not in ours_rf or ours_rf[a] != vend_rf[a]}
# EM stores from the model
em_rows = []
mp = d.mapping(emlog) if emlog != 'silicon' else None
for l in (open(emlog) if emlog != 'silicon' else []):
    r = re.match(r'\[acc\] (\d+) W 0x100 = 0x8', l)
    if r: break
    r = re.match(r'\[etw\] (\d+) W 0x([0-9A-F]+) w(\d) = 0x([0-9A-F]+)', l)
    if r:
        em = d.to_em(mp, int(r.group(2), 16))
        if em is not None: em_rows.append((1, int(r.group(3)), em, int(r.group(4), 16)))
maps = set(range(0x60031204, 0x600312c4, 4)) | set(range(0x600312e0, 0x60031300, 4))
skip = {0x6003101c, 0x600310ec, 0x600310f0, 0x60031100, 0x600312c4, 0x600312c8}   # +0x2c4/+0x2c8: the mapping-valid masks are ours, like the mapping table (E68)
rows = []; started = False
for i, (a, v) in enumerate(recs):
    if i == params_idx: rows.extend(em_rows)
    if a == 0x60031100 and v & 0x80000000: started = True; break
    if emlog == 'silicon' and 0x3fc00000 <= a < 0x3fd00000:
        em = sil_em(a)
        if em is None: continue
        # the blob's slot-0 entry is kept: experiments/e57 reads it back as the template for its own (slot 1, its own T)
        rows.append((1, width(full[i][2]), em, v & ((1 << (8 * width(full[i][2]))) - 1)))
        continue
    if 0x60031000 <= a < 0x60032000:
        if a in maps or a in skip: continue
        rows.append((0, 4, a - 0x60031000, v))
    elif (0x60011000 <= a < 0x60012000) or (0x60035000 <= a < 0x60036000) or (0x60033000 <= a < 0x60034000) or (0x60010000 <= a < 0x60011000) or (a in RF_ALLOW):
        rows.append((2, 4, (a - 0x60000000) >> 2, v))
if not started and params_idx >= len(recs): rows.extend(em_rows)
with open(out, 'w') as f:
    f.write("/* generated by tools/trace/e57_table_silicon.py: core/BB/coex/RF stores from the SILICON trace %s, EM stores from %s.\n * kind 0 = core register write, 1 = EM store of width w, 2 = absolute write (addr = word index from 0x60000000). */\n" % (os.path.basename(trace), os.path.basename(emlog)))
    f.write("static const struct { uint8_t kind, w; uint16_t addr; uint32_t val; } E57_SEQ[] = {\n")
    for k, w, a, v in rows: f.write("    {%d,%d,0x%04x,0x%08x},\n" % (k, w, a, v))
    f.write("};\n")
core = [r for r in rows if r[0] == 0]; last = {}
for k, w, a, v in core: last[a] = v
print("silicon table: %d rows (%d core, %d EM, %d non-core); START seen: %s; RF allow-list %d; last +0x048 %x, last +0x0f8 %x, +0x0f8 writes %d" % (
    len(rows), len(core), sum(1 for r in rows if r[0] == 1), sum(1 for r in rows if r[0] == 2), started, len(RF_ALLOW), last.get(0x48, 0), last.get(0xf8, 0), sum(1 for r in core if r[2] == 0xf8)))
