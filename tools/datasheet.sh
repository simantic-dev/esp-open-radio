#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 The esp-open-radio contributors
# Render a docs/*.md register document as a stamped PDF: pandoc to HTML, Chrome headless to PDF.
# usage: tools/datasheet.sh [docs/open-phy-register-map.md] [out.pdf]
set -euo pipefail
cd "$(dirname "$0")/.."
md=${1:-docs/open-phy-register-map.md}; out=${2:-build/$(basename "${md%.md}").pdf}
chrome=${CHROME:-/Applications/Google Chrome.app/Contents/MacOS/Google Chrome}
mkdir -p "$(dirname "$out")"; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
title=$(sed -n 's/^# //p;q' "$md"); rev="draft $(date +%F), $(git rev-parse --short HEAD)"
logo="$PWD/docs/assets/simantic-logo.svg"
cat > "$tmp/head.html" <<CSS
<style>
/* Layout after the vendor's own reference manuals: A4 portrait, wide side margins, light sans text, a ruled running header
   and a three-part footer. Needs Chrome 131 or later for the page margin boxes. */
@page { size: A4; margin: 24mm 27mm 26mm;
  @top-left { content: "$title"; font: 300 9pt "Helvetica Neue", Arial, sans-serif; color: #333; border-bottom: .6pt solid #333; padding-bottom: 2mm; margin-bottom: 4mm; vertical-align: bottom; }
  @top-right { content: "esp-open-radio"; font: 300 9pt "Helvetica Neue", Arial, sans-serif; color: #1f4e79; border-bottom: .6pt solid #333; padding-bottom: 2mm; margin-bottom: 4mm; vertical-align: bottom; }
  @bottom-left { content: "\\00a0"; background: url("file://$logo") no-repeat left center / 24mm auto; }
  @bottom-center { content: counter(page); font: 300 9pt "Helvetica Neue", Arial, sans-serif; color: #333; }
  @bottom-right { content: "$rev"; font: 300 9pt "Helvetica Neue", Arial, sans-serif; color: #333; } }
@page :first { @top-left { content: none; border: 0 } @top-right { content: none; border: 0 } @bottom-left { content: none } @bottom-center { content: none } @bottom-right { content: none } }
html { font-size: 10pt; }
body { font: 300 10pt/1.55 "Helvetica Neue", Arial, sans-serif; color: #111; max-width: none; margin: 0; padding: 0; }
strong, b, th { font-weight: 500; }
header#title-block-header { display: none; }
h1 { font: 400 30pt/1.15 "Helvetica Neue", Arial, sans-serif; margin: 38mm 0 4mm; padding-left: 7mm; border-left: 5mm solid #1f4e79; }
h1 + p { font-size: 15pt; line-height: 1.3; color: #666; padding-left: 12mm; margin: 0 0 6mm; } h1 + p strong { font-weight: 300; }
h1 + p + p { padding-left: 12mm; color: #444; }
.stamp { position: absolute; top: 200mm; left: 12mm; right: 0; font-size: 9pt; color: #444; border-top: .6pt solid #999; padding-top: 3mm; }
.stamp img { height: 9mm; display: block; margin: 2mm 0 4mm; }
h2 { font: 400 17pt/1.2 "Helvetica Neue", Arial, sans-serif; color: #1f4e79; margin: 0 0 4mm; break-before: page; break-after: avoid; }
h3 { font: 400 13pt/1.25 "Helvetica Neue", Arial, sans-serif; color: #1f4e79; margin: 8mm 0 2.5mm; break-after: avoid; }
h4 { font: 500 10.5pt/1.3 "Helvetica Neue", Arial, sans-serif; margin: 6mm 0 2mm; break-after: avoid; }
p { margin: 0 0 3mm; } li { margin-bottom: 1mm; } a { color: #1f4e79; text-decoration: none; }
table { border-collapse: collapse; margin: 3mm auto 5mm; font-size: 8.5pt; line-height: 1.35; }
th, td { border: .5pt solid #999; padding: 1.2mm 2.2mm; vertical-align: top; text-align: left; } th { background: #eef1f4; } tr { break-inside: avoid; }
code { font: 8pt Menlo, monospace; overflow-wrap: break-word; }
</style>
CSS
printf '<div class="stamp"><img src="file://%s" alt="Simantic">esp-open-radio. Openly reverse engineered from our own boards, using published headers and register reads and writes. No vendor code.<br>%s, from %s</div>\n' "$logo" "$rev" "$md" > "$tmp/stamp.html"
pandoc "$md" -f gfm -t html5 -s --metadata title="$title" -H "$tmp/head.html" -B "$tmp/stamp.html" -o "$tmp/doc.html"
"$chrome" --headless --disable-gpu --no-pdf-header-footer --print-to-pdf="$PWD/$out" "file://$tmp/doc.html" 2>/dev/null
echo "$out"
