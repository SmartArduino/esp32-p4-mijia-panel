#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."

# Host build only. Use the same cJSON and Mbed TLS sources as the P4 firmware.
idf=${1:-${IDF_PATH:-/mnt/c/Espressif/v5.5.3/esp-idf}}
if [[ $idf == ?:* ]]; then idf=$(wslpath -u "$idf"); fi
cjson="$idf/components/json/cJSON"
tls="$idf/components/mbedtls/mbedtls"
exe=$(mktemp "${TMPDIR:-/tmp}/mijia-wire.XXXXXXXX")
trap 'rm -f -- "$exe"' EXIT

"${CC:-gcc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -Imain -I"$cjson" -I"$tls/include" -I"$tls/library" \
    test/test_wire.c main/wire.c third_party/wpa/rc4.c "$cjson/cJSON.c" \
    "$tls/library/"{base64,sha1,sha256,constant_time,platform_util}.c \
    -lm -lz -o "$exe"
"$exe"
