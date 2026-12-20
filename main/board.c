#include "board.h"

#include "driver/gpio.h"
#include "esp_board_manager_includes.h"
#include "esp_check.h"
#include "esp_lvgl_port.h"

static const char *TAG = "mijia_board";

bool board_lock(uint32_t timeout_ms)
{
    return lvgl_port_lock(timeout_ms);
}

void board_unlock(void)
{
    lvgl_port_unlock();
}

static esp_err_t start_device(const char *name, void **handle)
{
    ESP_RETURN_ON_ERROR(esp_board_device_init(name), TAG, "Init %s", name);
    ESP_RETURN_ON_ERROR(esp_board_device_get_handle(name, handle), TAG, "Get %s", name);
    ESP_RETURN_ON_FALSE(*handle, ESP_ERR_INVALID_STATE, TAG, "Missing %s handle", name);
    return ESP_OK;
}

static esp_err_t attach_display(dev_display_lcd_handles_t *lcd, dev_lcd_touch_handles_t *touch)
{
    // ST7102 scans a portrait panel. Keep the DSI timing and raw touches in
    // native coordinates. Rotate only the LVGL partial draw buffers in PSRAM.
    const lvgl_port_display_cfg_t display_cfg = {
        .io_handle = lcd->io_handle,
        .panel_handle = lcd->panel_handle,
        .hres = BOARD_HEIGHT,
        .vres = BOARD_WIDTH,
        .color_format = LV_COLOR_FORMAT_RGB565,
        .buffer_size = BOARD_WIDTH * 48,
        .double_buffer = true,
        .flags = {
            .buff_spiram = true,
            .sw_rotate = true,
        },
    };
    const lvgl_port_display_dsi_cfg_t dsi_cfg = {0};
    lv_display_t *display = lvgl_port_add_disp_dsi(&display_cfg, &dsi_cfg);
    ESP_RETURN_ON_FALSE(display, ESP_FAIL, TAG, "DSI display registration failed");
    lv_display_set_rotation(display, LV_DISPLAY_ROTATION_90);
    lv_obj_set_style_bg_color(lv_display_get_screen_active(display), lv_color_black(), 0);

    // LVGL converts ST7123 (x, y) to (853 - y, x) using the display rotation.
    const lvgl_port_touch_cfg_t touch_cfg = {
        .disp = display,
        .handle = touch->touch_handle,
    };
    ESP_RETURN_ON_FALSE(lvgl_port_add_touch(&touch_cfg), ESP_FAIL, TAG, "Touch registration failed");
    return ESP_OK;
}

esp_err_t board_init(void)
{
    // The ESPP4-A board definition owns panel reset, MIPI LDO and touch I2C.
    periph_gpio_handle_t *backlight;
    dev_display_lcd_handles_t *lcd;
    dev_lcd_touch_handles_t *touch;
    ESP_RETURN_ON_ERROR(start_device(ESP_BOARD_DEVICE_NAME_LCD_BRIGHTNESS, (void **)&backlight), TAG, "Backlight");
    ESP_RETURN_ON_ERROR(start_device(ESP_BOARD_DEVICE_NAME_DISPLAY_LCD, (void **)&lcd), TAG, "ST7102");
    ESP_RETURN_ON_ERROR(start_device(ESP_BOARD_DEVICE_NAME_LCD_TOUCH, (void **)&touch), TAG, "ST7123");

    lvgl_port_cfg_t cfg = ESP_LVGL_PORT_INIT_CONFIG();
    cfg.task_stack = 16384;
    ESP_RETURN_ON_ERROR(lvgl_port_init(&cfg), TAG, "LVGL init failed");

    // Keep the first refresh from racing the rotation and input registration.
    ESP_RETURN_ON_FALSE(board_lock(0), ESP_ERR_TIMEOUT, TAG, "LVGL lock failed");
    esp_err_t err = attach_display(lcd, touch);
    board_unlock();
    ESP_RETURN_ON_ERROR(err, TAG, "LVGL setup failed");
    ESP_RETURN_ON_ERROR(gpio_set_level(backlight->gpio_num, 1), TAG, "Backlight enable failed");
    ESP_LOGI(TAG, "ESPP4-A LCD and touch ready (%dx%d)", BOARD_WIDTH, BOARD_HEIGHT);
    return ESP_OK;
}
