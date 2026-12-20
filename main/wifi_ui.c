#include "net.h"
#include "font_cn.h"

#include <stdio.h>
#include <string.h>
#include "lvgl.h"

#define FONT_CN (&font_cn)
#define BG      0xf1f5f9
#define INK     0x152842
#define MUTED   0x526780
#define BLUE    0x1667db
#define WHITE   0xffffff

// Only LVGL callbacks access the overlay. The worker owns no widget handles,
// so closing and reopening this screen during a scan is safe.
static struct {
    lv_obj_t *root, *status, *refresh, *back, *message, *list;
    lv_obj_t *form, *name, *hint, *password, *keyboard, *connect;
    lv_timer_t *timer;
    net_ap_t aps[NET_MAX_APS];
    int selected;
    bool scanning, joining, closing;
    uint32_t join_tick;
} view;

static lv_obj_t *panel(lv_obj_t *parent, int x, int y, int w, int h)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_set_style_bg_color(obj, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    return obj;
}

static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *obj = lv_label_create(parent);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_label_set_text(obj, text);
    return obj;
}

// A broadcast SSID is a byte string. Keep the original bytes for joining
// but do not feed control bytes or truncated UTF-8 to the text renderer.
static void set_name(lv_obj_t *obj, const net_ap_t *ap, int width)
{
    char name[33];
    strlcpy(name, ap->ssid, sizeof(name));
    for (unsigned char *p = (unsigned char *)name; *p;) {
        unsigned size = *p < 0x80 ? 1 : *p < 0xc2 ? 0 : *p < 0xe0 ? 2 :
                        *p < 0xf0 ? 3 : *p < 0xf5 ? 4 : 0;
        for (unsigned i = 1; i < size; ++i) {
            if ((p[i] & 0xc0) != 0x80) size = 0;
        }
        if (!size || *p < 32 || *p == 127) {
            *p++ = '?';
        } else {
            p += size;
        }
    }
    lv_obj_set_size(obj, width, 26);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
    lv_label_set_text(obj, name);
}

static lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, const char *text,
                        lv_event_cb_t cb, void *arg)
{
    lv_obj_t *btn = lv_button_create(parent);
    lv_obj_set_pos(btn, x, y);
    lv_obj_set_size(btn, w, h);
    lv_obj_set_style_pad_all(btn, 0, 0);
    lv_obj_set_style_radius(btn, 12, 0);
    lv_obj_set_style_shadow_width(btn, 0, 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(WHITE), 0);
    lv_obj_set_style_bg_color(btn, lv_color_hex(0xdceaff), LV_STATE_PRESSED);
    lv_obj_add_event_cb(btn, cb, LV_EVENT_CLICKED, arg);
    if (text) lv_obj_center(label(btn, text, FONT_CN, BLUE));
    return btn;
}

static void close_overlay(lv_event_t *e)
{
    (void)e;
    if (view.closing) return;
    view.closing = true;
    lv_textarea_set_text(view.password, "");
    lv_obj_delete_async(view.root);
}

static void on_delete(lv_event_t *e)
{
    (void)e;
    if (view.timer) lv_timer_delete(view.timer);
    memset(&view, 0, sizeof(view));
}

static void show_list(lv_event_t *e)
{
    (void)e;
    view.joining = false;
    lv_textarea_set_text(view.password, "");
    lv_obj_add_flag(view.form, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(view.back, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(view.refresh, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(view.list, LV_OBJ_FLAG_HIDDEN);
}

static void join_ap(lv_event_t *e)
{
    (void)e;
    if (view.joining || view.closing) return;
    const net_ap_t *ap = &view.aps[view.selected];
    const char *pass = ap->secure ? lv_textarea_get_text(view.password) : "";
    if (ap->secure && strlen(pass) < 8) {
        lv_label_set_text(view.hint, "密码至少需要 8 位");
        return;
    }
    if (!net_join(ap, pass)) {
        lv_label_set_text(view.hint, "当前无法连接，请稍后再试");
        return;
    }
    view.joining = true;
    view.join_tick = lv_tick_get();
    lv_textarea_set_text(view.password, "");
    lv_label_set_text(view.hint, "正在连接，请稍候");
    lv_obj_add_state(view.connect, LV_STATE_DISABLED);
    lv_obj_add_state(view.keyboard, LV_STATE_DISABLED);
}

static void choose_ap(lv_event_t *e)
{
    view.selected = (int)(intptr_t)lv_event_get_user_data(e);
    const net_ap_t *ap = &view.aps[view.selected];
    lv_obj_add_flag(view.list, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(view.refresh, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(view.back, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(view.form, LV_OBJ_FLAG_HIDDEN);
    set_name(view.name, ap, 420);
    lv_label_set_text(view.hint, ap->secure ? "请输入 8 至 63 位密码" : "开放网络，无需密码");
    lv_obj_remove_state(view.connect, LV_STATE_DISABLED);
    lv_obj_remove_state(view.keyboard, LV_STATE_DISABLED);
    if (ap->secure) {
        lv_obj_remove_flag(view.password, LV_OBJ_FLAG_HIDDEN);
        lv_obj_remove_flag(view.keyboard, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(view.password, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(view.keyboard, LV_OBJ_FLAG_HIDDEN);
    }
    lv_keyboard_set_mode(view.keyboard, LV_KEYBOARD_MODE_TEXT_LOWER);
}

static void refresh(lv_event_t *e)
{
    (void)e;
    lv_obj_clean(view.list);
    lv_obj_scroll_to_y(view.list, 0, LV_ANIM_OFF);
    view.scanning = net_scan_begin();
    lv_obj_set_state(view.refresh, LV_STATE_DISABLED, view.scanning);
    lv_label_set_text(view.message, view.scanning ? "正在搜索附近的无线网络..." : "无线模块启动失败");
    lv_obj_remove_flag(view.message, LV_OBJ_FLAG_HIDDEN);
}

static void show_results(int count)
{
    view.scanning = false;
    lv_obj_remove_state(view.refresh, LV_STATE_DISABLED);
    if (count <= 0) {
        lv_label_set_text(view.message, count ? "搜索失败，请刷新" : "未找到网络，请刷新");
        return;
    }
    lv_obj_add_flag(view.message, LV_OBJ_FLAG_HIDDEN);
    for (int i = 0; i < count; i++) {
        const net_ap_t *ap = &view.aps[i];
        lv_obj_t *row = button(view.list, 0, i * 65, 796, 57, NULL, choose_ap, (void *)(intptr_t)i);
        lv_obj_align(label(row, LV_SYMBOL_WIFI, &lv_font_montserrat_20, BLUE), LV_ALIGN_LEFT_MID, 18, 0);
        lv_obj_t *name = label(row, "", FONT_CN, INK);
        set_name(name, ap, 380);
        lv_obj_align(name, LV_ALIGN_LEFT_MID, 63, 0);
        lv_obj_align(label(row, ap->secure ? "需密码" : "开放", FONT_CN, MUTED), LV_ALIGN_LEFT_MID, 464, 0);
        lv_obj_align(label(row, ap->channel > 14 ? "5 GHz" : "2.4 GHz", &lv_font_montserrat_16, MUTED),
                     LV_ALIGN_LEFT_MID, 552, 0);
        char signal[18];
        snprintf(signal, sizeof(signal), "%d dBm", ap->rssi);
        lv_obj_align(label(row, signal, &lv_font_montserrat_16, MUTED), LV_ALIGN_RIGHT_MID, -57, 0);
        lv_obj_align(label(row, LV_SYMBOL_RIGHT, &lv_font_montserrat_16, BLUE), LV_ALIGN_RIGHT_MID, -21, 0);
    }
}

static void tick(lv_timer_t *timer)
{
    (void)timer;
    if (view.closing) return;
    char status[80];
    net_status(status, sizeof(status));
    if (strcmp(status, lv_label_get_text(view.status))) lv_label_set_text(view.status, status);
    if (view.scanning) {
        int count = net_scan_read(view.aps);
        if (count != NET_SCAN_PENDING) show_results(count);
    }
    if (view.joining) {
        if (net_connected()) {
            close_overlay(NULL);
        } else if (lv_tick_elaps(view.join_tick) >= 12000) {
            view.joining = false;
            lv_label_set_text(view.hint, "尚未连接，请检查密码或网络");
            lv_obj_remove_state(view.connect, LV_STATE_DISABLED);
            lv_obj_remove_state(view.keyboard, LV_STATE_DISABLED);
        }
    }
}

static void make_form(void)
{
    view.form = panel(view.root, 0, 78, lv_pct(100), lv_display_get_vertical_resolution(NULL) - 78);
    lv_obj_add_flag(view.form, LV_OBJ_FLAG_HIDDEN);
    view.name = label(view.form, "", FONT_CN, INK);
    lv_obj_set_pos(view.name, 26, 5);
    view.hint = label(view.form, "", FONT_CN, MUTED);
    lv_obj_align(view.hint, LV_ALIGN_TOP_RIGHT, -26, 5);
    view.password = lv_textarea_create(view.form);
    lv_obj_set_style_text_font(view.password, &lv_font_montserrat_20, 0);
    lv_textarea_set_one_line(view.password, true);
    lv_textarea_set_password_mode(view.password, true);
    lv_textarea_set_password_show_time(view.password, 0);
    lv_textarea_set_max_length(view.password, 63);
    lv_obj_set_pos(view.password, 24, 42);
    lv_obj_set_size(view.password, 636, 54);
    lv_obj_add_event_cb(view.password, join_ap, LV_EVENT_READY, NULL);
    lv_obj_add_event_cb(view.password, show_list, LV_EVENT_CANCEL, NULL);

    view.connect = button(view.form, 674, 42, 156, 54, NULL, join_ap, NULL);
    lv_obj_set_style_bg_color(view.connect, lv_color_hex(BLUE), 0);
    lv_obj_set_style_bg_color(view.connect, lv_color_hex(0x1050ad), LV_STATE_PRESSED);
    lv_obj_center(label(view.connect, "连接", FONT_CN, WHITE));
    view.keyboard = lv_keyboard_create(view.form);
    // Supply all printable ASCII punctuation, including the characters
    // missing from LVGL 9.2's default special-key layout.
    static const char *const keys[] = {
        "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", LV_SYMBOL_BACKSPACE, "\n",
        "abc", "!", "@", "#", "$", "%", "^", "&", "*", "(", ")", "~", "\n",
        "+", "=", "/", "\\", "[", "]", "{", "}", "<", ">", ";", "?", "\n",
        LV_SYMBOL_KEYBOARD, "|", "`", "'", "\"", LV_SYMBOL_LEFT, " ", LV_SYMBOL_RIGHT, LV_SYMBOL_OK, ""
    };
    static const lv_buttonmatrix_ctrl_t widths[] = {
        1,1,1,1,1,1,1,1,1,1,2,
        LV_KEYBOARD_CTRL_BUTTON_FLAGS | 2,1,1,1,1,1,1,1,1,1,1,1,
        1,1,1,1,1,1,1,1,1,1,1,1,
        LV_KEYBOARD_CTRL_BUTTON_FLAGS | 2,1,1,1,1,1,3,1,LV_KEYBOARD_CTRL_BUTTON_FLAGS | 2
    };
    lv_keyboard_set_map(view.keyboard, LV_KEYBOARD_MODE_SPECIAL, keys, widths);
    lv_obj_set_size(view.keyboard, lv_pct(100), 283);
    lv_obj_align(view.keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_text_font(view.keyboard, &lv_font_montserrat_20, LV_PART_ITEMS);
    lv_keyboard_set_textarea(view.keyboard, view.password);
}

void net_wifi_open(void)
{
    if (view.root) return;
    view.root = panel(lv_layer_top(), 0, 0, lv_pct(100), lv_pct(100));
    lv_obj_add_event_cb(view.root, on_delete, LV_EVENT_DELETE, NULL);
    lv_obj_set_pos(label(view.root, "Wi-Fi", &lv_font_montserrat_28, INK), 24, 24);
    view.status = label(view.root, "", FONT_CN, MUTED);
    lv_obj_set_pos(view.status, 134, 28);
    view.refresh = button(view.root, 602, 16, 108, 48, "刷新", refresh, NULL);
    view.back = button(view.root, 602, 16, 108, 48, "返回", show_list, NULL);
    lv_obj_add_flag(view.back, LV_OBJ_FLAG_HIDDEN);
    button(view.root, 722, 16, 108, 48, "关闭", close_overlay, NULL);
    view.list = panel(view.root, 24, 78, 806, 384);
    lv_obj_add_flag(view.list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(view.list, LV_DIR_VER);
    view.message = label(view.root, "", FONT_CN, MUTED);
    lv_obj_center(view.message);
    make_form();
    refresh(NULL);
    view.timer = lv_timer_create(tick, 250, NULL);
    tick(view.timer);
}
