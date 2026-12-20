#pragma once
#include <stdbool.h>
#include "cJSON.h"

// Single worker only. Never pass a session, cookie or response body to LVGL.
bool cloud_restore(void);
bool cloud_logout(void);
bool cloud_persist(void);
bool cloud_ready(void);
bool cloud_login(bool (*show_qr)(const char *url), bool (*canceled)(void));
cJSON *cloud_post(const char *uri, const char *payload); // owned result or NULL
cJSON *cloud_spec(const char *urn);
const char *cloud_error(void);
