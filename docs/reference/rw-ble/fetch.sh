#!/bin/sh
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Re-fetch the public RW-BLE reference datasheets (see README.md for checksums).
set -e
UA="Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 Chrome/120.0 Safari/537.36"
cd "$(dirname "$0")"
curl -fsSL -A "$UA" -o DA14585.pdf "https://datasheet.octopart.com/DA14585-00000VV2-Integrated-Device-Technology-datasheet-179198607.pdf"
curl -fsSL -A "$UA" -o DA14531.pdf "https://www.renesas.com/en/document/dst/da14531-datasheet?r=1564826"
curl -fsSL -A "$UA" -o DA14580.pdf "https://datasheet.octopart.com/DA14580-01AT2-Dialog-Semiconductor-datasheet-34149398.pdf"
shasum -a 256 *.pdf
