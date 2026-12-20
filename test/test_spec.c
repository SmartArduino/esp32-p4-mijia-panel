#include "spec.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define DOC(dev, services) "{\"type\":\"urn:miot-spec-v2:device:" dev ":1:test:1\",\"services\":[" services "]}"
#define SVC(id, name, props) "{\"iid\":" #id ",\"type\":\"urn:miot-spec-v2:service:" name ":1:test:1\",\"properties\":[" props "]}"
#define PROP(id, name, format, rest) "{\"iid\":" #id ",\"type\":\"urn:miot-spec-v2:property:" name ":1:test:1\",\"format\":\"" format "\"," rest "}"
#define RW "\"access\":[\"read\",\"write\",\"notify\"]"
#define RO "\"access\":[\"read\"]"
#define POWER PROP(1, "on", "bool", RW)

static spec_t parsed;

static void parse(const char *text, int expected)
{
    cJSON *json = cJSON_Parse(text);
    assert(json);
    assert(spec_parse(json, &parsed) == (expected != 0));
    cJSON_Delete(json);
    assert(parsed.count == expected);
    for (int i = 0; i < parsed.count; ++i) assert(!parsed.props[i].known);
}

static void test_ac(void)
{
    parse(DOC("air-conditioner",
        SVC(6, "indicator-light", POWER) ","
        SVC(14, "air-fresh", POWER) ","
        SVC(4, "environment", PROP(7, "temperature", "float", RO)) ","
        SVC(2, "air-conditioner",
            PROP(2, "mode", "uint8", RW ",\"value-list\":["
                 "{\"value\":0,\"description\":\"Cool\"},{\"value\":3,\"description\":\"Heat\"}]") ","
            PROP(4, "target-temperature", "float", RW ",\"unit\":\"celsius\",\"value-range\":[16,31,0.5]") ","
            POWER)), 6);
    const spec_prop_t *p = parsed.props;
    assert(p[0].primary && p[0].siid == 2 && p[0].piid == 1 && p[0].kind == SPEC_BOOL);
    assert(spec_can_write(p, 0) && spec_can_write(p, 1) && !spec_can_write(p, 2));
    assert(p[1].kind == SPEC_NUMBER && !strcmp(p[1].unit, "°C"));
    assert(spec_can_write(&p[1], 27.5) && spec_can_write(&p[1], 31));
    assert(!spec_can_write(&p[1], 31.5) && !spec_can_write(&p[1], 26.25));
    assert(!spec_can_write(&p[1], NAN) && !spec_can_write(&p[1], INFINITY));
    assert(p[2].kind == SPEC_ENUM && p[2].option_count == 2 && !strcmp(p[2].options[0].name, "制冷"));
    assert(spec_can_write(&p[2], 3) && !spec_can_write(&p[2], 1));
    assert(!p[3].writable && !spec_can_write(&p[3], 25));
    assert(!p[4].primary && !strcmp(p[4].name, "指示灯"));
    assert(!p[5].primary && !strcmp(p[5].name, "新风"));
}

static void test_switches(void)
{
    parse(DOC("camera", SVC(3, "indicator-light", POWER) "," SVC(8, "camera-control", POWER)), 2);
    assert(parsed.props[0].primary && parsed.props[0].siid == 8);
    parse(DOC("camera", SVC(7, "ai-detection",
              PROP(14, "detection-sensitivity", "uint8", RW ",\"value-range\":[1,3,1]") ","
              PROP(10, "detection-sensitivity", "uint8", RW ",\"value-range\":[1,3,1]"))), 2);
    assert(strstr(parsed.props[0].name, "7.14") && strstr(parsed.props[1].name, "7.10"));
    parse(DOC("television", SVC(2, "indicator-light", POWER) ","
              SVC(4, "speaker", PROP(2, "mute", "bool", RW))), 2);
    assert(!parsed.props[0].primary && !parsed.props[1].primary);
    parse(DOC("outlet", SVC(7, "switch", POWER)), 1);
    assert(parsed.props[0].primary && parsed.props[0].siid == 7);
    parse(DOC("switch", SVC(2, "switch", POWER) "," SVC(4, "switch", POWER)), 2);
    assert(!parsed.props[0].primary && !parsed.props[1].primary);
    assert(strcmp(parsed.props[0].name, parsed.props[1].name));
    parse(DOC("light", SVC(2, "light", PROP(4, "on", "bool", RO))), 1);
    assert(!spec_can_write(parsed.props, 1));
}

static void test_bounds(void)
{
    parse(DOC("fan", SVC(2, "fan",
        PROP(1, "on", "bool", "\"access\":[\"write\"]") ","
        PROP(2, "fan-level", "uint8", RW ",\"value-range\":[0,100,0]") ","
        PROP(3, "fan-level", "uint8", RW ",\"value-range\":[-1,100,1]") ","
        PROP(4, "mode", "uint8", RW ",\"value-list\":[{\"value\":0},{\"value\":0}]") ","
        PROP(5, "fan-level", "uint8", RW ",\"value-range\":[0,100,0.5]") ","
        PROP(6, "mode", "string", RW) ","
        PROP(7, "fan-level", "uint8", RW ",\"value-range\":[10,1,1]") ","
        PROP(8, "on", "bool", "\"access\":\"read\"") ","
        PROP(9, "mode", "uint8", RW) ","
        PROP(10, "on", "bool", RW) "," PROP(10, "on", "bool", RO) ","
        PROP(0, "on", "bool", RW) "," PROP(1.5, "on", "bool", RW))), 1);
    assert(parsed.props[0].piid == 9 && !parsed.props[0].writable);
    parse(DOC("fan", SVC(2, "fan", POWER) "," SVC(2, "indicator-light", POWER)), 0);
    parse(DOC("light", SVC(2, "light", PROP(2, "brightness", "float", RW ",\"value-range\":[0,1,0.1]"))), 1);
    assert(spec_can_write(parsed.props, 0.1 + 0.2));
    assert(!spec_can_write(parsed.props, 0.25));
    assert(!spec_parse(NULL, &parsed) && parsed.count == 0);
    assert(!spec_parse(NULL, NULL) && !spec_can_write(NULL, 1));
}

static void test_capacity(void)
{
    cJSON *doc = cJSON_Parse(DOC("light", SVC(2, "light", POWER)));
    cJSON *props = cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(doc, "services"), 0), "properties");
    for (int i = 0; i < SPEC_MAX_PROPS + 3; ++i) {
        cJSON *item = cJSON_Parse(PROP(2, "temperature", "float", RO));
        cJSON_SetNumberValue(cJSON_GetObjectItem(item, "iid"), i + 2);
        cJSON_InsertItemInArray(props, 0, item);
    }
    assert(spec_parse(doc, &parsed) && parsed.count == SPEC_MAX_PROPS && parsed.props[0].primary);
    cJSON_Delete(doc);

    doc = cJSON_Parse(DOC("fan", SVC(2, "fan", PROP(2, "mode", "uint8", RW ",\"value-list\":[]"))));
    props = cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(doc, "services"), 0), "properties");
    cJSON *list = cJSON_GetObjectItem(cJSON_GetArrayItem(props, 0), "value-list");
    for (int i = 0; i <= SPEC_MAX_OPTIONS; ++i) {
        cJSON *entry = cJSON_CreateObject();
        cJSON_AddNumberToObject(entry, "value", i);
        cJSON_AddItemToArray(list, entry);
        assert(spec_parse(doc, &parsed) == (i < SPEC_MAX_OPTIONS));
    }
    cJSON_Delete(doc);
}

// Optional one-document smoke test, e.g. curl -fsS <public spec URL> | test_spec --stdin
static int inspect_stdin(void)
{
    char *buf = malloc(256 * 1024 + 1);
    if (!buf) return 1;
    size_t n = fread(buf, 1, 256 * 1024, stdin);
    buf[n] = '\0';
    cJSON *json = cJSON_Parse(buf);
    free(buf);
    bool ok = spec_parse(json, &parsed);
    cJSON_Delete(json);
    for (int i = 0; i < parsed.count; ++i) {
        const spec_prop_t *p = &parsed.props[i];
        printf("%d.%d %s %s%s\n", p->siid, p->piid, p->name,
               p->writable ? "RW" : "RO", p->primary ? " primary" : "");
    }
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--stdin")) return inspect_stdin();
    test_ac();
    test_switches();
    test_bounds();
    test_capacity();
    printf("spec tests passed (%zu bytes per spec_t)\n", sizeof(spec_t));
    return 0;
}
