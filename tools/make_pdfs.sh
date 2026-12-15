#!/bin/sh
# Build the PDF references from docs/ into build/pdf/. Needs pandoc and Chrome
# (set CHROME if it is not found).
set -eu
cd "$(dirname "$0")/.."
CHROME=${CHROME:-$(command -v google-chrome chromium 2>/dev/null | head -1)}
CHROME=${CHROME:-/Applications/Google Chrome.app/Contents/MacOS/Google Chrome}
out=build/pdf; mkdir -p $out
for pair in \
  open-phy-register-map:esp32-radio-register-reference \
  rw-ble-registers:ble-core-registers \
  measured-behaviour:esp32c3-ble-core-measured-behaviour
do
  src=docs/${pair%%:*}.md; name=${pair##*:}
  pandoc -f gfm -s --toc --toc-depth=2 -c tools/pdf.css --embed-resources \
    --metadata title="$(sed -n '1s/^# //p' $src)" $src -o $out/$name.html
  "$CHROME" --headless --disable-gpu --no-sandbox --no-pdf-header-footer \
    --print-to-pdf="$PWD/$out/$name.pdf" "file://$PWD/$out/$name.html" 2>/dev/null
  rm $out/$name.html
  test -s $out/$name.pdf && echo "$out/$name.pdf"
done
