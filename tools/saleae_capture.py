#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
"""usage: saleae_capture.py OUT.csv SECONDS [RATE_HZ=100000000] [CHANNELS=5,6,7]
Timed digital capture through the Logic 2 Automation server (Preferences > Automation > Enable server, port 10430) and a CSV export of
the transitions. Needs `pip install logic2-automation`. Used with OPENBLE_GPIO_MARK (components/blecore/blecore_mark.h)."""
import sys
from saleae import automation
out, secs = sys.argv[1], float(sys.argv[2])
rate = int(sys.argv[3]) if len(sys.argv) > 3 else 100_000_000
chs = [int(c) for c in (sys.argv[4] if len(sys.argv) > 4 else '5,6,7').split(',')]
m = automation.Manager.connect(port=10430)
cfg = automation.LogicDeviceConfiguration(enabled_digital_channels=chs, digital_sample_rate=rate, digital_threshold_volts=3.3)
cap = m.start_capture(device_configuration=cfg, capture_configuration=automation.CaptureConfiguration(capture_mode=automation.TimedCaptureMode(duration_seconds=secs)))
cap.wait()
cap.export_raw_data_csv(directory=out + '.d', digital_channels=chs)
cap.close(); m.close()
import os, shutil
shutil.move(os.path.join(out + '.d', 'digital.csv'), out); os.rmdir(out + '.d')
