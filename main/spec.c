#include "spec.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define LEN(a) (sizeof(a) / sizeof((a)[0]))
#define ITEM(obj, key) cJSON_GetObjectItemCaseSensitive((obj), (key))

typedef struct { const char *key, *label; } label_t;

// Only expose recognized standard properties. Vendor actions, opaque numbers,
// write-only commands and strings are not safe generic controls.
static const label_t properties[] = {
    {"brightness", "亮度"}, {"color-temperature", "色温"}, {"mode", "模式"},
    {"target-temperature", "目标温度"}, {"target-humidity", "目标湿度"},
    {"fan-level", "风速"}, {"speed-level", "速度"}, {"horizontal-swing", "左右摆风"},
    {"vertical-swing", "上下摆风"}, {"horizontal-angle", "水平角度"},
    {"vertical-angle", "垂直角度"}, {"eco", "节能"}, {"sleep-mode", "睡眠模式"},
    {"soft-wind", "柔风"}, {"heater", "辅助加热"}, {"dryer", "干燥"},
    {"physical-controls-locked", "童锁"}, {"default-power-on-state", "通电状态"},
    {"input-control", "信号源"}, {"volume", "音量"}, {"mute", "静音"},
    {"night-shot", "夜视"}, {"wdr-mode", "宽动态"}, {"image-rollover", "画面翻转"},
    {"glimmer-full-color", "微光全彩"}, {"recording-mode", "录像模式"},
    {"motion-tracking", "移动追踪"}, {"human-tracking", "人形追踪"},
    {"time-watermark", "时间水印"}, {"motion-detection", "移动侦测"},
    {"detection-sensitivity", "侦测灵敏度"}, {"alarm-interval", "报警间隔"},
    {"human-detection", "人形检测"}, {"storage-free-space", "可用空间"},
    {"temperature", "温度"}, {"relative-humidity", "相对湿度"}, {"humidity", "湿度"},
    {"co2-density", "二氧化碳"}, {"pm2.5-density", "PM2.5"}, {"pm10-density", "PM10"},
    {"air-quality", "空气质量"}, {"illumination", "光照度"}, {"battery-level", "电量"},
    {"contact-state", "门窗状态"}, {"motion-state", "移动状态"},
    {"no-motion-duration", "无人时长"}, {"occupancy-status", "有人状态"},
    {"power-consumption", "用电量"}, {"electric-power", "功率"},
    {"electric-current", "电流"}, {"voltage", "电压"}, {"status", "状态"},
};

static const label_t units[] = {
    {"percentage", "%"}, {"celsius", "°C"}, {"fahrenheit", "°F"}, {"kelvin", "K"},
    {"arcdegrees", "°"}, {"lux", "lx"}, {"ppm", "ppm"}, {"watt", "W"},
    {"kilowatt-hour", "kWh"}, {"watt-hour", "Wh"}, {"volt", "V"}, {"ampere", "A"},
    {"microgram-per-cubic-meter", "µg/m³"}, {"seconds", "秒"}, {"minutes", "分钟"},
    {"hours", "小时"}, {"none", ""},
};

static const label_t options[] = {
    {"on", "开"}, {"off", "关"}, {"open", "开"}, {"close", "关"}, {"auto", "自动"},
    {"cool", "制冷"}, {"heat", "制热"}, {"fan", "送风"}, {"dry", "除湿"},
    {"low", "低"}, {"medium", "中"}, {"middle", "中"}, {"high", "高"},
    {"natural wind", "自然风"}, {"straight wind", "直吹"}, {"sleep", "睡眠"},
    {"lighting", "照明"}, {"night light", "夜灯"}, {"warmth", "暖光"},
    {"default", "默认"}, {"normal", "正常"}, {"all record", "持续录像"},
    {"motion record", "移动录像"}, {"no record", "不录像"},
    {"level1", "一档"}, {"level2", "二档"}, {"level3", "三档"}, {"level4", "四档"},
    {"level5", "五档"}, {"level6", "六档"}, {"level7", "七档"}, {"level8", "八档"},
    {"level9", "九档"}, {"level10", "十档"},
};

static const char *lookup(const label_t *table, size_t count, const char *key)
{
    for (size_t i = 0; key && i < count; ++i) {
        if (strcasecmp(table[i].key, key) == 0) return table[i].label;
    }
    return NULL;
}

// Extract only the exact name field of an urn:miot-spec-v2:... type.
static bool urn_name(const cJSON *obj, const char *prefix, char name[48])
{
    const char *s = cJSON_GetStringValue(ITEM(obj, "type"));
    const size_t n = strlen(prefix);
    if (!s || strncmp(s, prefix, n) != 0) return false;
    s += n;
    const char *end = strchr(s, ':');
    if (!end || end == s || end - s >= 48) return false;
    memcpy(name, s, end - s);
    name[end - s] = '\0';
    return true;
}

static bool can_access(const cJSON *item, const char *permission)
{
    const cJSON *access = ITEM(item, "access"), *v;
    if (!cJSON_IsArray(access)) return false;
    cJSON_ArrayForEach(v, access) {
        if (cJSON_IsString(v) && !strcmp(v->valuestring, permission)) return true;
    }
    return false;
}

static int iid(const cJSON *obj)
{
    const cJSON *v = ITEM(obj, "iid");
    if (!cJSON_IsNumber(v) || v->valuedouble != v->valueint ||
        v->valueint < 1 || v->valueint > UINT16_MAX) return 0;
    return v->valueint;
}

static bool is_duplicate(const cJSON *array, const cJSON *obj, int id)
{
    const cJSON *other;
    cJSON_ArrayForEach(other, array) {
        if (other != obj && iid(other) == id) return true;
    }
    return false;
}

typedef struct { const char *type; double min, max; bool integer; } format_t;

static const format_t *numeric_format(const char *type)
{
    static const format_t formats[] = {
        {"uint8", 0, UINT8_MAX, true}, {"uint16", 0, UINT16_MAX, true},
        {"uint32", 0, UINT32_MAX, true}, {"int8", INT8_MIN, INT8_MAX, true},
        {"int16", INT16_MIN, INT16_MAX, true}, {"int32", INT32_MIN, INT32_MAX, true},
        {"int", INT32_MIN, INT32_MAX, true}, {"float", -1e12, 1e12, false},
    };
    for (size_t i = 0; i < LEN(formats); ++i) {
        if (!strcmp(type, formats[i].type)) return &formats[i];
    }
    return NULL;
}

static bool valid_number(const cJSON *num, const format_t *fmt)
{
    if (!cJSON_IsNumber(num)) return false;
    const double value = num->valuedouble;
    return isfinite(value) && value >= fmt->min && value <= fmt->max &&
           (!fmt->integer || (double)(int64_t)value == value);
}

static bool parse_options(const cJSON *list, const format_t *fmt, spec_prop_t *p)
{
    if (!cJSON_IsArray(list)) return false;
    const cJSON *entry;
    cJSON_ArrayForEach(entry, list) {
        const cJSON *value = ITEM(entry, "value");
        if (p->option_count == SPEC_MAX_OPTIONS || !valid_number(value, fmt)) return false;
        spec_option_t *option = &p->options[p->option_count];
        option->value = value->valuedouble;
        const char *text = cJSON_GetStringValue(ITEM(entry, "description"));
        while (text && *text == ' ') ++text;
        const char *translated = lookup(options, LEN(options), text);
        if (translated) text = translated;
        if (!text || !*text || strlen(text) >= sizeof(option->name) || strpbrk(text, "\n\r\t")) {
            snprintf(option->name, sizeof(option->name), "%.15g", option->value);
        } else {
            strcpy(option->name, text);
        }
        for (int i = 0; i < p->option_count; ++i) {
            if (p->options[i].value == option->value) return false;
        }
        ++p->option_count;
    }
    p->kind = SPEC_ENUM;
    return p->option_count > 0;
}

static bool parse_format(const cJSON *item, spec_prop_t *p)
{
    const char *type = cJSON_GetStringValue(ITEM(item, "format"));
    const cJSON *list = ITEM(item, "value-list"), *range = ITEM(item, "value-range");
    if (!type || (list && range)) return false;
    p->writable = can_access(item, "write");
    if (!strcmp(type, "bool")) {
        p->kind = SPEC_BOOL;
        p->max = p->step = 1;
        return !list && !range;
    }
    const format_t *fmt = numeric_format(type);
    if (!fmt) return false;
    if (list) return parse_options(list, fmt, p);

    p->kind = SPEC_NUMBER;
    if (!range) {
        p->writable = false;
        return true;
    }
    if (!cJSON_IsArray(range) || cJSON_GetArraySize(range) != 3) return false;
    const cJSON *min = cJSON_GetArrayItem(range, 0);
    const cJSON *max = cJSON_GetArrayItem(range, 1);
    const cJSON *step = cJSON_GetArrayItem(range, 2);
    if (!valid_number(min, fmt) || !valid_number(max, fmt) || !valid_number(step, fmt)) return false;
    p->min = min->valuedouble;
    p->max = max->valuedouble;
    p->step = step->valuedouble;
    if (p->step <= 0 || p->min >= p->max || p->step > p->max - p->min) return false;
    return true;
}

bool spec_can_write(const spec_prop_t *p, double value)
{
    if (!p || !p->writable || !isfinite(value)) return false;
    if (p->kind == SPEC_BOOL) return value == 0 || value == 1;
    if (p->kind == SPEC_ENUM) {
        if (p->option_count > SPEC_MAX_OPTIONS) return false;
        for (int i = 0; i < p->option_count; ++i) {
            if (p->options[i].value == value) return true;
        }
        return false;
    }
    if (p->kind != SPEC_NUMBER || !isfinite(p->min) || !isfinite(p->max) ||
        !isfinite(p->step) || p->step <= 0 || value < p->min || value > p->max) return false;
    const double ticks = (value - p->min) / p->step;
    return ticks < 0x1p53 && fabs(ticks - (double)(int64_t)(ticks + 0.5)) < 1e-9;
}

static bool main_service(const char *device, const char *service)
{
    if (!strcmp(device, service)) return true;
    if (!strcmp(service, "switch")) {
        return !strcmp(device, "outlet") || !strcmp(device, "power-strip");
    }
    return !strcmp(device, "camera") && !strcmp(service, "camera-control");
}

// An indicator lamp or fresh-air module may have its own writable 'on'.
// Keep its actual service name and never treat it as the device's switch.
static int name_and_rank(const char *device, const char *service, const char *key,
                         spec_prop_t *p)
{
    const bool main = main_service(device, service);
    if (!strcmp(key, "on")) {
        if (p->kind != SPEC_BOOL) return -1;
        if (main) {
            p->primary = true;
            strcpy(p->name, "电源");
            return 0;
        }
        static const label_t auxiliary[] = {
            {"indicator-light", "指示灯"}, {"air-fresh", "新风"},
            {"night-light", "夜灯"}, {"screen", "屏幕"},
        };
        const char *aux = lookup(auxiliary, LEN(auxiliary), service);
        if (!aux) return -1;
        strcpy(p->name, aux);
        return 5;
    }
    const char *label = lookup(properties, LEN(properties), key);
    if (!label) return -1;
    const char *prefix = "";
    if (!strcmp(service, "indicator-light")) prefix = "指示灯";
    else if (!strcmp(service, "air-fresh")) prefix = "新风";
    else if (!strcmp(service, "memory-card-management")) prefix = "存储卡";
    else if (!strcmp(service, "screen")) prefix = "屏幕";
    else if (!strcmp(service, "ai-detection")) prefix = "AI ";
    else if (!strcmp(service, "nas")) prefix = "NAS ";
    snprintf(p->name, sizeof(p->name), "%s%s", prefix, label);
    if (!strcmp(key, "status")) p->writable = false;
    if (main && (!strcmp(key, "target-temperature") || !strcmp(key, "brightness") ||
                 !strcmp(key, "fan-level") || !strcmp(key, "input-control"))) return 1;
    if (main || !strcmp(service, "fan-control") || !strcmp(service, "speaker")) return 2;
    if (!strcmp(service, "environment") || !strcmp(service, "power-consumption")) return 3;
    return *prefix ? 5 : 4;
}

// Stable, bounded insertion so a long tail of settings cannot crowd out a
// power switch that appears late in the JSON.
static void insert(spec_t *out, int ranks[], const spec_prop_t *p, int rank)
{
    int index = out->count;
    while (index && ranks[index - 1] > rank) --index;
    if (index == SPEC_MAX_PROPS) return;
    if (out->count < SPEC_MAX_PROPS) ++out->count;
    for (int j = out->count - 1; j > index; --j) {
        out->props[j] = out->props[j - 1];
        ranks[j] = ranks[j - 1];
    }
    out->props[index] = *p;
    ranks[index] = rank;
}

bool spec_parse(const cJSON *json, spec_t *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    const cJSON *services = ITEM(json, "services"), *service;
    if (!cJSON_IsArray(services)) return false;
    char device[48] = "";
    urn_name(json, "urn:miot-spec-v2:device:", device);
    int ranks[SPEC_MAX_PROPS];
    cJSON_ArrayForEach(service, services) {
        char svc[48];
        const int siid = iid(service);
        const cJSON *props = ITEM(service, "properties"), *item;
        if (!siid || !cJSON_IsArray(props) || is_duplicate(services, service, siid) ||
            !urn_name(service, "urn:miot-spec-v2:service:", svc) ||
            !strcmp(svc, "device-information")) continue;
        cJSON_ArrayForEach(item, props) {
            char key[48];
            const int piid = iid(item);
            if (!piid || !can_access(item, "read") || is_duplicate(props, item, piid) ||
                !urn_name(item, "urn:miot-spec-v2:property:", key)) continue;
            spec_prop_t p = { .siid = siid, .piid = piid };
            if (!parse_format(item, &p)) continue;
            const int rank = name_and_rank(device, svc, key, &p);
            if (rank < 0) continue;
            const char *unit = lookup(units, LEN(units), cJSON_GetStringValue(ITEM(item, "unit")));
            if (unit) strcpy(p.unit, unit);
            insert(out, ranks, &p, rank);
        }
    }
    // Some cameras repeat a sensitivity setting and multi-gang switches have
    // several independent outputs. Distinguish them without guessing a side.
    bool repeated[SPEC_MAX_PROPS] = {false};
    for (int i = 0; i < out->count; ++i) {
        spec_prop_t *p = &out->props[i];
        for (int j = i + 1; j < out->count; ++j) {
            if (!strcmp(p->name, out->props[j].name)) repeated[i] = repeated[j] = true;
        }
        if (!repeated[i]) continue;
        if (p->primary) strcpy(p->name, "开关");
        p->primary = false;
        const size_t len = strlen(p->name);
        snprintf(p->name + len, sizeof(p->name) - len, " %d.%d", p->siid, p->piid);
    }
    return out->count != 0;
}
