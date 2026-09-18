# E92: decode the fw/e90 E90_CS=2 trace (exchange-table stores) into per-slot fields.
# usage: python3 tools/e92_et_decode.py <serial capture> [first record]
# symbols: nm of build-et/e90.elf plus nm of ~/.espressif/tools/esp-rom-elfs/*/esp32c3_rev3_rom.elf, "addr name" per line, in e92-syms.txt next to the capture.
import re, bisect, sys, collections
import os; T = os.path.dirname(os.path.abspath(sys.argv[1])) + '/'
syms = sorted((int(a, 16), n) for a, n in (l.split() for l in open(T + 'e92-syms.txt')))
addrs = [a for a, _ in syms]
def fn(pc):
    i = bisect.bisect_right(addrs, pc) - 1
    return syms[i][1] if i >= 0 else f"{pc:08x}"
def width(ins):
    if (ins & 3) == 3: return {0: 'b', 1: 'h', 2: 'w'}.get((ins >> 12) & 7, '?')
    return 'w'
txt = open(sys.argv[1], 'rb').read().decode('utf-8', 'replace').replace('\r', '')
em = int(re.search(r'EM block 0 at ([0-9a-f]+)', txt).group(1), 16)
cc = int(re.search(r'connection complete \d+ at record (\d+)', txt).group(1))
rows = [tuple(int(x, 16) for x in l.split()) for l in txt.split('TRACE BEGIN', 1)[1].split('\n') if re.fullmatch(r'(?:[0-9a-f]{8} ){5}[0-9a-f]{8}', l.strip())]
print(f"{len(rows)} records, EM block 0 at {em:08x}, connection complete at record {cc}")
def name(a):
    o = a - em
    if o < 0x100: return f"ET[{o>>4}]+{o&15:x}"
    if o < 0x154: return f"CHT+{o-0x100:02x}"
    return f"CS0+{o-0x154:02x}"
lo = int(sys.argv[2]) if len(sys.argv) > 2 else 0
prev = None; tp = None
for i, r in enumerate(rows):
    if i < lo: continue
    cyc, a, v, pc, ins, ra = r
    gap = '' if tp is None else f"+{(cyc - tp) / 160000:8.3f}ms"
    tp = cyc
    f = fn(pc); tag = f"{f} <- {fn(ra)}" if f != prev else ''; prev = f
    w = width(ins); vs = f"{v & 0xff:02x}" if w == 'b' else f"{v & 0xffff:04x}" if w == 'h' else f"{v:08x}"
    mark = ' <== CONNECTION COMPLETE' if i == cc else ''
    print(f"{i:4d} {gap:>12s} {name(a):10s} {w} {vs:8s} {tag}{mark}")
