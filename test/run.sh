#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
idf=${1:-${IDF_PATH:-/mnt/c/Espressif/v5.5.3/esp-idf}}
if [[ $idf == ?:* ]]; then idf=$(wslpath -u "$idf"); fi
json="$idf/components/json/cJSON"
exe=$(mktemp "${TMPDIR:-/tmp}/mijia-core.XXXXXXXX")
trap 'rm -f -- "$exe"' EXIT
for suite in catalog spec props control; do
    gcc -std=c11 -Wall -Wextra -Werror -g -O1 -fsanitize=address,undefined \
        -Imain -I"$json" "test/test_$suite.c" main/{control,catalog,spec,props}.c \
        "$json/cJSON.c" -lm -o "$exe"
    "$exe"
done
bash test/run_wire.sh "$idf"
python3 tools/generate_font.py --check
bash test/preview.sh "$idf"
