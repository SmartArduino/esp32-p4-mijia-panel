#pragma once

#include <stdbool.h>
#include "cJSON.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    CATALOG_MAX_HOMES = 16,
    CATALOG_MAX_ROOMS = 32,
    CATALOG_MAX_DEVICES = 64,
    CATALOG_MAX_SCENES = 32,
};

typedef struct {
    char name[80], id[21], uid[21];
} home_t;

typedef struct {
    char name[80], id[64];
} room_t;

typedef struct {
    char name[80], did[64], urn[192], model[80];
    int room;  // -1 for devices without a known room
    bool online;
} device_t;

typedef struct {
    char name[80], id[64];
} scene_t;

typedef struct {
    int home_count, selected, room_count, device_count, scene_count;
    bool truncated;
    home_t homes[CATALOG_MAX_HOMES];
    room_t rooms[CATALOG_MAX_ROOMS];
    device_t devices[CATALOG_MAX_DEVICES];
    scene_t scenes[CATALOG_MAX_SCENES];
    char next_did[64];
    // Keep the room index valid after the home response has been freed.
    int member_count;
    struct {
        char did[64];
        int room;
    } members[CATALOG_MAX_DEVICES];
} catalog_t;

// Pass the unwrapped result object. A new home list replaces the whole catalog.
bool catalog_homes(catalog_t *cat, const cJSON *result, int selected);
bool catalog_devices(catalog_t *cat, const cJSON *result);
bool catalog_scenes(catalog_t *cat, const cJSON *result);

// Free returned strings with cJSON_free(). Use run_index = -1 to list scenes.
char *catalog_device_request(const catalog_t *cat);
char *catalog_scene_request(const catalog_t *cat, int run_index);

#ifdef __cplusplus
}
#endif
