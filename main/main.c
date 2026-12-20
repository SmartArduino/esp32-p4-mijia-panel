#include <stdlib.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "board.h"
#include "cloud.h"
#include "control.h"
#include "demo.h"
#include "net.h"
#include "panel.h"
#include "props.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "nvs_flash.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

#define SCENES "/appgateway/miot/appsceneservice/AppSceneService/"
#define HOMES_REQUEST "{\"fg\":true,\"fetch_share\":true,\"fetch_share_dev\":true," \
                      "\"fetch_cariot\":true,\"limit\":300,\"app_ver\":7,\"plat_form\":0}"

typedef struct { command_t cmd; int index; double value; } job_t;
static QueueHandle_t jobs;
static panel_t *view;
static atomic_bool canceled;
static bool login_active;

static bool user_canceled(void) { return atomic_load(&canceled); }
static bool time_valid(void) { return time(NULL) > 1735689600; }

static void status(const char *s)
{
    snprintf(view->message, sizeof(view->message), "%s", s);
    ui_refresh();
}

static bool show_qr(const char *url)
{
    if (strlen(url) >= sizeof(view->qr)) return false;
    board_lock(0);
    bool show = !user_canceled();
    if (show) {
        strcpy(view->qr, url);
        status("请打开米家 App 扫码并在手机上确认");
    }
    board_unlock();
    return show;
}

void panel_cancel_login(void)
{
    if (login_active) {
        atomic_store(&canceled, true);
        memset(view->qr, 0, sizeof(view->qr));
        status("已取消，等待当前连接关闭");
    }
}

void panel_submit(command_t cmd, int index, double value)
{
    if (view->busy) return;
    if (cmd == LOGIN && (view->authorized || view->demo)) return;
    if (cmd == DEMO && view->authorized) return;
    if (cmd != DEMO && cmd != LOGOUT && !view->demo) {
        if (!net_connected()) { status("请先连接 Wi-Fi"); return; }
        if (!time_valid()) { status("正在校时，请稍后重试"); return; }
        if (cmd != LOGIN && !view->authorized) { status("请先登录米家"); return; }
    }
    job_t j = {cmd, index, value};
    view->busy = true;
    login_active = cmd == LOGIN;
    atomic_store(&canceled, false);
    if (xQueueSend(jobs, &j, 0) != pdTRUE) {
        view->busy = login_active = false;
        status("请稍后重试");
        return;
    }
    static const char *const msg[] = {"正在获取登录二维码", "正在退出", "正在同步家庭和设备",
        "正在读取设备规格和状态", "正在读取状态", "正在写入并回读", "正在提交场景", "正在加载演示"};
    status(msg[cmd]);
}

static cJSON *post_owned(const char *path, char *body)
{
    cJSON *res = cloud_post(path, body);
    cJSON_free(body);
    return res;
}

static const char *sync_home(int selected)
{
    // Construct a replacement in PSRAM. A failed refresh preserves the prior view.
    catalog_t *cat = heap_caps_calloc(1, sizeof(*cat), MALLOC_CAP_SPIRAM);
    if (!cat) return "内存不足";
    cJSON *homes = cloud_post("/v2/homeroom/gethome_merged", HOMES_REQUEST);
    bool ok = catalog_homes(cat, homes, selected);
    if (ok && selected >= 0 && selected < view->cat.home_count) {
        // A shared home may change position between requests. Use the actual ID.
        for (int i = 0; i < cat->home_count; i++) {
            if (!strcmp(view->cat.homes[selected].id, cat->homes[i].id)) {
                if (i != cat->selected) ok = catalog_homes(cat, homes, i);
                break;
            }
        }
    }
    cJSON_Delete(homes);
    bool scene_ok = true;
    if (ok && cat->home_count) {
        do {
            cJSON *page = post_owned("/home/home_device_list", catalog_device_request(cat));
            ok = catalog_devices(cat, page);
            cJSON_Delete(page);
        } while (ok && cat->next_did[0]);
        if (ok) {
            cJSON *scenes = post_owned(SCENES "GetSimpleSceneList", catalog_scene_request(cat, -1));
            scene_ok = catalog_scenes(cat, scenes);
            cJSON_Delete(scenes);
        }
    }
    if (ok) {
        board_lock(0);
        view->cat = *cat;
        memset(&view->detail, 0, sizeof(view->detail));
        view->device = -1;
        board_unlock();
    }
    free(cat);
    if (!ok) return cloud_error();
    if (!scene_ok) return "设备已同步，未能读取手动场景";
    return view->cat.truncated ? "已同步部分设备或场景，超出显示上限" : "家庭数据已同步";
}

static void pause_ms(unsigned ms)
{
    vTaskDelay(pdMS_TO_TICKS(ms));
}

static const char *device_job(job_t job)
{
    int index = job.cmd == OPEN ? job.index : view->device;
    if (index < 0 || index >= view->cat.device_count) return "请重新选择设备";
    device_t *d = &view->cat.devices[index];
    spec_t *s = heap_caps_calloc(1, sizeof(*s), MALLOC_CAP_SPIRAM);
    if (!s) return "内存不足";
    const char *msg = NULL;
    if (view->demo) demo_device(index, s);
    else if (job.cmd == OPEN) {
        cJSON *instance = cloud_spec(d->urn);
        if (!instance) msg = cloud_error();
        else if (!spec_parse(instance, s)) msg = "该设备没有支持的可读属性";
        cJSON_Delete(instance);
    } else *s = view->detail;
    if (msg) { free(s); return msg; }

    if (job.cmd == WRITE) {
        int k = job.index;
        if (k < 0 || k >= s->count || !s->props[k].known || !spec_can_write(&s->props[k], job.value)) {
            free(s);
            return "属性不可写或数值越界";
        }

        if (view->demo) {
            demo_change(index, k, job.value);
            demo_device(index, s);
        } else {
            msg = write_and_read(d->did, s, k, job.value, cloud_post, pause_ms);
        }
    } else if (!view->demo) {
        int known = 0;
        for (int i = 0; i < s->count; i += 10) {
            int count = s->count - i < 10 ? s->count - i : 10;
            cJSON *res = post_owned("/miotspec/prop/get", props_get(d->did, s, i, count));
            known += props_read(res, d->did, s, i, count);
            cJSON_Delete(res);
        }
        msg = known == s->count ? "状态已读取" : known ? "部分属性未读到" : "未读到状态，请检查设备或授权";
    }
    board_lock(0);
    view->device = index;
    view->detail = *s;
    board_unlock();
    free(s);
    return msg ? msg : "演示数据，仅在本机生效";
}

static const char *process(job_t j)
{
    switch (j.cmd) {
    case LOGIN: {
        bool ok = cloud_login(show_qr, user_canceled);
        board_lock(0);
        memset(view->qr, 0, sizeof(view->qr));
        login_active = false;
        ui_refresh();
        board_unlock();
        if (user_canceled()) {
            if (ok) cloud_logout();
            return "已取消扫码";
        }
        if (!ok) return cloud_error();
        bool saved = j.index && cloud_persist();
        board_lock(0);
        view->authorized = true;
        view->remembered = saved;
        status("登录成功，正在同步家庭");
        board_unlock();
        const char *result = sync_home(0);
        return j.index && !saved ? "已登录，未能保存授权" : result;
    }
    case LOGOUT: {
        bool erased = view->demo || cloud_logout();
        board_lock(0);
        memset(view, 0, sizeof(*view));
        view->busy = true;
        view->device = -1;
        board_unlock();
        return erased ? "已退出" : "未能清除本地授权，请重试";
    }
    case DEMO:
        board_lock(0);
        view->demo = true;
        demo_load(&view->cat);
        board_unlock();
        return "离线演示，不会控制真实设备";
    case SYNC: return view->demo ? "离线演示" : sync_home(j.index);
    case RUN: {
        if (view->demo) return "模拟场景，未发送命令";
        if (j.index < 0 || j.index >= view->cat.scene_count) return "请重新选择场景";
        cJSON *result = post_owned(SCENES "NewRunScene", catalog_scene_request(&view->cat, j.index));
        bool ok = result && !cJSON_IsFalse(result) && !cJSON_IsNull(result);
        cJSON_Delete(result);
        return ok ? "场景已提交，请在米家查看执行结果" : "场景提交未确认";
    }
    default: return device_job(j);
    }
}

static void worker(void *unused)
{
    job_t j;
    bool restore = view->authorized, connected = false;
    for (;;) {
        bool online = net_connected();
        if (online && !connected) esp_netif_sntp_start();
        connected = online;
        if (xQueueReceive(jobs, &j, pdMS_TO_TICKS(1000))) {
            restore = false;
            const char *msg = process(j);
            board_lock(0);
            view->busy = false;
            status(msg);
            board_unlock();
        } else if (restore && net_connected() && time_valid()) {
            board_lock(0);
            if (!view->busy && view->authorized) panel_submit(SYNC, 0, 0);
            board_unlock();
            restore = false;
        }
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(board_init());
    view = heap_caps_calloc(1, sizeof(*view), MALLOC_CAP_SPIRAM);
    jobs = xQueueCreate(1, sizeof(job_t));
    ESP_ERROR_CHECK(view && jobs ? ESP_OK : ESP_ERR_NO_MEM);
    view->device = -1;
    view->authorized = view->remembered = cloud_restore();
    setenv("TZ", "CST-8", 1);
    tzset();
    esp_log_level_set("HTTP_CLIENT", ESP_LOG_NONE);
    if (net_start()) {
        esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2,
                                  ESP_SNTP_SERVER_LIST("ntp.aliyun.com", "pool.ntp.org"));
        cfg.start = false; // Start after DHCP, then restart on reconnect.
        ESP_ERROR_CHECK(esp_netif_sntp_init(&cfg));
    }
    board_lock(0);
    ui_start(view);
    board_unlock();
    ESP_ERROR_CHECK(xTaskCreate(worker, "mi_worker", 24576, NULL, 4, NULL) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM);
}

