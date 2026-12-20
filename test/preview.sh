#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."

# WSL/Linux prerequisites: GCC, CMake, Ninja, libpng-dev, and the project's
# managed_components (resolved by idf.py reconfigure or idf.py build).
idf=${1:-${IDF_PATH:-/mnt/c/Espressif/v5.5.3/esp-idf}}
if [[ $idf == ?:* ]]; then idf=$(wslpath -u "$idf"); fi
json="$idf/components/json/cJSON"
cache="${TMPDIR:-/tmp}/mijia-lvgl-$(id -u)"
lib="$cache/build/lib/liblvgl.a"
if [[ ! -f $lib ]] || ! cmp -s test/lv_conf.h "$cache/lv_conf.h"; then
    bash test/prepare_lvgl.sh
fi
mkdir -p docs
exe=$(mktemp "$cache/preview.XXXXXXXX")
trap 'rm -f -- "$exe"' EXIT
"${CC:-gcc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 \
    -DLV_CONF_INCLUDE_SIMPLE -DLV_LVGL_H_INCLUDE_SIMPLE \
    -Imain -I"$json" -I"$cache/lvgl" -I"$cache" \
    test/preview.c main/ui.c main/demo.c main/font_cn.c main/spec.c \
    "$json/cJSON.c" "$lib" -Wl,--wrap=time -lm -lpng -o "$exe"
TZ=CST-8 "$exe"
