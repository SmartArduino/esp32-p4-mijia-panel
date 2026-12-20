#include "catalog.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const cJSON *field(const cJSON *obj, const char *key)
{
    return cJSON_GetObjectItemCaseSensitive(obj, key);
}

// IDs are opaque. Reject oversized values instead of silently addressing a
// different device. Integer literals beyond double precision must arrive as strings.
static bool read_id(const cJSON *item, char *out, size_t size)
{
    if (cJSON_IsNumber(item)) {
        double n = item->valuedouble;
        if (!(n >= 0 && n <= 9007199254740991.0) || (uint64_t)n != n) return false;
        int len = snprintf(out, size, "%llu", (unsigned long long)n);
        return len > 0 && (size_t)len < size;
    }
    if (!cJSON_IsString(item) || !item->valuestring || !*item->valuestring) return false;
    const char *s = item->valuestring;
    size_t len = strlen(s);
    if (len >= size) return false;
    for (size_t i = 0; i < len; ++i) {
        if ((unsigned char)s[i] < 33 || (unsigned char)s[i] > 126) return false;
    }
    memcpy(out, s, len + 1);
    return true;
}

// Only validated unsigned decimal IDs may be emitted as JSON number literals.
static bool decimal_id(const char *s)
{
    size_t n = strlen(s);
    return n && s[0] != '0' && strspn(s, "0123456789") == n &&
           (n < 20 || (n == 20 && strcmp(s, "18446744073709551615") <= 0));
}

static bool read_name(const cJSON *obj, char out[80], const char *fallback)
{
    const cJSON *name = field(obj, "name");
    if (name && !cJSON_IsString(name)) return false;
    const char *s = name && *name->valuestring ? name->valuestring : fallback;
    size_t n = strlen(s);
    if (n >= 80) {
        n = 79;
        while (n && ((unsigned char)s[n] & 0xc0) == 0x80) --n;
    }
    memcpy(out, s, n);
    out[n] = '\0';
    return true;
}

static bool read_rooms(catalog_t *cat, const cJSON *rooms)
{
    if (!rooms) return true;
    if (!cJSON_IsArray(rooms)) return false;
    const cJSON *room, *did;
    cJSON_ArrayForEach(room, rooms) {
        if (cat->room_count == CATALOG_MAX_ROOMS) {
            cat->truncated = true;
            break;
        }
        room_t *r = &cat->rooms[cat->room_count];
        if (!read_id(field(room, "id"), r->id, sizeof(r->id)) ||
            !read_name(room, r->name, r->id)) return false;
        const cJSON *dids = field(room, "dids");
        if (dids && !cJSON_IsArray(dids)) return false;
        cJSON_ArrayForEach(did, dids) {
            if (cat->member_count == CATALOG_MAX_DEVICES) {
                cat->truncated = true;
                break;
            }
            int i = cat->member_count++;
            if (!read_id(did, cat->members[i].did, sizeof(cat->members[i].did))) return false;
            cat->members[i].room = cat->room_count;
        }
        ++cat->room_count;
    }
    return true;
}

bool catalog_homes(catalog_t *cat, const cJSON *result, int selected)
{
    if (!cat) return false;
    memset(cat, 0, sizeof(*cat));
    const cJSON *homes = field(result, "homelist");
    if (!cJSON_IsArray(homes)) return false;
    const cJSON *item;
    cJSON_ArrayForEach(item, homes) {
        if (cat->home_count == CATALOG_MAX_HOMES) {
            cat->truncated = true;
            break;
        }
        home_t *h = &cat->homes[cat->home_count];
        if (!read_id(field(item, "id"), h->id, sizeof(h->id)) || !decimal_id(h->id) ||
            !read_id(field(item, "uid"), h->uid, sizeof(h->uid)) || !decimal_id(h->uid) ||
            !read_name(item, h->name, h->id)) goto invalid;
        ++cat->home_count;
    }
    if (cat->home_count == 0) return true;
    if (selected >= 0 && selected < cat->home_count) cat->selected = selected;
    const cJSON *home = cJSON_GetArrayItem(homes, cat->selected);
    if (read_rooms(cat, field(home, "roomlist"))) return true;
invalid:
    memset(cat, 0, sizeof(*cat));
    return false;
}

static const home_t *selected_home(const catalog_t *cat)
{
    if (!cat || cat->selected < 0 || cat->selected >= cat->home_count) return NULL;
    return &cat->homes[cat->selected];
}

static bool optional_model(const cJSON *item, char *out, size_t size)
{
    if (!item || cJSON_IsNull(item)) return true;
    if (!cJSON_IsString(item)) return false;
    return !*item->valuestring || read_id(item, out, size);
}

bool catalog_devices(catalog_t *cat, const cJSON *result)
{
    const cJSON *devices = field(result, "device_info");
    const cJSON *more = field(result, "has_more");
    if (!selected_home(cat) || !cJSON_IsArray(devices) || (more && !cJSON_IsBool(more))) return false;
    char next[sizeof(cat->next_did)] = {0};
    if (cJSON_IsTrue(more) && (!read_id(field(result, "max_did"), next, sizeof(next)) ||
                             strcmp(next, cat->next_did) == 0)) return false;

    // Commit the count and cursor only after validating the complete page.
    int count = cat->device_count;
    const cJSON *item;
    cJSON_ArrayForEach(item, devices) {
        device_t d = {.room = -1};
        const cJSON *online = field(item, "isOnline");
        if (!read_id(field(item, "did"), d.did, sizeof(d.did)) ||
            !read_name(item, d.name, d.did) ||
            !optional_model(field(item, "model"), d.model, sizeof(d.model)) ||
            !optional_model(field(item, "spec_type"), d.urn, sizeof(d.urn)) ||
            (online && !cJSON_IsBool(online))) return false;
        d.online = cJSON_IsTrue(online);
        int i = 0;
        while (i < count && strcmp(cat->devices[i].did, d.did) != 0) ++i;
        if (i < count) continue;
        if (count == CATALOG_MAX_DEVICES) {
            cat->truncated = true;
            break;
        }
        for (i = 0; i < cat->member_count; ++i) {
            if (strcmp(cat->members[i].did, d.did) == 0) {
                d.room = cat->members[i].room;
                break;
            }
        }
        cat->devices[count++] = d;
    }
    if (next[0] && count == CATALOG_MAX_DEVICES) {
        cat->truncated = true;
        next[0] = '\0';
    }
    if (next[0] && count == cat->device_count) return false;
    memcpy(cat->next_did, next, sizeof(next));
    cat->device_count = count;
    return true;
}

bool catalog_scenes(catalog_t *cat, const cJSON *result)
{
    if (!selected_home(cat)) return false;
    cat->scene_count = 0;
    const cJSON *scenes = field(result, "manual_scene_info_list");
    if (!cJSON_IsArray(scenes)) return false;
    int count = 0;
    const cJSON *item;
    cJSON_ArrayForEach(item, scenes) {
        if (count == CATALOG_MAX_SCENES) {
            cat->truncated = true;
            break;
        }
        scene_t *s = &cat->scenes[count++];
        if (!read_id(field(item, "scene_id"), s->id, sizeof(s->id)) ||
            !read_name(item, s->name, s->id)) return false;
    }
    cat->scene_count = count;
    return true;
}

char *catalog_device_request(const catalog_t *cat)
{
    const home_t *h = selected_home(cat);
    if (!h || !decimal_id(h->id) || !decimal_id(h->uid)) return NULL;
    cJSON *obj = cJSON_CreateObject();
    char *json = NULL;
    if (obj && cJSON_AddRawToObject(obj, "home_id", h->id) &&
        cJSON_AddRawToObject(obj, "home_owner", h->uid) &&
        cJSON_AddNumberToObject(obj, "limit", CATALOG_MAX_DEVICES) &&
        cJSON_AddStringToObject(obj, "start_did", cat->next_did) &&
        cJSON_AddTrueToObject(obj, "get_split_device") &&
        cJSON_AddTrueToObject(obj, "support_smart_home") &&
        cJSON_AddTrueToObject(obj, "get_cariot_device") &&
        cJSON_AddTrueToObject(obj, "get_third_device")) json = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);
    return json;
}

char *catalog_scene_request(const catalog_t *cat, int run_index)
{
    const home_t *h = selected_home(cat);
    if (!h || !decimal_id(h->id) || !decimal_id(h->uid) ||
        run_index < -1 || run_index >= cat->scene_count) return NULL;
    cJSON *obj = cJSON_CreateObject();
    bool ok = obj && cJSON_AddStringToObject(obj, "home_id", h->id) &&
              cJSON_AddRawToObject(obj, "owner_uid", h->uid);
    if (run_index < 0) {
        ok = ok && cJSON_AddNumberToObject(obj, "app_version", 12) &&
             cJSON_AddNumberToObject(obj, "get_type", 2);
    } else {
        ok = ok && cJSON_AddStringToObject(obj, "scene_id", cat->scenes[run_index].id) &&
             cJSON_AddNumberToObject(obj, "scene_type", 2) &&
             cJSON_AddStringToObject(obj, "phone_id", "null");
    }
    char *json = ok ? cJSON_PrintUnformatted(obj) : NULL;
    cJSON_Delete(obj);
    return json;
}
