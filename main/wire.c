// Interoperate with the Mi Home client protocol over verified TLS only.
// The legacy wire format is external. Never use it in place of TLS.
#include "wire.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mbedtls/base64.h"
#include "mbedtls/sha1.h"
#include "mbedtls/sha256.h"
#include "mbedtls/platform_util.h"
#ifdef ESP_PLATFORM
#include "miniz.h"
#include "esp_rom_crc.h"
#else
#include <zlib.h>
#endif

int rc4_skip(const uint8_t *, size_t, size_t, uint8_t *, size_t);
#define MAX_JSON (1024 * 1024)

static char *base64(const uint8_t *src, size_t len)
{
    size_t n = (len + 2) / 3 * 4 + 1;
    char *out = malloc(n);
    if (!out || mbedtls_base64_encode((uint8_t *)out, n, &n, src, len)) {
        free(out);
        return NULL;
    }
    out[n] = 0;
    return out;
}

static char *encoded_field(const char *plain, const uint8_t key[32])
{
    uint8_t *tmp = (uint8_t *)strdup(plain);
    if (!tmp) return NULL;
    size_t len = strlen(plain);
    rc4_skip(key, 32, 1024, tmp, len);
    char *value = base64(tmp, len);
    free(tmp);
    return value;
}

static char *sign_fields(const char *uri, const char *data, const char *hash, const char *signed_nonce)
{
    char *message = NULL;
    if (asprintf(&message, "POST&%s&data=%s%s%s&%s", uri, data,
                 hash ? "&rc4_hash__=" : "", hash ? hash : "", signed_nonce) < 0) return NULL;
    uint8_t digest[20];
    int rc = mbedtls_sha1((uint8_t *)message, strlen(message), digest);
    mbedtls_platform_zeroize(message, strlen(message));
    free(message);
    return rc ? NULL : base64(digest, sizeof(digest));
}

static char *form_encode(const char *names[], const char *values[], int count)
{
    static const char hex[] = "0123456789ABCDEF";
    size_t limit = 1;
    for (int i = 0; i < count; i++) limit += strlen(names[i]) + 2 + 3 * strlen(values[i]);
    char *buf = malloc(limit);
    if (!buf) return NULL;
    char *p = buf;
    for (int i = 0; i < count; i++) {
        if (i) *p++ = '&';
        p += sprintf(p, "%s=", names[i]);
        for (const uint8_t *s = (const uint8_t *)values[i]; *s; s++) {
            if (isalnum(*s) || strchr("-_.~", *s)) *p++ = *s;
            else {
                *p++ = '%';
                *p++ = hex[*s >> 4];
                *p++ = hex[*s & 15];
            }
        }
    }
    *p = 0;
    return buf;
}

char *mi_form(const char *uri, const char *json, const char *security,
              const uint8_t nonce[12], uint8_t key[32])
{
    uint8_t material[128 + 12];
    size_t n;
    if (mbedtls_base64_decode(material, 128, &n, (const uint8_t *)security, strlen(security)) || !n)
        return NULL;
    memcpy(material + n, nonce, 12);
    int rc = mbedtls_sha256(material, n + 12, key, 0);
    mbedtls_platform_zeroize(material, sizeof(material));
    if (rc) return NULL;

    char *salt = base64(key, 32);
    char *nonce64 = base64(nonce, 12);
    char *first = salt ? sign_fields(uri, json, NULL, salt) : NULL;
    char *data = encoded_field(json, key);
    char *hash = first ? encoded_field(first, key) : NULL;
    char *sig = hash && data ? sign_fields(uri, data, hash, salt) : NULL;
    const char *names[] = {"data", "rc4_hash__", "signature", "ssecurity", "_nonce"};
    const char *values[] = {data, hash, sig, security, nonce64};
    char *form = sig && nonce64 ? form_encode(names, values, 5) : NULL;
    if (salt) mbedtls_platform_zeroize(salt, strlen(salt));
    free(salt);
    free(nonce64);
    free(first);
    free(data);
    free(hash);
    free(sig);
    return form;
}

static uint32_t le32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static char *gunzip(const uint8_t *src, size_t len)
{
    if (len < 19 || src[2] != 8 || (src[3] & 0xe0)) return NULL;
    size_t pos = 10, end = len - 8;
    if (src[3] & 4) pos += 2 + src[10] + 256U * src[11];
    for (int flag = 8; flag <= 16; flag *= 2) {
        if (src[3] & flag) {
            while (pos < end && src[pos] != 0) pos++;
            pos++;
        }
    }
    if (src[3] & 2) pos += 2;
    uint32_t size = le32(src + end + 4);
    if (pos >= end || !size || size > MAX_JSON) return NULL;
    uint8_t *out = malloc(size + 1);
    if (!out) return NULL;
#ifdef ESP_PLATFORM
    bool ok = tinfl_decompress_mem_to_mem(out, size, src + pos, end - pos, 0) == size &&
              esp_rom_crc32_le(0, out, size) == le32(src + end);
#else
    z_stream z = {.next_in = (Bytef *)(src + pos), .avail_in = end - pos,
                  .next_out = out, .avail_out = size};
    bool ok = inflateInit2(&z, -15) == Z_OK && inflate(&z, Z_FINISH) == Z_STREAM_END &&
              z.total_out == size && crc32(0, out, size) == le32(src + end);
    inflateEnd(&z);
#endif
    if (!ok) {
        free(out);
        return NULL;
    }
    out[size] = 0;
    return (char *)out;
}

// cJSON stores numbers as doubles. Preserve long integer IDs before parsing,
// taking care to skip quoted and escaped JSON content and decimal exponents.
cJSON *mi_json(const char *text)
{
    if (!text) return NULL;
    if (strncmp(text, "&&&START&&&", 11) == 0) text += 11;
    size_t len = strlen(text);
    if (!len || len > MAX_JSON) return NULL;
    char *copy = malloc(len + len / 8 + 2);
    if (!copy) return NULL;
    char *p = copy;
    bool quoted = false;
    int depth = 0;
    for (const char *s = text; *s;) {
        if (!quoted) {
            if (*s == '{' || *s == '[') depth++;
            if (*s == '}' || *s == ']') depth--;
            if (depth < 0 || depth > 48) {
                mbedtls_platform_zeroize(copy, (size_t)(p - copy));
                free(copy);
                return NULL;
            }
        }
        if (*s == '"') quoted = !quoted;
        if (quoted && *s == '\\' && s[1]) *p++ = *s++;
        else if (!quoted && (*s == '-' || isdigit((unsigned char)*s))) {
            size_t n = strspn(s, "-0123456789.eE+");
            bool exact = n >= 16 && strspn(s, "0123456789") == n;
            if (exact) *p++ = '"';
            memcpy(p, s, n);
            p += n;
            s += n;
            if (exact) *p++ = '"';
            continue;
        }
        *p++ = *s++;
    }
    *p = 0;
    cJSON *root = cJSON_ParseWithOpts(copy, NULL, true);
    mbedtls_platform_zeroize(copy, (size_t)(p - copy));
    free(copy);
    return root;
}

cJSON *mi_decode(char *body, const uint8_t key[32])
{
    if (!body) return NULL;
    while (isspace((unsigned char)*body)) body++;
    if (*body == '{' || *body == '&') return mi_json(body);
    size_t len = strlen(body), n = 0;
    uint8_t *raw = malloc(len + 1);
    if (!raw) return NULL;
    cJSON *root = NULL;
    if (mbedtls_base64_decode(raw, len, &n, (const uint8_t *)body, len) == 0 && n > 1) {
        rc4_skip(key, 32, 1024, raw, n);
        raw[n] = 0;
        if (raw[0] == 0x1f && raw[1] == 0x8b) {
            char *plain = gunzip(raw, n);
            root = mi_json(plain);
            free(plain);
        } else root = mi_json((char *)raw);
    }
    mbedtls_platform_zeroize(raw, n <= len ? n : len);
    free(raw);
    return root;
}

bool mi_account_url(const char *url)
{
    if (!url || strncmp(url, "https://", 8) || strlen(url) > 4096 ||
        strpbrk(url, " \r\n\t\\#")) return false;
    const char *host = url + 8, *slash = strchr(host, '/');
    if (!slash || slash == host || slash - host > 253) return false;
    for (const char *c = host; c < slash; c++) {
        if (!isalnum((unsigned char)*c) && *c != '-' && *c != '.') return false;
    }
    const char *suffixes[] = {".xiaomi.com", ".mijia.tech", ".mi.com"};
    for (int i = 0; i < 3; i++) {
        size_t n = strlen(suffixes[i]);
        if ((size_t)(slash - host) > n && !memcmp(slash - n, suffixes[i], n)) return true;
    }
    return false;
}

bool mi_spec_urn(const char *urn)
{
    const char *prefix = "urn:miot-spec-v2:device:";
    if (!urn || strncmp(urn, prefix, strlen(prefix)) || strlen(urn) >= 192) return false;
    for (const char *s = urn; *s; s++) {
        if (!isalnum((unsigned char)*s) && !strchr(":._-", *s)) return false;
    }
    return urn[strlen(prefix)] != 0;
}
