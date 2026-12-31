#!/bin/bash
# SPDX-License-Identifier: MIT
# Copyright 2026 The esp-open-radio contributors
# Render a docs/*.md register document as a stamped PDF: pandoc to HTML, Chrome headless to PDF.
# usage: tools/datasheet.sh [docs/open-phy-register-map.md] [out.pdf]
set -euo pipefail
cd "$(dirname "$0")/.."
md=${1:-docs/open-phy-register-map.md}; out=${2:-build/$(basename "${md%.md}").pdf}
case $out in /*) ;; *) out=$PWD/$out ;; esac
chrome=${CHROME:-/Applications/Google Chrome.app/Contents/MacOS/Google Chrome}
mkdir -p "$(dirname "$out")"; tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
title=$(sed -n 's/^# //p;q' "$md"); rev="${VERSION:+$VERSION, }$(date +%F), $(git rev-parse --short HEAD)"   # VERSION=v0.1.0 for a release
logo="$PWD/docs/assets/simantic-logo.svg"
cat > "$tmp/head.html" <<CSS
<meta name="author" content="Ahnaf Shahriar"><style>
/* Layout after the vendor's own reference manuals: A4 portrait, wide side margins, light sans text, a ruled running header
   and a three-part footer. Needs Chrome 131 or later for the page margin boxes. */
@page { size: A4; margin: 24mm 27mm 26mm;
  @top-left { content: "$title"; font: 300 9pt "Helvetica Neue", Arial, sans-serif; color: #333; border-bottom: .6pt solid #333; padding-bottom: 2mm; margin-bottom: 4mm; vertical-align: bottom; }
  @top-right { content: "esp-open-radio"; font: 300 9pt "Helvetica Neue", Arial, sans-serif; color: #1f4e79; border-bottom: .6pt solid #333; padding-bottom: 2mm; margin-bottom: 4mm; vertical-align: bottom; }
  @bottom-left { content: "esp-open-radio  |  $rev"; font: 300 8.5pt "Helvetica Neue", Arial, sans-serif; color: #555; }
  @bottom-right { content: "Page " counter(page) " of " counter(pages); font: 300 8.5pt "Helvetica Neue", Arial, sans-serif; color: #555; } }
@page :first { @top-left { content: none; border: 0 } @top-right { content: none; border: 0 } @bottom-left { content: none } @bottom-right { content: none } }
html { font-size: 10pt; }
body { font: 300 10pt/1.55 "Helvetica Neue", Arial, sans-serif; color: #111; max-width: none; margin: 0; padding: 0; }
strong, b, th { font-weight: 500; }
header#title-block-header { display: none; }
h1 { font: 400 30pt/1.15 "Helvetica Neue", Arial, sans-serif; margin: 38mm 0 4mm; padding-left: 7mm; border-left: 5mm solid #1f4e79; }
h1 + p { font-size: 15pt; line-height: 1.3; color: #666; padding-left: 12mm; margin: 0 0 6mm; } h1 + p strong { font-weight: 300; }
h1 + p + p { padding-left: 12mm; color: #444; }
.stamp { position: absolute; top: 145mm; left: 12mm; right: 0; font-size: 9pt; color: #444; border-top: .6pt solid #999; padding-top: 3mm; }
.stamp table { border: 0; font-size: 9pt; } .stamp th { background: none; border: 0; width: 26mm; color: #444; padding-left: 0; } .stamp td { border: 0; } .stamp tr { background: none !important; }
.stamp img { height: 9mm; display: block; margin: 2mm 0 4mm; }
/* Only the contents page and the appendices start a page; chapters flow, so short ones do not strand white space. */
h2 { font: 400 17pt/1.2 "Helvetica Neue", Arial, sans-serif; color: #1f4e79; margin: 10mm 0 4mm; break-after: avoid; }
h2:first-of-type, h2[id^="appendix-a"] { break-before: page; margin-top: 0; }
h3 { font: 400 13pt/1.25 "Helvetica Neue", Arial, sans-serif; color: #1f4e79; margin: 8mm 0 2.5mm; break-after: avoid; }
h4 { font: 500 10.5pt/1.3 "Helvetica Neue", Arial, sans-serif; margin: 6mm 0 2mm; break-after: avoid; }
h5 { font: 500 9.5pt/1.3 "Helvetica Neue", Arial, sans-serif; color: #444; margin: 5mm 0 2mm; break-after: avoid; }
p { margin: 0 0 3mm; orphans: 3; widows: 3; } li { margin-bottom: 1mm; } a { color: #1f4e79; text-decoration: none; }
/* A table caption is a bold paragraph directly above its table (and a figure caption one below its image): keep them together. */
p:has(> strong:only-child) { break-after: avoid; margin: 5mm 0 1.5mm; font-size: 9pt; } p:has(> img) { break-after: avoid; break-inside: avoid; text-align: center; margin: 4mm 0 1mm; }
img { max-width: 100%; }
h1 + p:has(> strong:only-child) { font-size: 15pt; margin: 0 0 6mm; }
/* Tables of up to 14 rows stay on one page. */
table:not(:has(tbody tr:nth-child(15))) { break-inside: avoid; }
pre { break-inside: avoid; font-size: 8pt; } pre.c { break-inside: auto; font-size: 7.5pt; }
table { display: table; border-collapse: collapse; margin: 0 0 5mm; width: 100%; font-size: 8.5pt; line-height: 1.35; border-top: 1.2pt solid #1f4e79; border-bottom: .8pt solid #1f4e79; }
thead { display: table-header-group; }
th, td { border: 0; border-bottom: .4pt solid #c9d1d9; padding: 1.4mm 2.4mm; vertical-align: top; text-align: left; } th { background: #e3ebf3; color: #17385a; border-bottom: .8pt solid #1f4e79; }
tbody tr:nth-child(even) { background: #f7f9fb; } tr { break-inside: avoid; }
code { font: .9em Menlo, monospace; overflow-wrap: break-word; }
/* Callouts: GitHub alerts (> [!NOTE], > [!WARNING]) and plain block quotes. */
blockquote, div.note, div.warning, div.important, div.caution, div.tip { margin: 3mm 0 5mm; padding: 2.5mm 4mm; border-left: 1.2mm solid #1f4e79; background: #f2f6fa; break-inside: avoid; }
div.warning, div.caution { border-left-color: #b26a00; background: #fdf6ea; }
div.note .title, div.warning .title, div.important .title, div.caution .title, div.tip .title { font-weight: 500; text-transform: uppercase; font-size: 8pt; letter-spacing: .08em; margin-bottom: 1mm; }
blockquote p:last-child, div.note p:last-child, div.warning p:last-child { margin-bottom: 0; }
</style>
CSS
printf '<div class="stamp"><img src="file://%s" alt="Simantic"><table><tr><th>Document</th><td>%s</td></tr><tr><th>Revision</th><td>%s</td></tr><tr><th>Author</th><td>Ahnaf Shahriar, Simantic (github.com/ShahriarAhnaf)</td></tr><tr><th>Basis</th><td>Measured on one board per chip unless stated otherwise. Results carry a confidence tag.</td></tr><tr><th>Source</th><td>github.com/simantic-dev/esp-open-radio, %s</td></tr><tr><th>Licence</th><td>MIT</td></tr><tr><th>Origin</th><td>Openly reverse engineered from our own boards, using published headers and register reads and writes. No vendor code.</td></tr></table></div>\n' "$logo" "$title" "$rev" "$md" > "$tmp/stamp.html"
pandoc "$md" -f gfm -t html5 -s --embed-resources --resource-path="$(dirname "$md")" --metadata title="$title" -H "$tmp/head.html" -B "$tmp/stamp.html" -o "$tmp/doc.html"
"$chrome" --headless --disable-gpu --no-pdf-header-footer --generate-pdf-document-outline --print-to-pdf="$out" "file://$tmp/doc.html" 2>/dev/null
echo "$out"
