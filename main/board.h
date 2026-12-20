#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Logical size after rotation. UI code uses landscape coordinates throughout.
#define BOARD_WIDTH  854
#define BOARD_HEIGHT 480

// Call once at boot, before creating the UI.
esp_err_t board_init(void);

// Hold this lock for LVGL calls outside LVGL callbacks. Zero waits indefinitely.
bool board_lock(uint32_t timeout_ms);
void board_unlock(void);

#ifdef __cplusplus
}
#endif
