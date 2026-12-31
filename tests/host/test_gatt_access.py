# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""The judge must distinguish a real denial from a lost read or an incomplete log."""
from gatt_access import judge

plain = "EX: hello plain rc=261 len=0 match=0"
allowed = "EX: hello plain rc=0 len=30 match=1"
central = "".join(f"""EX: cycle={n} connect rc=0
{plain}
EX: event enc_change status=0 encrypted=1 bonded=1
EX: secure rc=0
EX: hello enc rc=0 len=30 match=1
EX: cycle={n} alive_at_end=1
EX: cycle={n} disconnect rc=0
""" for n in range(1, 4)) + "EX: done\n"
server = """gap: connect status 0 handle 1
hci ev 08: 00 01 00 01
gap: enc change status 0
gap: disconnect reason 0x213
""" * 3
public = central.replace(plain, allowed)
assert judge(central.replace("261", "271", 1), server, True) is None
assert judge(public, server, False) is None
assert judge(public, server, True)
assert judge(central, server, False)
for bad in ("", allowed, "EX: hello plain rc=-1 len=0 match=0", "EX: hello plain rc=261 len=1 match=0"):
    assert judge(central.replace(plain, bad, 1), server, True)
assert judge(central.replace("match=1", "match=0", 1), server, True)
assert judge(central.replace("EX: done", ""), server, True)
assert judge(central + "Guru Meditation", server, True)
assert judge(central, server.replace("00 01 00 01", "00 02 00 01", 1), True)
assert judge(central, server.replace("gap: enc change status 0", "", 1), True)
print("GATT access judge passed")
