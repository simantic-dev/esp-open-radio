#!/bin/sh
# Build the PDF datasheets from docs/ into build/pdf/. Needs pandoc and Chrome
# (set CHROME if it is not found). Pass "log" to also build the experiment log.
set -eu
cd "$(dirname "$0")/.."
CHROME=${CHROME:-$(command -v google-chrome chromium 2>/dev/null | head -1)}
CHROME=${CHROME:-/Applications/Google Chrome.app/Contents/MacOS/Google Chrome}
rev="$(git log -1 --format='%cs, commit %h')"
docs="open-phy-register-map:esp32-radio-register-reference rw-ble-registers:ble-core-registers"
[ "${1:-}" = log ] && docs="$docs measured-behaviour:esp32c3-ble-core-experiment-log"
out=build/pdf; mkdir -p $out
for pair in $docs; do
  src=docs/${pair%%:*}.md; name=${pair##*:}
  pandoc -f gfm -s -c tools/pdf.css --embed-resources \
    --metadata title="$(sed -n '1s/^# //p' $src)" \
    --metadata subtitle="esp-open-radio datasheet. Preliminary." \
    --metadata author="Simantic" --metadata date="Revision $rev" \
    -V header-includes="<style>@page{@bottom-left{content:'esp-open-radio, $rev';font:8pt sans-serif;color:#666}}</style>" \
    -V include-before='<img class="cover-logo" src="docs/assets/simantic-logo.svg">' \
    $src -o $out/$name.html
  "$CHROME" --headless --disable-gpu --no-sandbox --no-pdf-header-footer \
    --print-to-pdf="$PWD/$out/$name.pdf" "file://$PWD/$out/$name.html" 2>/dev/null
  rm $out/$name.html
  test -s $out/$name.pdf && echo "$out/$name.pdf"
done
