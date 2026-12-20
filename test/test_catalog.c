#include "catalog.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static catalog_t cat;

static cJSON *parsed(const char *json)
{
    cJSON *obj = cJSON_Parse(json);
    assert(obj);
    return obj;
}

static bool page(const char *json)
{
    cJSON *obj = parsed(json);
    bool ok = catalog_devices(&cat, obj);
    cJSON_Delete(obj);
    return ok;
}

static void test_homes_and_pages(void)
{
    cJSON *homes = parsed("{\"homelist\":[{\"id\":\"7\",\"uid\":9},"
        "{\"id\":\"18446744073709551615\",\"uid\":\"9223372036854775807\","
        "\"name\":\"家\",\"roomlist\":[{\"id\":1,\"name\":\"书房\"},"
        "{\"id\":\"2\",\"name\":\"卧室\",\"dids\":[\"lamp.12\",42]}]}]}");
    assert(catalog_homes(&cat, homes, 1));
    cJSON_Delete(homes);
    assert(cat.home_count == 2 && cat.selected == 1 && cat.room_count == 2);
    assert(!strcmp(cat.rooms[1].name, "卧室") && !cat.truncated);
    char *req = catalog_device_request(&cat);
    assert(req && strstr(req, "\"home_id\":18446744073709551615,"));
    assert(strstr(req, "\"home_owner\":9223372036854775807,"));
    assert(strstr(req, "\"start_did\":\"\""));
    cJSON_free(req);
    assert(page("{\"device_info\":[{\"did\":\"lamp.12\",\"name\":\"壁灯\","
                "\"spec_type\":\"urn:miot-spec-v2:device:light:0000A001:fake:1\","
                "\"model\":\"fake.light\",\"isOnline\":true},{\"did\":\"no-room\"}],"
                "\"has_more\":true,\"max_did\":\"cursor-1\"}"));
    assert(cat.device_count == 2 && cat.devices[0].room == 1 && cat.devices[0].online);
    assert(cat.devices[1].room == -1 && !cat.devices[1].online);
    assert(!strcmp(cat.devices[0].model, "fake.light") && strstr(cat.devices[0].urn, "light"));
    req = catalog_device_request(&cat);
    assert(req && strstr(req, "\"start_did\":\"cursor-1\""));
    cJSON_free(req);
    assert(!page("{\"device_info\":[{\"did\":\"a\"},{}]}"));
    assert(!page("{\"device_info\":[],\"has_more\":true,\"max_did\":\"cursor-2\"}"));
    assert(!page("{\"device_info\":[{\"did\":\"a\"}],\"has_more\":true,\"max_did\":\"cursor-1\"}"));
    assert(!page("{\"device_info\":[],\"has_more\":true}"));
    assert(!page("{\"device_info\":[],\"has_more\":\"false\"}"));
    assert(!page("{\"device_info\":[{\"did\":\"x\",\"isOnline\":\"true\"}]}"));
    assert(!page("{\"device_info\":{}}"));
    assert(cat.device_count == 2 && !strcmp(cat.next_did, "cursor-1"));
    assert(page("{\"device_info\":[{\"did\":\"lamp.12\"},{\"did\":\"42\"}],\"has_more\":false}"));
    assert(cat.device_count == 3 && cat.devices[2].room == 1 && !cat.next_did[0]);
}

static void test_scenes(void)
{
    char *req = catalog_scene_request(&cat, -1);
    assert(req && strstr(req, "\"home_id\":\"18446744073709551615\""));
    assert(strstr(req, "\"owner_uid\":9223372036854775807,"));
    assert(strstr(req, "\"app_version\":12") && strstr(req, "\"get_type\":2"));
    cJSON_free(req);
    assert(!catalog_scene_request(&cat, 0));
    cJSON *scenes = parsed("{\"manual_scene_info_list\":[{\"scene_id\":\"test-id\","
                           "\"name\":\"回家\"}],\"auto_scene_info_list\":[{}]}");
    assert(catalog_scenes(&cat, scenes));
    cJSON_Delete(scenes);
    assert(cat.scene_count == 1 && !strcmp(cat.scenes[0].name, "回家"));
    assert(!catalog_scene_request(&cat, -2) && !catalog_scene_request(&cat, 1));
    req = catalog_scene_request(&cat, 0);
    assert(req && strstr(req, "\"scene_id\":\"test-id\""));
    assert(strstr(req, "\"phone_id\":\"null\"") && strstr(req, "\"scene_type\":2"));
    cJSON_free(req);
    scenes = parsed("{\"manual_scene_info_list\":[{\"scene_id\":\"a\"},{}]}");
    assert(!catalog_scenes(&cat, scenes) && !cat.scene_count);
    cJSON_Delete(scenes);
}

static void test_limits(void)
{
    cJSON *obj = cJSON_CreateObject();
    cJSON *homes = cJSON_AddArrayToObject(obj, "homelist");
    cJSON *devices = cJSON_AddArrayToObject(obj, "device_info");
    cJSON *scenes = cJSON_AddArrayToObject(obj, "manual_scene_info_list");
    for (int i = 1; i <= CATALOG_MAX_DEVICES; ++i) {
        cJSON *item = cJSON_CreateObject();
        cJSON_AddNumberToObject(item, "id", i);
        cJSON_AddNumberToObject(item, "uid", i);
        cJSON_AddNumberToObject(item, "did", i);
        cJSON_AddNumberToObject(item, "scene_id", i);
        cJSON_AddItemToArray(homes, item);
        cJSON_AddItemToArray(devices, cJSON_Duplicate(item, true));
        cJSON_AddItemToArray(scenes, cJSON_Duplicate(item, true));
    }
    assert(catalog_homes(&cat, obj, 99));
    assert(!cat.device_count && !cat.scene_count && !cat.room_count && !cat.selected);
    assert(cat.home_count == CATALOG_MAX_HOMES && cat.truncated);
    cat.truncated = false;
    assert(catalog_scenes(&cat, obj) && cat.scene_count == CATALOG_MAX_SCENES && cat.truncated);
    cat.truncated = false;
    cJSON_AddTrueToObject(obj, "has_more");
    cJSON_AddStringToObject(obj, "max_did", "more");
    assert(catalog_devices(&cat, obj) && cat.device_count == CATALOG_MAX_DEVICES);
    assert(cat.truncated && !cat.next_did[0]);
    cJSON_Delete(obj);
}

static void test_malformed(void)
{
    const char *bad[] = {
        "{}", "{\"homelist\":null}", "{\"homelist\":[{\"id\":1}]}",
        "{\"homelist\":[{\"id\":1,\"uid\":1.5}]}",
        "{\"homelist\":[{\"id\":\"1,2\",\"uid\":1}]}",
        "{\"homelist\":[{\"id\":\"01\",\"uid\":1}]}",
        "{\"homelist\":[{\"id\":\"18446744073709551616\",\"uid\":1}]}",
        "{\"homelist\":[{\"id\":9007199254740993,\"uid\":1}]}",
        "{\"homelist\":[{\"id\":1,\"uid\":2,\"roomlist\":[{\"id\":2,\"dids\":{}}]}]}",
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); ++i) {
        cJSON *obj = parsed(bad[i]);
        assert(!catalog_homes(&cat, obj, 0) && !cat.home_count);
        cJSON_Delete(obj);
    }
    cJSON *obj = parsed("{\"homelist\":[]}");
    assert(catalog_homes(&cat, obj, -1) && !cat.home_count);
    assert(!catalog_device_request(&cat) && !catalog_scene_request(&cat, -1));
    cJSON_Delete(obj);
}

int main(void)
{
    test_homes_and_pages();
    test_scenes();
    test_limits();
    test_malformed();
    printf("catalog: PASS (catalog_t = %zu bytes)\n", sizeof(cat));
    return 0;
}
