# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
"""Exercise the S3 receive diagnostic through the fw/poke text protocol without a board."""
import io
import sys
from contextlib import redirect_stdout
from pathlib import Path
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools/trace"))
with patch.dict(sys.modules, serial=object()):
    import e246_s3 as s3

def check(first, second, done):
    with patch.object(s3.fw_poke, "Fw") as fw, patch.object(s3.time, "sleep"), redirect_stdout(io.StringIO()) as out:
        f = fw.return_value
        f.cmd.side_effect = ["M", "X ok", "X ok", f"I {first:02x}", f"I {second:02x}",
                             f"G {done} 16380 " + "0 " * 18, "X ok"]
        try:
            s3.part_rx("port", [])
        except SystemExit as e:
            assert not done and "incomplete" in str(e)
        else:
            assert done
        assert [c.args[0] for c in f.cmd.call_args_list] == ["m", "x i", "x r 6 0", "i 62 c", "i 62 c", "g 3ffc 0", "x s"]
        f.w.assert_called_once_with(0x60033d90, 0x000c2040)
        assert f"[3:2] {first >> 2 & 3} {second >> 2 & 3}" in out.getvalue()
        assert ("gain" in out.getvalue()) == bool(done)

s3.CHAN, s3.HOLD = 6, []
check(0, 0, 1)
check(8, 8, 1)
check(0xf7, 0xfb, 0)
print("S3 receive diagnostic passed")
