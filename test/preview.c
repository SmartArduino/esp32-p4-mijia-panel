// Headless LVGL smoke test. Only the network and asynchronous worker are
// replaced. All visible widgets and pointer callbacks come from main/ui.c.
#include "demo.h"
#include "net.h"
#include "panel.h"
#include "lvgl.h"

#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { WIDTH = 854, HEIGHT = 480 };
static uint16_t pixels[WIDTH * HEIGHT] __attribute__((aligned(64)));
static panel_t view = { .device = -1 };
static lv_point_t pointer;
static bool pressed, pending;
static command_t command;
static int index_arg;
static double value_arg;
static unsigned frames;
static int scene_runs, last_scene = -1;

// Fixed clock for byte-for-byte reproducible screenshots in any time zone.
time_t __wrap_time(time_t *out)
{
    const time_t now = 1797766200; // 2026-12-20 19:30 China Standard Time
    if (out) *out = now;
    return now;
}

static void check(bool ok, const char *why)
{
    if (!ok) {
        fprintf(stderr, "Preview failed: %s\n", why);
        exit(EXIT_FAILURE);
    }
}

bool net_connected(void) { return false; }
bool net_is_configured(void) { return false; }
void net_status(char *buf, size_t len) { snprintf(buf, len, "未设置网络"); }
void net_wifi_open(void) { check(false, "unexpected network prompt"); }
void panel_cancel_login(void) { check(false, "unexpected login dialog"); }

void panel_submit(command_t cmd, int index, double value)
{
    check(!pending, "duplicate submission");
    pending = true;
    command = cmd;
    index_arg = index;
    value_arg = value;
}

// Complete a click outside the LVGL event callback, like the board worker.
static void dispatch(void)
{
    pending = false;
    if (command == DEMO) {
        demo_load(&view.cat);
        view.demo = true;
        strcpy(view.message, "离线演示，不会控制真实设备");
    } else if (command == OPEN && view.demo) {
        check(index_arg >= 0 && index_arg < view.cat.device_count, "invalid device");
        view.device = index_arg;
        demo_device(index_arg, &view.detail);
        strcpy(view.message, "演示数据，仅在本机生效");
    } else if (command == WRITE && view.demo) {
        check(index_arg >= 0 && index_arg < view.detail.count &&
              spec_can_write(&view.detail.props[index_arg], value_arg), "invalid adjustment");
        demo_change(view.device, index_arg, value_arg);
        demo_device(view.device, &view.detail);
    } else if (command == RUN && view.demo) {
        ++scene_runs;
        last_scene = index_arg;
        strcpy(view.message, "模拟场景，未发送命令");
    } else if (command == LOGOUT && view.demo) {
        memset(&view, 0, sizeof(view));
        view.device = -1;
    } else {
        check(false, "unexpected command");
    }
    ui_refresh();
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *buffer)
{
    check(area->x1 == 0 && area->y1 == 0 && area->x2 == WIDTH - 1 && area->y2 == HEIGHT - 1 &&
          buffer == (uint8_t *)pixels, "expected a full RGB565 frame");
    ++frames;
    lv_display_flush_ready(display);
}

static void input(lv_indev_t *dev, lv_indev_data_t *data)
{
    (void)dev;
    data->point = pointer;
    data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void advance(int ms)
{
    for (int i = 0; i < ms; i += 10) {
        lv_tick_inc(10);
        lv_timer_handler();
        if (pending) dispatch();
    }
}

static lv_obj_t *find_label(lv_obj_t *obj, const char *text)
{
    if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return NULL;
    if (lv_obj_check_type(obj, &lv_label_class) && !strcmp(lv_label_get_text(obj), text)) {
        return obj;
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
        lv_obj_t *match = find_label(lv_obj_get_child(obj, i), text);
        if (match) return match;
    }
    return NULL;
}

static void tap(const char *text)
{
    lv_obj_t *label = find_label(lv_screen_active(), text);
    check(label != NULL, text);
    lv_area_t area;
    lv_obj_get_coords(label, &area);
    pointer.x = (area.x1 + area.x2) / 2;
    pointer.y = (area.y1 + area.y2) / 2;
    check(pointer.x >= 0 && pointer.x < WIDTH && pointer.y >= 0 && pointer.y < HEIGHT,
          "tap target outside the display");
    printf("Tap %s at (%d,%d)\n", text, (int)pointer.x, (int)pointer.y);
    pressed = true;
    advance(80);
    pressed = false;
    advance(240);
}

static bool visible(const char *text)
{
    return find_label(lv_screen_active(), text) != NULL;
}

static void exercise_demo(void)
{
    tap(LV_SYMBOL_PLUS);
    check(view.detail.props[1].value == 25.5 && visible("25.5 °C"), "temperature step");
    tap(LV_SYMBOL_RIGHT);
    check(view.detail.props[2].value == 1 && visible("制热"), "enum adjustment");
    tap("关闭");
    check(view.detail.props[0].value == 0 && visible("开启"), "switch off");
    tap("返回");
    check(view.device == -1 && visible("全部设备"), "back navigation");
    tap("卧室");
    check(!visible("变频空调") && visible("卧室电视"), "room filter");
    tap("温湿度计");
    check(view.device == 4 && visible("只读") && !visible(LV_SYMBOL_PLUS), "read-only sensor");
    tap("返回");
    tap("场景");
    tap("回家模式");
    check(visible("确认执行") && !scene_runs, "premature execution");
    tap("取消");
    check(visible("手动场景") && !scene_runs, "cancel scene");
    tap("晚安模式");
    tap("确认执行");
    check(scene_runs == 1 && last_scene == 1 && visible("手动场景"), "confirm scene");
    tap("设置");
    tap("退出演示");
    check(!view.demo && visible("获取二维码"), "leave demo");
    puts("LVGL pointer tests passed");
}

static void save(const char *path)
{
    static uint8_t rgb[WIDTH * HEIGHT * 3];
    static unsigned previous;
    check(frames > previous, "screen did not redraw");
    previous = frames;
    for (int i = 0; i < WIDTH * HEIGHT; ++i) {
        const uint16_t v = pixels[i];
        rgb[3*i] = (v >> 11) * 255 / 31;
        rgb[3*i+1] = ((v >> 5) & 63) * 255 / 63;
        rgb[3*i+2] = (v & 31) * 255 / 31;
    }
    png_image image = {.version = PNG_IMAGE_VERSION, .width = WIDTH,
                       .height = HEIGHT, .format = PNG_FORMAT_RGB};
    check(png_image_write_to_file(&image, path, 0, rgb, 0, NULL), image.message);
    png_image_free(&image);
    puts(path);
}

int main(void)
{
    lv_init();
    lv_display_t *display = lv_display_create(WIDTH, HEIGHT);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, pixels, NULL, sizeof(pixels), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, flush);
    lv_indev_t *dev = lv_indev_create();
    lv_indev_set_type(dev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(dev, input);
    ui_start(&view);
    advance(240);
    save("docs/start.png");
    tap("离线演示");
    check(view.demo && view.cat.device_count == 6, "demo did not open");
    save("docs/dashboard.png");
    tap("变频空调");
    check(view.device == 1 && view.detail.count == 3, "air conditioner did not open");
    save("docs/detail.png");
    exercise_demo();
    lv_deinit();
    return 0;
}
