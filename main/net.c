#include "net.h"

#include <stdio.h>
#include <string.h>
#include "esp_check.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"

static const char *TAG = "mijia_net";

typedef struct {
    char ssid[33];
    char password[64];
} profile_t;

// The worker owns the Wi-Fi driver after startup. Neither the LVGL task nor
// the IDF event loop waits for a hardware operation or NVS write.
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static struct {
    bool ready, started, connecting, associated, retrying, changed, save_failed;
    esp_ip4_addr_t ip;
    int64_t next_attempt;
    profile_t profile;
    int count;
    net_ap_t aps[NET_MAX_APS];
} state;

static void load_profile(void)
{
    nvs_handle_t nvs;
    if (nvs_open("mijia_net", NVS_READONLY, &nvs) != ESP_OK) return;
    size_t size = sizeof(profile_t);
    profile_t p = {0};
    if (nvs_get_blob(nvs, "profile", &p, &size) == ESP_OK && size == sizeof(p) &&
        p.ssid[0] && !p.ssid[32] && !p.password[63]) {
        portENTER_CRITICAL(&mux);
        state.profile = p;
        portEXIT_CRITICAL(&mux);
    }
    mbedtls_platform_zeroize(&p, sizeof(p));
    nvs_close(nvs);
}

static bool save_profile(const profile_t *p)
{
    nvs_handle_t nvs;
    if (nvs_open("mijia_net", NVS_READWRITE, &nvs) != ESP_OK) return false;
    // Store both fields atomically after DHCP succeeds. A mistyped password
    // must not overwrite the previous working profile on flash.
    bool ok = nvs_set_blob(nvs, "profile", p, sizeof(*p)) == ESP_OK && nvs_commit(nvs) == ESP_OK;
    nvs_close(nvs);
    return ok;
}

bool net_connected(void)
{
    portENTER_CRITICAL(&mux);
    bool online = state.ip.addr != 0;
    portEXIT_CRITICAL(&mux);
    return online;
}

bool net_is_configured(void)
{
    portENTER_CRITICAL(&mux);
    bool configured = state.profile.ssid[0] != 0;
    portEXIT_CRITICAL(&mux);
    return configured;
}

void net_status(char *buf, size_t len)
{
    if (!buf || !len) return;
    portENTER_CRITICAL(&mux);
    esp_ip4_addr_t ip = state.ip;
    const char *status = !state.ready ? "无线网络不可用" :
                         ip.addr ? (state.save_failed ? "已连接，未保存" : "已连接") :
                         !state.profile.ssid[0] ? "未设置网络" :
                         state.retrying ? "连接失败，正在重试" : "正在连接";
    portEXIT_CRITICAL(&mux);
    if (ip.addr) {
        char addr[16];
        esp_ip4addr_ntoa(&ip, addr, sizeof(addr));
        snprintf(buf, len, "%s  %s", status, addr);
    } else {
        strlcpy(buf, status, len);
    }
}

bool net_scan_begin(void)
{
    portENTER_CRITICAL(&mux);
    bool ready = state.ready;
    if (ready) state.count = NET_SCAN_PENDING;
    portEXIT_CRITICAL(&mux);
    return ready;
}

int net_scan_read(net_ap_t out[NET_MAX_APS])
{
    portENTER_CRITICAL(&mux);
    int n = state.count;
    if (n > 0) memcpy(out, state.aps, n * sizeof(*out));
    portEXIT_CRITICAL(&mux);
    return n;
}

bool net_join(const net_ap_t *ap, const char *password)
{
    if (!ap || !ap->ssid[0] || !password || strnlen(ap->ssid, sizeof(ap->ssid)) > 32) return false;
    size_t len = strlen(password);
    if (ap->secure ? (len < 8 || len > 63) : len != 0) return false;

    profile_t p = {0};
    strlcpy(p.ssid, ap->ssid, sizeof(p.ssid));
    strlcpy(p.password, password, sizeof(p.password));
    portENTER_CRITICAL(&mux);
    bool accept = state.ready && state.count != NET_SCAN_PENDING;
    if (accept) {
        state.profile = p;
        state.ip.addr = 0;
        state.connecting = state.associated = state.retrying = state.save_failed = false;
        state.changed = true;
        state.next_attempt = 0;
    }
    portEXIT_CRITICAL(&mux);
    mbedtls_platform_zeroize(&p, sizeof(p));
    return accept;
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&mux);
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        state.started = true;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED && state.connecting) {
        const wifi_event_sta_connected_t *e = data;
        state.associated = e->ssid_len == strlen(state.profile.ssid) &&
                           memcmp(e->ssid, state.profile.ssid, e->ssid_len) == 0;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP && state.associated) {
        const ip_event_got_ip_t *e = data;
        state.ip = e->ip_info.ip;
        state.retrying = false;
    } else if ((base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) ||
               (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP)) {
        state.ip.addr = 0;
        state.associated = false;
        state.connecting = false;
        if (state.next_attempt && state.count != NET_SCAN_PENDING) {
            state.retrying = true;
            state.next_attempt = now + 5000000;
        }
    }
    portEXIT_CRITICAL(&mux);
}

static int scan(void)
{
    // The P4 wireless component cannot scan while trying to associate.
    if (!net_connected() && net_is_configured()) {
        esp_wifi_disconnect();
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    static wifi_ap_record_t records[40];
    uint16_t num = sizeof(records) / sizeof(records[0]);
    if (esp_wifi_scan_start(NULL, true) != ESP_OK ||
        esp_wifi_scan_get_ap_records(&num, records) != ESP_OK) return NET_SCAN_FAILED;

    // Only the worker may change the result list while its count is pending.
    int n = 0;
    for (int i = 0; i < num && n < NET_MAX_APS; ++i) {
        const wifi_ap_record_t *r = &records[i];
        if (!r->ssid[0]) continue;
        bool secure = r->authmode != WIFI_AUTH_OPEN;
        int j = 0;
        while (j < n && (secure != state.aps[j].secure ||
                         strncmp(state.aps[j].ssid, (const char *)r->ssid, 32) != 0)) ++j;
        if (j < n && state.aps[j].rssi >= r->rssi) continue;
        net_ap_t *ap = &state.aps[j];
        memcpy(ap->ssid, r->ssid, 32);
        ap->ssid[32] = 0;
        ap->rssi = r->rssi;
        ap->channel = r->primary;
        ap->secure = secure;
        if (j == n) ++n;
    }
    return n;
}

static void connect_sta(const profile_t *p)
{
    // Drain events from the old station before starting a new connection.
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(200));
    wifi_config_t cfg = {0};
    memcpy(cfg.sta.ssid, p->ssid, sizeof(cfg.sta.ssid));
    memcpy(cfg.sta.password, p->password, sizeof(p->password));
    cfg.sta.threshold.authmode = p->password[0] ? WIFI_AUTH_WPA_PSK : WIFI_AUTH_OPEN;
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &cfg);
    mbedtls_platform_zeroize(&cfg, sizeof(cfg));
    int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&mux);
    // A user can choose a different AP while the previous STA disconnects.
    bool current = !memcmp(p, &state.profile, sizeof(*p)) && state.count != NET_SCAN_PENDING;
    if (current) {
        state.connecting = err == ESP_OK;
        state.next_attempt = now + 25000000; // bound association and DHCP
    }
    portEXIT_CRITICAL(&mux);
    if (!current) return;
    if (err == ESP_OK) err = esp_wifi_connect();
    if (err != ESP_OK) {
        portENTER_CRITICAL(&mux);
        if (state.next_attempt) {
            state.connecting = false;
            state.retrying = true;
            state.next_attempt = now + 5000000;
        }
        portEXIT_CRITICAL(&mux);
    }
}

static void net_worker(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(250));
        int64_t now = esp_timer_get_time();
        portENTER_CRITICAL(&mux);
        bool scanning = state.started && state.count == NET_SCAN_PENDING;
        bool join = !scanning && state.started && !state.ip.addr && state.profile.ssid[0] &&
                    now >= state.next_attempt;
        bool persist = !scanning && state.ip.addr && state.changed;
        if (join || (scanning && !state.ip.addr)) {
            state.next_attempt = 0;
            state.connecting = state.associated = false;
        }
        if (persist) state.changed = false;
        profile_t profile;
        if (join || persist) profile = state.profile;
        portEXIT_CRITICAL(&mux);

        if (scanning) {
            int count = scan();
            portENTER_CRITICAL(&mux);
            state.count = count;
            if (!state.ip.addr) state.next_attempt = 0;
            portEXIT_CRITICAL(&mux);
        } else if (join) {
            connect_sta(&profile);
        } else if (persist && !save_profile(&profile)) {
            portENTER_CRITICAL(&mux);
            if (!state.changed) state.save_failed = true;
            portEXIT_CRITICAL(&mux);
        }
        if (join || persist) mbedtls_platform_zeroize(&profile, sizeof(profile));
    }
}

static esp_err_t start_station(void)
{
    ESP_RETURN_ON_ERROR(esp_netif_init(), TAG, "Network stack");
    ESP_RETURN_ON_ERROR(esp_event_loop_create_default(), TAG, "Event loop");
    ESP_RETURN_ON_FALSE(esp_netif_create_default_wifi_sta(), ESP_ERR_NO_MEM, TAG, "STA interface");
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_RETURN_ON_ERROR(esp_wifi_init(&cfg), TAG, "Wireless module");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL), TAG, "Wi-Fi events");
    ESP_RETURN_ON_ERROR(esp_event_handler_register(IP_EVENT, ESP_EVENT_ANY_ID, on_event, NULL), TAG, "IP events");
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "STA mode");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "STA start");
    esp_wifi_set_ps(WIFI_PS_NONE);
    return ESP_OK;
}

bool net_start(void)
{
    load_profile();
    if (start_station() != ESP_OK ||
        xTaskCreate(net_worker, "wifi_worker", 6144, NULL, 4, NULL) != pdPASS) return false;
    portENTER_CRITICAL(&mux);
    state.ready = true;
    portEXIT_CRITICAL(&mux);
    return true;
}
