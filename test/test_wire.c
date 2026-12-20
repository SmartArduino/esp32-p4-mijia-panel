#include "wire.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIELD(obj, name) cJSON_GetObjectItemCaseSensitive((obj), (name))

static void test_json(void)
{
    cJSON *obj = mi_json("&&&START&&&\n{\"id\":18446744073709551615,"
        "\"owner\":123456789012345,\"edge\":1234567890123456,"
        "\"text\":\"\\\"1234567890123456789\\\"\\\\end\","
        "\"values\":[1234567890123456.25,1.234567890123456e+2,-7,true,"
        "\"001234567890123456\",9007199254740993]}");
    assert(obj && !strcmp(cJSON_GetStringValue(FIELD(obj, "id")), "18446744073709551615"));
    assert(cJSON_GetNumberValue(FIELD(obj, "owner")) == 123456789012345.);
    assert(!strcmp(cJSON_GetStringValue(FIELD(obj, "edge")), "1234567890123456"));
    assert(!strcmp(cJSON_GetStringValue(FIELD(obj, "text")), "\"1234567890123456789\"\\end"));
    const cJSON *values = FIELD(obj, "values");
    assert(cJSON_IsNumber(cJSON_GetArrayItem(values, 0)));
    assert(cJSON_IsNumber(cJSON_GetArrayItem(values, 1)));
    assert(cJSON_GetNumberValue(cJSON_GetArrayItem(values, 2)) == -7);
    assert(cJSON_IsTrue(cJSON_GetArrayItem(values, 3)));
    assert(!strcmp(cJSON_GetStringValue(cJSON_GetArrayItem(values, 4)), "001234567890123456"));
    assert(!strcmp(cJSON_GetStringValue(cJSON_GetArrayItem(values, 5)), "9007199254740993"));
    cJSON_Delete(obj);
    assert(!mi_json(NULL) && !mi_json("") && !mi_json("&&&START&&&"));
    char nested[101] = {0};
    memset(nested, '[', 50);
    memset(nested + 50, ']', 50);
    assert(!mi_json(nested));
    assert(!mi_json("{") && !mi_json("{} trailing") && !mi_json("{\"x\":\"a\\"));
    size_t n = 1024 * 1024;
    char *large = malloc(n + 2);
    assert(large);
    memset(large, ' ', n + 1);
    large[0] = '{';
    large[1] = '}';
    large[n + 1] = 0;
    assert(!mi_json(large));
    large[n] = 0;
    obj = mi_json(large);
    assert(obj);
    cJSON_Delete(obj);
    free(large);
}

static void test_urls(void)
{
    assert(mi_account_url("https://account.xiaomi.com/longPolling/loginUrl?x=1"));
    assert(mi_account_url("https://api.mijia.tech/app/"));
    assert(mi_account_url("https://api.io.mi.com/app/"));
    const char *bad[] = {
        NULL, "", "http://account.xiaomi.com/", "https://account.xiaomi.com",
        "https://notxiaomi.com/", "https://account.xiaomi.com.example.invalid/",
        "https://example.invalid@account.xiaomi.com/", "https://account.xiaomi.com@bad.invalid/",
        "https://account.xiaomi.com:444/", "https://account.xiaomi.com/#fragment",
        "https://account.xiaomi.com/\\", "https://account.xiaomi.com/\r\n", "https:///empty"
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); ++i) assert(!mi_account_url(bad[i]));
    assert(mi_spec_urn("urn:miot-spec-v2:device:light:0000A001:example-v1:1"));
    assert(!mi_spec_urn(NULL) && !mi_spec_urn("urn:miot-spec-v2:device:"));
    assert(!mi_spec_urn("urn:miot-spec-v2:service:light:1"));
    assert(!mi_spec_urn("urn:miot-spec-v2:device:light?a=1"));
    assert(!mi_spec_urn("urn:miot-spec-v2:device:light/other"));
    char long_urn[193] = "urn:miot-spec-v2:device:";
    memset(long_urn + strlen(long_urn), 'a', 192 - strlen(long_urn));
    assert(!mi_spec_urn(long_urn));
}

static void check_response(char *body, const uint8_t key[32])
{
    cJSON *obj = mi_decode(body, key);
    assert(obj && cJSON_GetNumberValue(FIELD(obj, "code")) == 0);
    const cJSON *prop = cJSON_GetArrayItem(FIELD(obj, "result"), 0);
    assert(prop && !strcmp(cJSON_GetStringValue(FIELD(prop, "did")), "fake.1"));
    assert(cJSON_GetNumberValue(FIELD(prop, "siid")) == 2);
    assert(cJSON_GetNumberValue(FIELD(prop, "piid")) == 1);
    assert(cJSON_IsTrue(FIELD(prop, "value")));
    assert(cJSON_GetNumberValue(FIELD(prop, "code")) == 0);
    cJSON_Delete(obj);
}

// Offline fixtures from an independent Python implementation using cryptography,
// hashlib, urllib.parse and gzip. The protocol field order follows MiotCloud.rc4_params:
// https://github.com/al-one/hass-xiaomi-miot/blob/master/custom_components/xiaomi_miot/core/xiaomi_cloud.py
// Synthetic bytes 0..15 and a fixed nonce are for this isolated host test only.
static void test_wire(void)
{
    const char *uri = "/miotspec/prop/get";
    const char *json = "{\"params\":[{\"did\":\"fake.1\",\"siid\":2,\"piid\":1}],\"datasource\":1}";
    const uint8_t nonce[] = {251, 255, 127, 1, 2, 3, 4, 5, 6, 7, 8, 9};
    const char *expected =
        "data=L7tDyAjGmmD3r3Y1SDYAF3CV6hnwoK1jNXqQhnk%2FqAST4SbLh3BlJQVHRZ6EKGcZM9qicncPWhwlHhK9WpU%3D"
        "&rc4_hash__=Ecpqzy%2BfmWLj028NGD0fGXn1kjH%2FiKA1bjfLmQ%3D%3D"
        "&signature=cy%2FJpXymn%2B2J9BFKbfeTGkxVmPg%3D"
        "&ssecurity=AAECAwQFBgcICQoLDA0ODw%3D%3D&_nonce=%2B%2F9%2FAQIDBAUGBwgJ";
    uint8_t key[32];
    assert(!mi_form(uri, json, "", nonce, key));
    assert(!mi_form(uri, json, "not base64!", nonce, key));
    char *form = mi_form(uri, json, "AAECAwQFBgcICQoLDA0ODw==", nonce, key);
    assert(form && !strcmp(form, expected));
    free(form);

    char plain[] = "L7tQxh7C1SnluQ88DyEcHyaN8iTq6awkYHqGhmw3qgWf6jbLh3NlJQVHRZ3VVztSPt/0KTVMDRgnF0XiSdKAHX1Y82JGhqo8wHiHZWx7";
    char zipped[] = "SxI7qXqn9xPXaoYYIJwmOgcd+q/A4YJgKpWV9bjcbzb7Eli2F1JGB60rqpytpxoRmb8nnnD0Ja5KOC0i2SxoPaiTTeL3vdPB6/cGrTEBlY8lJIklmA==";
    char bad_crc[] = "SxI7qXqn9xPXaoYYIJwmOgcd+q/A4YJgKpWV9bjcbzb7Eli2F1JGB60rqpytpxoRmb8nnnD0Ja5KOC0i2SxoPaiTTeL3vdPB6/cGrTEGgpsjJIklmA==";
    check_response(plain, key);
    check_response(zipped, key);
    assert(!mi_decode(bad_crc, key));
    assert(!mi_decode(NULL, key) && !mi_decode("!invalid", key));
    char failure[] = " \n&&&START&&&{\"code\":3}";
    cJSON *obj = mi_decode(failure, key);
    assert(obj && cJSON_GetNumberValue(FIELD(obj, "code")) == 3);
    cJSON_Delete(obj);
}

int main(void)
{
    test_json();
    test_urls();
    test_wire();
    puts("wire: PASS (JSON, URL, URN, request, plain/gzip response, CRC)");
    return 0;
}
