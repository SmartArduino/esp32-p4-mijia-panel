#include "props.h"

#include <assert.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define DID "blt.12_ABC"
#define FIELD(obj, name) cJSON_GetObjectItemCaseSensitive(obj, name)
#define ROW(id, s, p, extra) "{\"did\":\"" id "\",\"siid\":" #s ",\"piid\":" #p "," extra "}"
#define POWER(extra) ROW(DID, 2, 1, extra)
#define OK "\"code\":0"
#define TRUE_ROW POWER(OK ",\"value\":true")

static spec_t spec = {
    .count = 4,
    .props = {
        {.siid = 2, .piid = 1, .kind = SPEC_BOOL, .writable = true},
        {.siid = 2, .piid = 4, .kind = SPEC_NUMBER, .min = 16, .max = 31,
         .step = 0.5, .writable = true},
        {.siid = 2, .piid = 2, .kind = SPEC_ENUM, .option_count = 2,
         .options = {{.value = 0}, {.value = 3}}, .writable = true},
        {.siid = 6, .piid = 1, .kind = SPEC_BOOL},
    }
};

static cJSON *parse_body(char *body)
{
    assert(body);
    cJSON *json = cJSON_Parse(body);
    cJSON_free(body);
    assert(json && cJSON_IsArray(FIELD(json, "params")));
    return json;
}

static void test_batch(void)
{
    cJSON *json = parse_body(props_get(DID, &spec, 1, 2));
    const cJSON *params = FIELD(json, "params");
    assert(cJSON_GetNumberValue(FIELD(json, "datasource")) == 1);
    assert(cJSON_GetArraySize(params) == 2);
    for (int i = 0; i < 2; ++i) {
        const cJSON *item = cJSON_GetArrayItem(params, i);
        assert(!strcmp(cJSON_GetStringValue(FIELD(item, "did")), DID));
        assert(cJSON_GetNumberValue(FIELD(item, "siid")) == 2);
        assert(cJSON_GetNumberValue(FIELD(item, "piid")) == spec.props[i + 1].piid);
        assert(!FIELD(item, "value"));
    }
    cJSON_Delete(json);
    json = parse_body(props_get(DID, &spec, 3, INT_MAX));
    assert(cJSON_GetArraySize(FIELD(json, "params")) == 1);
    cJSON_Delete(json);
    assert(!props_get(NULL, &spec, 0, 1) && !props_get("", &spec, 0, 1));
    assert(!props_get(DID, NULL, 0, 1) && !props_get(DID, &spec, -1, 3));
    assert(!props_get(DID, &spec, 0, 0) && !props_get(DID, &spec, 4, 1));
    assert(!props_get(DID, &spec, INT_MAX, INT_MAX));
    spec.count = SPEC_MAX_PROPS + 1;
    assert(!props_get(DID, &spec, 0, 1));
    spec.count = 4;
}

static void test_read(void)
{
    // Unordered and mixed by service and device, including a foreign result.
    cJSON *result = cJSON_Parse("["
        ROW(DID, 6, 1, OK ",\"value\":false") ","
        ROW(DID, 2, 2, OK ",\"value\":3") ","
        ROW("other", 2, 1, OK ",\"value\":false") ","
        TRUE_ROW "," ROW(DID, 2, 4, OK ",\"value\":22.5") "]");
    assert(result && props_read(result, DID, &spec, 0, INT_MAX) == 4);
    cJSON_Delete(result);
    assert(spec.props[0].known && spec.props[0].value == 1);
    assert(spec.props[1].known && spec.props[1].value == 22.5);
    assert(spec.props[2].known && spec.props[2].value == 3);
    assert(spec.props[3].known && spec.props[3].value == 0);
    result = cJSON_Parse("[" ROW(DID, 2, 2, OK ",\"value\":0") "]");
    assert(props_read(result, DID, &spec, 1, 2) == 1);
    cJSON_Delete(result);
    assert(!spec.props[1].known && spec.props[2].known && spec.props[2].value == 0);
    assert(spec.props[0].known && spec.props[3].known);
    result = cJSON_Parse("[" ROW(DID, 2, 2, OK ",\"value\":1") ","
                         ROW(DID, 2, 4, OK ",\"value\":99") "]");
    assert(props_read(result, DID, &spec, 1, 2) == 0);
    cJSON_Delete(result);
    assert(!spec.props[1].known && !spec.props[2].known);
    assert(props_read(NULL, DID, &spec, 0, 4) == 0);
    for (int i = 0; i < spec.count; ++i) assert(!spec.props[i].known);
}

static void test_invalid(void)
{
    static const char *cases[] = {
        "{}", "[]", "[" TRUE_ROW "," TRUE_ROW "]",
        "[" TRUE_ROW "," POWER("\"code\":-1") "]",
        "[" POWER("\"code\":1,\"value\":true") "]",
        "[" POWER("\"code\":\"0\",\"value\":true") "]",
        "[" POWER(OK ",\"value\":1") "]",
        "[" POWER(OK ",\"value\":\"true\"") "]",
        "[" POWER(OK ",\"value\":null") "]",
        "[" POWER(OK ",\"value\":false,\"value\":true") "]",
        "[" POWER("\"value\":true") "]", "[" POWER(OK) "]",
        "[" ROW("other", 2, 1, OK ",\"value\":true") "]",
        "[" ROW(DID, 2.5, 1, OK ",\"value\":true") "]",
        "[" ROW(DID, 2, 2, OK ",\"value\":true") "]",
        "[{\"siid\":2,\"piid\":1,\"code\":0,\"value\":true}]",
    };
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        cJSON *result = cJSON_Parse(cases[i]);
        spec.props[0].known = true;
        assert(result && props_read(result, DID, &spec, 0, 1) == 0);
        assert(!spec.props[0].known);
        cJSON_Delete(result);
    }
}

static void test_write(void)
{
    spec_prop_t *p = spec.props;
    p[0].known = false;
    assert(!props_set(DID, p, 1));
    for (int i = 0; i < spec.count; ++i) p[i].known = true;
    assert(!props_set(DID, &p[3], 1) && !props_set(DID, p, -1));
    assert(!props_set(DID, &p[1], 25.25) && !props_set(DID, &p[1], NAN));
    assert(!props_set(DID, &p[2], 2) && !props_set("", p, 1));
    assert(!props_set(DID, NULL, 1));
    for (int i = 0; i < 4; ++i) {
        const double target[] = {0, 1, 22.5, 3};
        const spec_prop_t *prop = &p[i ? i - 1 : 0];
        cJSON *json = parse_body(props_set(DID, prop, target[i]));
        const cJSON *params = FIELD(json, "params");
        assert(!FIELD(json, "datasource") && cJSON_GetArraySize(params) == 1);
        const cJSON *item = cJSON_GetArrayItem(params, 0);
        assert(!strcmp(cJSON_GetStringValue(FIELD(item, "did")), DID));
        assert(cJSON_GetNumberValue(FIELD(item, "siid")) == prop->siid);
        assert(cJSON_GetNumberValue(FIELD(item, "piid")) == prop->piid);
        const cJSON *value = FIELD(item, "value");
        if (i == 0) assert(cJSON_IsFalse(value));
        else if (i == 1) assert(cJSON_IsTrue(value));
        else assert(cJSON_GetNumberValue(value) == target[i]);
        cJSON_Delete(json);
    }
}

static void test_acceptance(void)
{
    static const char *cases[] = {
        "[" POWER(OK) "]", "[" POWER("\"code\":1") "]",
        "[" POWER("\"code\":-1") "]", "[" POWER("\"code\":2") "]",
        "[" POWER("\"code\":false") "]", "[" POWER(OK ",\"code\":-1") "]",
        "[" POWER("\"value\":true") "]", "[" POWER(OK) "," POWER(OK) "]",
        "[" ROW("other", 2, 1, OK) "]", "[" ROW(DID, 6, 1, OK) "]",
        "[" ROW(DID, 2, 4, OK) "]", "[]", "{}",
    };
    spec.props[0].value = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        cJSON *result = cJSON_Parse(cases[i]);
        assert(result && props_accepted(result, DID, spec.props) == (i < 2));
        assert(spec.props[0].value == 0);  // An acknowledgment never updates state.
        cJSON_Delete(result);
    }
    assert(!props_accepted(NULL, DID, spec.props));
}

int main(void)
{
    test_batch();
    test_read();
    test_invalid();
    test_write();
    test_acceptance();
    puts("props tests passed");
    return 0;
}
