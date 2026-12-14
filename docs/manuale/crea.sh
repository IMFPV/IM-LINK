#!/bin/bash
# Rigenera il PDF del manuale (serve Google Chrome)
cd "$(dirname "$0")" && python3 manuale.py && "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome" --headless --disable-gpu --user-data-dir="$(mktemp -d)" --no-pdf-header-footer --print-to-pdf="$PWD/IM-LINK-Mac-Manuale.pdf" "file://$PWD/manuale.html" 2>/dev/null; ls -lh IM-LINK-Mac-Manuale.pdf
