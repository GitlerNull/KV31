#!/bin/sh
# Офлайн-проверка меню на ПК (g++ + python3 с Pillow/numpy). Android-сборку и устройство НЕ заменяет.
set -e
HERE=$(cd "$(dirname "$0")" && pwd); SRC="$HERE/../../app/src/main/cpp"; OUT="${1:-/tmp/menu_check}"
mkdir -p "$OUT/json"
g++ -std=c++17 -O1 -Wall -Wextra -I"$HERE/stub" -I"$SRC" "$HERE/menu_check.cpp" "$HERE/stubs.cpp" "$SRC/menu_ui.cpp" -o "$OUT/menu_check"
python3 - "$OUT/widths.txt" <<'PY'
import sys
from PIL import ImageFont
f = ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf', 100)
with open(sys.argv[1], 'w') as o:
    for cp in list(range(32, 127)) + list(range(0x0410, 0x0450)) + [0x0401, 0x0451, 0xB7]: o.write('%d %.4f\n' % (cp, f.getlength(chr(cp)) / 100.0))
PY
MENU_WIDTHS="$OUT/widths.txt" "$OUT/menu_check" "$OUT/json"
python3 "$HERE/render_ui.py" "$OUT/json" "$OUT/png"
