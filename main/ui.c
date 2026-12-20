#include "panel.h"
#include "font_cn.h"
#include "net.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define BG      0xEEF3FA
#define INK     0x172C4D
#define MUTED   0x526888
#define PALE    0xE7EFFC
#define BLUE    0x175DDE
#define WHITE   0xFFFFFF
#define GREEN   0x08795F
#define CN      (&font_cn)
#define ICON    (&lv_font_montserrat_20)

typedef enum { DEVICES, SCENE_LIST, SETTINGS, PROPERTIES } page_t;
typedef enum { TAB, ROOM, PREV, NEXT, LOAD, SET_PROP, SET_MINUS, SET_PLUS, SHOW_SCENE,
               CONFIRM, CANCEL, WIFI, LINK, ABORT_LINK, PERSIST, UNLINK, SIMULATE,
               REFRESH, NEXT_HOME, BACK } action_t;
static panel_t *v;
static page_t page;
static int room = -1, offset, pending = -1, last_device = -1, last_home = -1;
static bool dirty, remember, last_active;
static int room_scroll;
static lv_obj_t *rooms, *clock_label;
static char network[96];

static lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, int r, uint32_t color)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, r, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(color), 0);
    return o;
}

static lv_obj_t *text_at(lv_obj_t *p, int x, int y, int width, const char *s,
                         const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(p);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, s);
    if (width > 0) {
        lv_obj_set_width(l, width);
        lv_obj_set_height(l, lv_font_get_line_height(font));
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    }
    lv_obj_set_pos(l, x, y);
    return l;
}

static void center(lv_obj_t *p, const char *s, const lv_font_t *font, uint32_t color)
{
    lv_obj_center(text_at(p, 0, 0, 0, s, font, color));
}

static void navigate(page_t dest)
{
    if (rooms) room_scroll = lv_obj_get_scroll_y(rooms);
    page = dest;
    offset = 0;
    pending = -1;
    if (dest != PROPERTIES) v->device = last_device = -1;
}

static void adjust(int i, int direction)
{
    if (i < 0 || i >= v->detail.count) return;
    const spec_prop_t *p = &v->detail.props[i];
    if (!p->known || !p->writable) return;
    double next = !p->value;
    if (p->kind == SPEC_NUMBER) {
        double current = round((p->value - p->min) / p->step);
        next = p->min + (current + direction) * p->step;
    } else if (p->kind == SPEC_ENUM) {
        int j = 0;
        while (j < p->option_count && p->options[j].value != p->value) j++;
        if (j == p->option_count) return;
        next = p->options[(j + direction + p->option_count) % p->option_count].value;
    }
    if (spec_can_write(p, next)) panel_submit(WRITE, i, next);
}

static void click(lv_event_t *e)
{
    if (dirty) return; // Previous view is waiting for a redraw.
    intptr_t data = (intptr_t)lv_event_get_user_data(e);
    action_t a = data >> 8;
    int i = (data & 255) - 1;
    if (v->busy && a != ABORT_LINK) return;
    if (rooms) room_scroll = lv_obj_get_scroll_y(rooms);
    switch (a) {
    case TAB: navigate((page_t)i); break;
    case ROOM: room = i; offset = 0; break;
    case PREV: offset--; break;
    case NEXT: offset++; break;
    case LOAD: panel_submit(OPEN, i, 0); break;
    case SET_PROP: case SET_MINUS: case SET_PLUS: adjust(i, a == SET_MINUS ? -1 : 1); break;
    case SHOW_SCENE: pending = i; break;
    case CONFIRM: panel_submit(RUN, pending, 0); pending = -1; break;
    case CANCEL: pending = -1; break;
    case WIFI: net_wifi_open(); return;
    case LINK: panel_submit(LOGIN, remember, 0); break;
    case ABORT_LINK: panel_cancel_login(); break;
    case PERSIST: remember = !remember; break;
    case UNLINK: panel_submit(LOGOUT, 0, 0); break;
    case SIMULATE: panel_submit(DEMO, 0, 0); break;
    case REFRESH: panel_submit(page == PROPERTIES ? READ : SYNC, v->cat.selected, 0); break;
    case NEXT_HOME:
        if (v->cat.home_count > 1) panel_submit(SYNC, (v->cat.selected + 1) % v->cat.home_count, 0);
        break;
    case BACK: navigate(DEVICES); break;
    }
    dirty = true;
}

static void enable(lv_obj_t *o, action_t action, int i)
{
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_opa(o, LV_OPA_60, LV_STATE_PRESSED);
    lv_obj_add_event_cb(o, click, LV_EVENT_CLICKED, (void *)(intptr_t)((action << 8) | (i + 1)));
}

static lv_obj_t *button(lv_obj_t *p, int x, int y, int w, int h, const char *s, bool filled,
                        action_t a, int i)
{
    lv_obj_t *b = box(p, x, y, w, h, 14, filled ? BLUE : PALE);
    if (s) center(b, s, CN, filled ? WHITE : BLUE);
    enable(b, a, i);
    return b;
}

static void update_clock(void)
{
    if (!clock_label) return;
    char buf[8] = "--:--";
    time_t now = time(NULL);
    if (now > 1735689600) {
        struct tm t;
        localtime_r(&now, &t);
        strftime(buf, sizeof(buf), "%H:%M", &t);
    }
    if (strcmp(buf, lv_label_get_text(clock_label))) lv_label_set_text(clock_label, buf);
}

static void start_page(lv_obj_t *root)
{
    lv_obj_t *hero = box(root, 20, 20, 318, 398, 24, 0x154AB4);
    lv_obj_set_style_bg_grad_color(hero, lv_color_hex(0x247AE5), 0);
    lv_obj_set_style_bg_grad_dir(hero, LV_GRAD_DIR_VER, 0);
    text_at(hero, 26, 26, 0, "HOME  /  P4", &lv_font_montserrat_16, 0xC5E5FF);
    clock_label = text_at(hero, 24, 64, 0, "--:--", &lv_font_montserrat_36, WHITE);
    lv_obj_t *ring = box(hero, 86, 131, 146, 146, 73, 0x4284EE);
    lv_obj_t *inner = box(ring, 18, 18, 110, 110, 55, WHITE);
    center(inner, LV_SYMBOL_HOME, &lv_font_montserrat_36, BLUE);
    text_at(hero, 26, 312, 0, "米家中控屏", CN, WHITE);
    text_at(hero, 26, 350, 0, "设备  ·  房间  ·  手动场景", CN, 0xD6E9FF);
    lv_obj_t *card = box(root, 354, 20, 480, 398, 24, WHITE);
    if (v->qr[0]) {
        text_at(card, 32, 16, 0, "请使用米家 App 扫码", CN, INK);
        lv_obj_t *qr = lv_qrcode_create(card);
        lv_qrcode_set_size(qr, 252);
        lv_obj_set_pos(qr, 114, 63);
        if (lv_qrcode_update(qr, v->qr, strlen(v->qr)) != LV_RESULT_OK)
            text_at(card, 120, 154, 0, "生成二维码失败", CN, INK);
        button(card, 155, 340, 170, 44, "取消扫码", false, ABORT_LINK, 0);
        return;
    }
    text_at(card, 30, 28, 0, "连接家庭网络", CN, INK);
    text_at(card, 30, 70, 296, network, CN, MUTED);
    button(card, 332, 54, 118, 52, "配网", !net_connected(), WIFI, 0);
    box(card, 30, 130, 420, 1, 0, BG);
    text_at(card, 30, 153, 0, "登录米家", CN, INK);
    text_at(card, 30, 195, 423, "使用米家 App 扫码，在手机上确认授权", CN, MUTED);
    button(card, 30, 237, 420, 48, remember ? "已选  ·  保存授权到本机（未加密）" : "仅本次登录  ·  点击记住授权",
           false, PERSIST, 0);
    button(card, 30, 311, 241, 60, v->busy ? "请稍候" : "获取二维码", true, LINK, 0);
    button(card, 283, 311, 167, 60, "离线演示", false, SIMULATE, 0);
}

static void header(lv_obj_t *root)
{
    lv_obj_t *bar = box(root, 0, 0, 854, 72, 0, WHITE);
    center(box(bar, 20, 13, 46, 46, 15, BLUE), LV_SYMBOL_HOME, &lv_font_montserrat_28, WHITE);
    const catalog_t *cat = &v->cat;
    text_at(bar, 79, 23, 151, cat->home_count ? cat->homes[cat->selected].name : "米家中控", CN, INK);
    const char *tabs[] = {"设备", "场景", "设置"};
    for (int i = 0; i < 3; i++) {
        bool focus = page == (page_t)i || (i == DEVICES && page == PROPERTIES);
        lv_obj_t *b = button(bar, 235 + 106*i, 10, 98, 52, tabs[i], focus, TAB, i);
        if (!focus) lv_obj_set_style_bg_color(b, lv_color_hex(WHITE), 0);
    }
    if (v->demo) center(box(bar, 582, 16, 120, 40, 20, 0xFFF1D9), "离线演示", CN, 0x99560B);
    else {
        bool wifi = net_connected();
        text_at(bar, 603, 25, 0, LV_SYMBOL_WIFI, ICON, wifi ? GREEN : MUTED);
        text_at(bar, 639, 23, 0, wifi ? "已连接" : "离线", CN, wifi ? GREEN : MUTED);
    }
    clock_label = text_at(bar, 737, 20, 0, "--:--", &lv_font_montserrat_28, INK);
}

static void pages(lv_obj_t *root, int count, int per)
{
    int n = (count + per - 1) / per;
    if (offset >= n || offset < 0) offset = 0;
    if (n < 2) return;
    char info[32];
    snprintf(info, sizeof(info), "%d / %d", offset+1, n);
    if (offset) button(root, 606, 425, 62, 47, LV_SYMBOL_LEFT, false, PREV, 0);
    text_at(root, 687, 436, 76, info, CN, INK);
    if (offset < n - 1) button(root, 772, 425, 62, 47, LV_SYMBOL_RIGHT, false, NEXT, 0);
}

static void device_icon(lv_obj_t *tile, const char *model)
{
    const char *icon = LV_SYMBOL_POWER;
    uint32_t bg = PALE, fg = BLUE;
    if (strstr(model, "light") || strstr(model, "bulb")) {
        icon = LV_SYMBOL_CHARGE; bg = 0xFFF1D9; fg = 0xBE7406;
    } else if (strstr(model, "aircondition") || strstr(model, "fan")) {
        icon = LV_SYMBOL_REFRESH; bg = 0xDDF5F8; fg = 0x08799A;
    } else if (strstr(model, "camera")) {
        icon = LV_SYMBOL_EYE_OPEN; bg = 0xEAE6FC; fg = 0x7551CF;
    } else if (strstr(model, "sensor")) {
        icon = LV_SYMBOL_TINT; bg = 0xDDF5EF; fg = GREEN;
    } else if (strstr(model, "tv") || strstr(model, "television")) {
        icon = LV_SYMBOL_VIDEO; bg = 0xFBE6EE; fg = 0xB64C7B;
    }
    center(box(tile, 17, 16, 48, 48, 16, bg), icon, &lv_font_montserrat_28, fg);
}

static void devices(lv_obj_t *root)
{
    const catalog_t *c = &v->cat;
    lv_obj_t *side = box(root, 18, 88, 176, 326, 18, 0x193765);
    lv_obj_t *title = box(side, 10, 10, 156, 48, 12, 0x25487B);
    text_at(title, 14, 11, 0, "房间", CN, WHITE);
    text_at(title, 116, 14, 0, LV_SYMBOL_REFRESH, ICON, 0xC9E3FF);
    enable(title, REFRESH, 0);
    rooms = box(side, 10, 65, 156, 250, 0, 0x193765);
    lv_obj_add_flag(rooms, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_scroll_dir(rooms, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(rooms, LV_SCROLLBAR_MODE_AUTO);
    if (room >= c->room_count) room = -1;
    for (int i = -1; i < c->room_count; i++) {
        lv_obj_t *b = box(rooms, 0, 51*(i + 1), 154, 46, 13, room == i ? WHITE : 0x193765);
        text_at(b, 14, 10, 128, i == -1 ? "全部设备" : c->rooms[i].name, CN, room == i ? INK : 0xCDE1FF);
        enable(b, ROOM, i);
    }
    if (room_scroll > 0) lv_obj_scroll_to_y(rooms, room_scroll, LV_ANIM_OFF);
    int ids[CATALOG_MAX_DEVICES], n = 0;
    for (int i = 0; i < c->device_count; i++) {
        if (room == -1 || c->devices[i].room == room) ids[n++] = i;
    }
    pages(root, n, 6);
    if (!n) {
        text_at(root, 352, 193, 0, v->busy ? "正在同步设备" : "没有找到设备", CN, MUTED);
        if (!v->busy) button(root, 348, 247, 170, 56, "重新同步", true, REFRESH, 0);
    }
    for (int i = 0; i < 6 && offset*6+i < n; i++) {
        int index = ids[offset*6+i];
        const device_t *d = &c->devices[index];
        lv_obj_t *tile = box(root, 208+(i%3)*213, 88+(i/3)*169, 200, 157, 18, WHITE);
        device_icon(tile, d->model);
        text_at(tile, 128, 25, 0, d->online ? "在线" : "离线", CN, d->online ? GREEN : MUTED);
        text_at(tile, 16, 77, 168, d->name, CN, INK);
        text_at(tile, 16, 115, 136, d->room >= 0 ? c->rooms[d->room].name : "未分配", CN, MUTED);
        text_at(tile, 166, 118, 0, LV_SYMBOL_RIGHT, ICON, 0x9AAFCB);
        enable(tile, LOAD, index);
    }
}

static void scene_page(lv_obj_t *root)
{
    if (pending >= 0 && pending < v->cat.scene_count) {
        lv_obj_t *card = box(root, 142, 116, 570, 268, 24, WHITE);
        text_at(card, 36, 32, 0, v->demo ? "模拟执行场景" : "确认执行米家场景？", CN, MUTED);
        text_at(card, 36, 94, 496, v->cat.scenes[pending].name, CN, INK);
        button(card, 36, 176, 230, 60, "取消", false, CANCEL, 0);
        button(card, 280, 176, 250, 60, "确认执行", true, CONFIRM, 0);
        return;
    }
    int n = v->cat.scene_count;
    pages(root, n, 6);
    text_at(root, 24, 95, 0, n ? "手动场景" : "未读取到手动场景，请在米家创建后同步", CN, MUTED);
    for (int i = 0; i < 6 && offset*6+i < n; i++) {
        int index = offset*6+i;
        lv_obj_t *tile = box(root, 20+(i%2)*414, 142+(i/2)*92, 400, 80, 17, WHITE);
        center(box(tile, 17, 14, 52, 52, 16, PALE), LV_SYMBOL_PLAY, ICON, BLUE);
        text_at(tile, 90, 27, 280, v->cat.scenes[index].name, CN, INK);
        enable(tile, SHOW_SCENE, index);
    }
}

static void settings(lv_obj_t *root)
{
    lv_obj_t *card = box(root, 20, 90, 814, 322, 22, WHITE);
    text_at(card, 26, 30, 0, "无线网络", CN, INK);
    text_at(card, 172, 30, 402, network, CN, MUTED);
    button(card, 600, 16, 186, 54, "更换网络", false, WIFI, 0);
    box(card, 26, 85, 760, 1, 0, BG);
    text_at(card, 26, 116, 0, "当前家庭", CN, INK);
    text_at(card, 172, 116, 404, v->cat.home_count ? v->cat.homes[v->cat.selected].name : "暂无家庭", CN, MUTED);
    if (v->cat.home_count > 1) button(card, 600, 102, 186, 54, "下一个家庭", false, NEXT_HOME, 0);
    box(card, 26, 171, 760, 1, 0, BG);
    text_at(card, 26, 202, 0, "账号", CN, INK);
    text_at(card, 172, 202, 404, v->demo ? "离线演示" : v->remembered ? "已在本机保存授权" : "仅本次登录", CN, MUTED);
    button(card, 600, 188, 186, 54, v->demo ? "退出演示" : "退出并清除授权", false, UNLINK, 0);
    text_at(card, 26, 271, 0, "ESPP4-A   /   854 × 480   /   v0.1", CN, MUTED);
    if (!v->demo) button(card, 600, 255, 186, 54, "同步设备", true, REFRESH, 0);
}

static void value_text(char out[64], const spec_prop_t *p)
{
    if (!p->known) strcpy(out, "未知");
    else if (p->kind == SPEC_BOOL) strcpy(out, p->value ? "开" : "关");
    else if (p->kind == SPEC_NUMBER) snprintf(out, 64, "%g %s", p->value, p->unit);
    else {
        strcpy(out, "未知");
        for (int i = 0; i < p->option_count; i++) {
            if (p->value == p->options[i].value) strcpy(out, p->options[i].name);
        }
    }
}

static void detail(lv_obj_t *root)
{
    button(root, 20, 86, 102, 50, "返回", false, BACK, 0);
    text_at(root, 145, 98, 500, v->cat.devices[v->device].name, CN, INK);
    button(root, 688, 86, 146, 50, "刷新状态", false, REFRESH, 0);
    pages(root, v->detail.count, 4);
    for (int i = 0; i < 4 && offset*4+i < v->detail.count; i++) {
        int j = offset*4+i;
        const spec_prop_t *p = &v->detail.props[j];
        lv_obj_t *row = box(root, 20, 147+i*68, 814, 61, 15, WHITE);
        text_at(row, 22, 17, 320, p->name, CN, INK);
        char value[64];
        value_text(value, p);
        text_at(row, 354, 17, 225, value, CN, p->known ? BLUE : MUTED);
        if (!p->known || !p->writable) {
            text_at(row, 652, 17, 0, p->known ? "只读" : "暂不可用", CN, MUTED);
        } else if (p->kind == SPEC_BOOL) {
            button(row, 602, 6, 193, 49, p->value ? "关闭" : "开启", !p->value, SET_PROP, j);
        } else {
            bool number = p->kind == SPEC_NUMBER;
            if (!number || p->value > p->min)
                button(row, 602, 6, 92, 49, number ? LV_SYMBOL_MINUS : LV_SYMBOL_LEFT, false, SET_MINUS, j);
            if (!number || p->value < p->max)
                button(row, 703, 6, 92, 49, number ? LV_SYMBOL_PLUS : LV_SYMBOL_RIGHT, false, SET_PLUS, j);
        }
    }
}

static void draw(void)
{
    bool active = v->authorized || v->demo;
    if (last_active != active || last_home != v->cat.selected) {
        last_active = active;
        last_home = v->cat.selected;
        room = -1;
        room_scroll = offset = 0;
        page = DEVICES;
        pending = -1;
        remember = false;
    }
    if (last_device != v->device) {
        last_device = v->device;
        page = v->device >= 0 ? PROPERTIES : DEVICES;
        offset = 0;
    }
    lv_obj_t *root = lv_screen_active();
    rooms = clock_label = NULL;
    lv_obj_clean(root);
    if (!active) start_page(root);
    else {
        header(root);
        if (page == PROPERTIES && v->device >= 0 && v->device < v->cat.device_count) detail(root);
        else if (page == SETTINGS) settings(root);
        else if (page == SCENE_LIST) scene_page(root);
        else devices(root);
    }
    text_at(root, 24, 436, 563, v->message, CN, v->busy ? BLUE : MUTED);
    update_clock();
    dirty = false;
}

static void tick(lv_timer_t *timer)
{
    (void)timer;
    static uint32_t last;
    if (lv_tick_elaps(last) >= 1000) {
        last = lv_tick_get();
        char next[96];
        net_status(next, sizeof(next));
        if (strcmp(next, network)) {
            strcpy(network, next);
            dirty = true;
        }
        update_clock();
    }
    // Do not delete widgets while LVGL is dispatching input events.
    if (dirty) draw();
}

void ui_refresh(void) { dirty = true; }

void ui_start(panel_t *view)
{
    v = view;
    lv_obj_t *root = lv_screen_active();
    lv_obj_remove_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(root, lv_color_hex(BG), 0);
    net_status(network, sizeof(network));
    draw();
    lv_timer_create(tick, 40, NULL);
}


