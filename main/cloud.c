#include "cloud.h"
#include "wire.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_random.h"
#include "mbedtls/platform_util.h"
#include "nvs.h"

#define ACCOUNT "https://account.xiaomi.com"
#define SERVICE ACCOUNT "/pass/serviceLogin?_json=true&sid=mijia&_locale=zh_CN"
#define MI_API "https://api.mijia.tech/app"
#define SPEC_API "https://miot-spec.org/miot-spec-v2/instance?type="
#define FIELD(o,k) cJSON_GetObjectItemCaseSensitive(o,k)
#define STR(o,k) cJSON_GetStringValue(FIELD(o,k))

typedef struct {
    char cuser[128], service[1024], security[160], device[33];
} session_t;

static session_t auth;
static char issue[128];

const char *cloud_error(void) { return issue[0] ? issue : "响应格式不正确"; }

static void wipe_free(char *s)
{
    if (s) mbedtls_platform_zeroize(s, strlen(s));
    free(s);
}

static bool safe_field(const char *s, size_t max)
{
    if (!s || !s[0] || strnlen(s, max) >= max) return false;
    for (; *s; s++) if ((unsigned char)*s <= 32 || (unsigned char)*s >= 127 || *s == ';') return false;
    return true;
}

static bool valid(const session_t *a)
{
    return safe_field(a->cuser, sizeof(a->cuser)) && safe_field(a->service, sizeof(a->service)) &&
           safe_field(a->security, sizeof(a->security)) && safe_field(a->device, sizeof(a->device));
}

bool cloud_ready(void) { return valid(&auth); }

bool cloud_restore(void)
{
    nvs_handle_t handle;
    if (nvs_open("mi_account", NVS_READONLY, &handle) != ESP_OK) return false;
    size_t n = sizeof(auth);
    bool ok = nvs_get_blob(handle, "session_v1", &auth, &n) == ESP_OK && n == sizeof(auth) && valid(&auth);
    nvs_close(handle);
    if (!ok) mbedtls_platform_zeroize(&auth, sizeof(auth));
    return ok;
}

bool cloud_persist(void)
{
    nvs_handle_t handle;
    if (!cloud_ready() || nvs_open("mi_account", NVS_READWRITE, &handle) != ESP_OK) return false;
    bool ok = nvs_set_blob(handle, "session_v1", &auth, sizeof(auth)) == ESP_OK && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return ok;
}

bool cloud_logout(void)
{
    mbedtls_platform_zeroize(&auth, sizeof(auth));
    nvs_handle_t handle;
    esp_err_t err = nvs_open("mi_account", NVS_READWRITE, &handle);
    if (err != ESP_OK) return false;
    err = nvs_erase_key(handle, "session_v1");
    bool ok = (err == ESP_ERR_NVS_NOT_FOUND || err == ESP_OK) && nvs_commit(handle) == ESP_OK;
    nvs_close(handle);
    return ok;
}

typedef struct {
    char *body;
    size_t used, capacity, limit;
    session_t *login;
    bool failed;
} reply_t;

static esp_err_t receive(esp_http_client_event_t *e)
{
    reply_t *r = e->user_data;
    if (e->event_id == HTTP_EVENT_ON_HEADER && r->login && !strcasecmp(e->header_key, "Set-Cookie")) {
        const char *p = e->header_value;
        while (*p == ' ') p++;
        if (!strncmp(p, "serviceToken=", 13)) {
            p += 13;
            size_t n = strcspn(p, ";\r\n");
            if (n && n < sizeof(r->login->service)) {
                memcpy(r->login->service, p, n);
                r->login->service[n] = 0;
            }
        }
    }
    if (e->event_id != HTTP_EVENT_ON_DATA || r->failed || e->data_len <= 0) return ESP_OK;
    if ((size_t)e->data_len > r->limit - r->used) {
        r->failed = true;
        return ESP_FAIL;
    }
    size_t n = r->used + e->data_len;
    if (n + 1 > r->capacity) {
        size_t cap = (n + 4096) & ~(size_t)4095;
        char *new_buf = realloc(r->body, cap);
        if (!new_buf) {
            r->failed = true;
            return ESP_ERR_NO_MEM;
        }
        r->body = new_buf;
        r->capacity = cap;
    }
    memcpy(r->body + r->used, e->data, e->data_len);
    r->used = n;
    r->body[n] = 0;
    return ESP_OK;
}

// Redirects are never followed with account headers. Only an explicitly
// validated account callback can populate a pending session.
static char *request(const char *url, const char *cookie, const char *form,
                     session_t *login, int timeout_ms)
{
    reply_t r = {.limit = form ? 1024 * 1024 : 384 * 1024, .login = login};
    esp_http_client_config_t cfg = {
        .url = url, .method = form ? HTTP_METHOD_POST : HTTP_METHOD_GET,
        .user_agent = "ESPP4-A/MijiaPanel/0.1", .disable_auto_redirect = true,
        .max_authorization_retries = -1, .timeout_ms = timeout_ms,
        .crt_bundle_attach = esp_crt_bundle_attach, .event_handler = receive, .user_data = &r,
        .buffer_size = 4096, .buffer_size_tx = 8192,
    };
    issue[0] = 0;
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return NULL;
    bool ok = esp_http_client_set_header(c, "Accept-Encoding", "identity") == ESP_OK;
    if (cookie) ok = ok && esp_http_client_set_header(c, "Cookie", cookie) == ESP_OK;
    if (form) {
        ok = ok && esp_http_client_set_header(c, "Content-Type", "application/x-www-form-urlencoded") == ESP_OK &&
             esp_http_client_set_header(c, "miot-accept-encoding", "GZIP") == ESP_OK &&
             esp_http_client_set_header(c, "miot-encrypt-algorithm", "ENCRYPT-RC4") == ESP_OK &&
             esp_http_client_set_post_field(c, form, strlen(form)) == ESP_OK;
    }
    esp_err_t err = ok ? esp_http_client_perform(c) : ESP_FAIL;
    int status = esp_http_client_get_status_code(c);
    esp_http_client_cleanup(c);
    if (status == 401 || status == 403) strcpy(issue, "授权失效或受限，请退出后重新扫码");
    else if (r.failed) strcpy(issue, "返回数据过大或内存不足");
    else if (err != ESP_OK) snprintf(issue, sizeof(issue), "网络或证书错误 %s", esp_err_to_name(err));
    else if (login && login->service[0] && status >= 200 && status < 400) {
        if (!r.body) r.body = strdup("");
    } else if (status != 200) snprintf(issue, sizeof(issue), "云端 HTTP %d", status);
    else if (!r.used) strcpy(issue, "云端未返回数据");
    if (issue[0]) {
        wipe_free(r.body);
        return NULL;
    }
    return r.body;
}

static cJSON *get_json(const char *url, const char *cookie, int timeout)
{
    char *body = request(url, cookie, NULL, NULL, timeout);
    cJSON *obj = mi_json(body);
    wipe_free(body);
    return obj;
}

static bool login_result(const cJSON *obj)
{
    const cJSON *code = FIELD(obj, "code");
    return cJSON_IsObject(obj) && (!code || (cJSON_IsNumber(code) && code->valuedouble == 0));
}

bool cloud_login(bool (*show_qr)(const char *), bool (*canceled)(void))
{
    session_t pending = {0};
    snprintf(pending.device, sizeof(pending.device), "%08lx%08lx%08lx%08lx",
             (unsigned long)esp_random(), (unsigned long)esp_random(),
             (unsigned long)esp_random(), (unsigned long)esp_random());
    char cookie[128];
    snprintf(cookie, sizeof(cookie), "deviceId=%s; pass_o=%.16s; uLocale=zh_CN", pending.device, pending.device);
    cJSON *service = get_json(SERVICE, cookie, 12000);
    const char *location = STR(service, "location");
    const char *query = location ? strchr(location, '?') : NULL;
    char *url = NULL;
    cJSON *qr = NULL, *poll = NULL;
    char *ack = NULL;
    bool ok = false;
    if (!query || strpbrk(query, " \r\n\t#") || strlen(query) > 3072 || canceled()) goto done;
    if (asprintf(&url, ACCOUNT "/longPolling/loginUrl%s&theme=&bizDeviceType=&_hasLogo=false"
                 "&_qrsize=240&_dc=%lld", query, (long long)time(NULL) * 1000) < 0) goto done;
    qr = get_json(url, NULL, 12000);
    const char *link = STR(qr, "loginUrl"), *lp = STR(qr, "lp");
    if (!login_result(qr) || !link || !link[0] || !mi_account_url(lp) ||
        canceled() || !show_qr(link)) goto done;
    poll = get_json(lp, NULL, 120000);
    const char *callback = STR(poll, "location");
    const char *cuser = STR(poll, "cUserId"), *security = STR(poll, "ssecurity");
    if (canceled() || !login_result(poll) || !mi_account_url(callback) || !safe_field(cuser, sizeof(pending.cuser)) ||
        !safe_field(security, sizeof(pending.security))) goto done;
    strcpy(pending.cuser, cuser);
    strcpy(pending.security, security);
    ack = request(callback, NULL, NULL, &pending, 12000);
    if (!ack || !valid(&pending) || canceled()) goto done;
    auth = pending;
    ok = true;
done:
    if (!ok && !issue[0]) strcpy(issue, "扫码未完成或已过期，请重试");
    mbedtls_platform_zeroize(&pending, sizeof(pending));
    wipe_free(url);
    wipe_free(ack);
    cJSON_Delete(service);
    cJSON_Delete(qr);
    cJSON_Delete(poll);
    return ok;
}

cJSON *cloud_post(const char *uri, const char *payload)
{
    issue[0] = 0;
    if (!cloud_ready() || !payload || uri[0] != '/') return NULL;
    char url[256];
    if (snprintf(url, sizeof(url), MI_API "%s", uri) >= sizeof(url)) return NULL;
    uint8_t nonce[12], key[32];
    esp_fill_random(nonce, 8);
    uint32_t minutes = time(NULL) / 60;
    for (int i = 0; i < 4; i++) nonce[8+i] = minutes >> (24 - 8*i);
    char *form = mi_form(uri, payload, auth.security, nonce, key);
    char *cookie = NULL, *body = NULL;
    if (form && asprintf(&cookie,
        "cUserId=%s; yetAnotherServiceToken=%s; serviceToken=%s; timezone_id=Asia/Shanghai; "
        "timezone=GMT+08:00; is_daylight=0; dst_offset=0; channel=MI_APP_STORE; countryCode=CN; "
        "PassportDeviceId=%s; locale=zh_CN", auth.cuser, auth.service, auth.service, auth.device) > 0) {
        body = request(url, cookie, form, NULL, 15000);
    }
    cJSON *root = mi_decode(body, key);
    mbedtls_platform_zeroize(key, sizeof(key));
    wipe_free(form);
    wipe_free(cookie);
    wipe_free(body);
    cJSON *code = FIELD(root, "code"), *result = NULL;
    if (cJSON_IsNumber(code) && code->valuedouble != 0)
        snprintf(issue, sizeof(issue), "米家云错误 %d", code->valueint);
    else if (cJSON_IsObject(root) && (!code || cJSON_IsNumber(code)))
        result = cJSON_DetachItemFromObjectCaseSensitive(root, "result");
    cJSON_Delete(root);
    return result;
}

cJSON *cloud_spec(const char *urn)
{
    if (!mi_spec_urn(urn)) {
        strcpy(issue, "该设备没有可用的 MIoT 规格");
        return NULL;
    }
    char url[280];
    snprintf(url, sizeof(url), SPEC_API "%s", urn);
    cJSON *obj = get_json(url, NULL, 15000);
    const char *type = STR(obj, "type");
    if (!type || strcmp(type, urn)) {
        cJSON_Delete(obj);
        return NULL;
    }
    return obj;
}
