#include "props.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

static bool valid_did(const char *did)
{
    if (!did || !*did) return false;
    for (size_t i = 0; did[i]; ++i) {
        if (i >= 63 || (unsigned char)did[i] < 33 || (unsigned char)did[i] > 126) return false;
    }
    return true;
}

static bool valid_ids(const spec_prop_t *p)
{
    return p && p->siid > 0 && p->siid <= UINT16_MAX && p->piid > 0 && p->piid <= UINT16_MAX;
}

static int batch_size(const spec_t *spec, int start, int count)
{
    if (!spec || spec->count > SPEC_MAX_PROPS || start < 0 || start >= spec->count || count <= 0) {
        return 0;
    }
    const int remaining = spec->count - start;
    return count < remaining ? count : remaining;
}

static char *request(const char *did, const spec_prop_t *props, int n, const double *value)
{
    if (!valid_did(did)) return NULL;
    char *body = NULL;
    cJSON *root = cJSON_CreateObject();
    cJSON *params = root ? cJSON_AddArrayToObject(root, "params") : NULL;
    if (!params || (!value && !cJSON_AddNumberToObject(root, "datasource", 1))) goto done;
    for (int i = 0; i < n; ++i) {
        const spec_prop_t *p = &props[i];
        if (!valid_ids(p)) goto done;
        cJSON *item = cJSON_CreateObject();
        if (!cJSON_AddItemToArray(params, item)) {
            cJSON_Delete(item);
            goto done;
        }
        if (!cJSON_AddStringToObject(item, "did", did) ||
            !cJSON_AddNumberToObject(item, "siid", p->siid) ||
            !cJSON_AddNumberToObject(item, "piid", p->piid)) goto done;
        if (value) {
            cJSON *field = p->kind == SPEC_BOOL
                ? cJSON_AddBoolToObject(item, "value", *value != 0)
                : cJSON_AddNumberToObject(item, "value", *value);
            if (!field) goto done;
        }
    }
    body = cJSON_PrintUnformatted(root);
done:
    cJSON_Delete(root);
    return body;
}

char *props_get(const char *did, const spec_t *spec, int start, int count)
{
    int n = batch_size(spec, start, count);
    return n ? request(did, &spec->props[start], n, NULL) : NULL;
}

char *props_set(const char *did, const spec_prop_t *prop, double value)
{
    if (!prop || !prop->known || !spec_can_write(prop, value)) return NULL;
    return request(did, prop, 1, &value);
}

// A duplicated key is ambiguous even if the first occurrence looks valid.
static const cJSON *field(const cJSON *obj, const char *key)
{
    if (!cJSON_IsObject(obj)) return NULL;
    const cJSON *found = NULL, *item;
    cJSON_ArrayForEach(item, obj) {
        if (item->string && !strcmp(item->string, key)) {
            if (found) return NULL;
            found = item;
        }
    }
    return found;
}

static bool matches(const cJSON *item, const char *did, const spec_prop_t *p)
{
    const char *id = cJSON_GetStringValue(field(item, "did"));
    const cJSON *siid = field(item, "siid"), *piid = field(item, "piid");
    return id && !strcmp(did, id) &&
           cJSON_IsNumber(siid) && siid->valuedouble == p->siid &&
           cJSON_IsNumber(piid) && piid->valuedouble == p->piid;
}

static bool read_one(const cJSON *result, const char *did, spec_prop_t *p)
{
    const cJSON *row = NULL, *item;
    cJSON_ArrayForEach(item, result) {
        if (!matches(item, did, p)) continue;
        if (row) return false;
        row = item;
    }
    const cJSON *code = field(row, "code"), *value = field(row, "value");
    if (!cJSON_IsNumber(code) || code->valuedouble != 0) return false;
    if (p->kind == SPEC_BOOL) {
        if (!cJSON_IsBool(value)) return false;
        p->value = cJSON_IsTrue(value) ? 1 : 0;
        return true;
    }
    if (!cJSON_IsNumber(value) || !isfinite(value->valuedouble)) return false;
    const double n = value->valuedouble;
    if (p->kind == SPEC_ENUM) {
        if (p->option_count <= 0 || p->option_count > SPEC_MAX_OPTIONS) return false;
        int i = 0;
        while (i < p->option_count && p->options[i].value != n) ++i;
        if (i == p->option_count) return false;
    } else if (p->kind == SPEC_NUMBER) {
        if (p->step > 0 && (n < p->min || n > p->max)) return false;
    } else {
        return false;
    }
    p->value = n;
    return true;
}

int props_read(const cJSON *result, const char *did, spec_t *spec, int start, int count)
{
    const int n = batch_size(spec, start, count);
    const bool valid = cJSON_IsArray(result) && valid_did(did);
    int known = 0;
    for (int i = 0; i < n; ++i) {
        spec_prop_t *p = &spec->props[start + i];
        p->value = 0;
        p->known = valid && valid_ids(p) && read_one(result, did, p);
        if (p->known) ++known;
    }
    return known;
}

bool props_accepted(const cJSON *result, const char *did, const spec_prop_t *prop)
{
    if (!valid_did(did) || !valid_ids(prop) || !cJSON_IsArray(result) ||
        cJSON_GetArraySize(result) != 1) return false;
    const cJSON *row = cJSON_GetArrayItem(result, 0);
    const cJSON *code = field(row, "code");
    return matches(row, did, prop) && cJSON_IsNumber(code) &&
           (code->valuedouble == 0 || code->valuedouble == 1);
}
