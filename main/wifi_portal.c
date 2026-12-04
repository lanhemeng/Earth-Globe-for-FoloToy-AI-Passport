#include "wifi_portal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "app_settings.h"
#include "app_time.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "wifi_status.h"

static const char *TAG = "wifi_portal";

#define AP_PASSWORD "earth1234"
#define AP_CHANNEL 6
#define AP_MAX_CONN 2
#define SNTP_SERVER "pool.ntp.org"

static wifi_config_t s_sta_cfg;
static char s_saved_ssid[sizeof(s_sta_cfg.sta.ssid) + 1];
static char s_ap_ssid[sizeof(s_sta_cfg.sta.ssid)] = "EarthGlobe";
static volatile wifi_portal_state_t s_state = WIFI_PORTAL_STATE_IDLE;
static volatile bool s_inited;
static volatile bool s_started;
static volatile bool s_portal;
static volatile bool s_got_ip;
static volatile bool s_creds;
static volatile bool s_busy;
static volatile bool s_sntp_started;
static volatile uint8_t s_failures;
static esp_netif_t *s_ap_netif;
static esp_netif_t *s_sta_netif;
static httpd_handle_t s_httpd;
static esp_event_handler_instance_t s_wifi_instance;
static esp_event_handler_instance_t s_ip_instance;
static esp_timer_handle_t s_retry_timer;

static void set_state(wifi_portal_state_t state)
{
    s_state = state;
}

static void copy_credentials(const char *ssid, const char *password)
{
    memset(&s_sta_cfg, 0, sizeof(s_sta_cfg));

    size_t ssid_len = strlen(ssid);
    if (ssid_len > sizeof(s_sta_cfg.sta.ssid)) ssid_len = sizeof(s_sta_cfg.sta.ssid);
    memcpy(s_sta_cfg.sta.ssid, ssid, ssid_len);

    size_t pass_len = strlen(password);
    if (pass_len > sizeof(s_sta_cfg.sta.password)) pass_len = sizeof(s_sta_cfg.sta.password);
    memcpy(s_sta_cfg.sta.password, password, pass_len);

    s_sta_cfg.sta.threshold.authmode = pass_len == 0 ? WIFI_AUTH_OPEN : WIFI_AUTH_WPA2_PSK;
    s_sta_cfg.sta.pmf_cfg.capable = true;
    s_sta_cfg.sta.pmf_cfg.required = false;

    snprintf(s_saved_ssid, sizeof(s_saved_ssid), "%.*s", (int)ssid_len, ssid);
    s_creds = true;
    s_failures = 0;
}

// 从 NVS 载入已保存凭据；只在启动/进入配网时调用，避免在 UI 循环中读 NVS。
static void refresh_credentials(void)
{
    app_settings_t settings;
    memset(&s_sta_cfg, 0, sizeof(s_sta_cfg));
    s_saved_ssid[0] = '\0';
    s_creds = false;
    if (app_settings_load(&settings) != ESP_OK || settings.wifi_ssid[0] == '\0') return;
    copy_credentials(settings.wifi_ssid, settings.wifi_password);
}

static void sntp_sync_cb(struct timeval *tv)
{
    (void)tv;
    ESP_LOGI(TAG, "SNTP time synced");
}

static void start_sntp(void)
{
    if (s_sntp_started) return;
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, SNTP_SERVER);
    esp_sntp_set_time_sync_notification_cb(sntp_sync_cb);
    esp_sntp_init();
    s_sntp_started = true;
}

static void retry_timer_cb(void *arg)
{
    (void)arg;
    if (!s_started || !s_creds || s_got_ip) return;
    const esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK && err != ESP_ERR_WIFI_CONN) {
        ESP_LOGW(TAG, "Reconnect attempt failed: %s", esp_err_to_name(err));
    }
}

static void schedule_retry(void)
{
    if (s_retry_timer == NULL) return;
    esp_timer_stop(s_retry_timer);
    const uint32_t delay_ms = wifi_link_backoff_ms(s_failures, s_portal);
    if (s_failures < UINT8_MAX) s_failures++;
    set_state(s_failures >= WIFI_LINK_FAILED_ATTEMPTS ? WIFI_PORTAL_STATE_ERROR
                                                     : WIFI_PORTAL_STATE_CONNECTING);
    esp_timer_start_once(s_retry_timer, (uint64_t)delay_ms * 1000ULL);
    ESP_LOGI(TAG, "Reconnect in %u ms (failure %u)", (unsigned)delay_ms, (unsigned)s_failures);
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT) {
        switch (id) {
        case WIFI_EVENT_AP_START:
            if (!s_got_ip && !s_creds) set_state(WIFI_PORTAL_STATE_AP);
            break;
        case WIFI_EVENT_STA_START:
            if (s_creds) {
                set_state(WIFI_PORTAL_STATE_CONNECTING);
                esp_wifi_connect();
            }
            break;
        case WIFI_EVENT_STA_DISCONNECTED:
            if (s_busy || !s_creds) break;
            if (s_got_ip) {
                s_got_ip = false;
                s_failures = 0;
            }
            schedule_retry();
            break;
        default:
            break;
        }
        return;
    }

    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_got_ip = true;
        s_failures = 0;
        if (s_retry_timer != NULL) esp_timer_stop(s_retry_timer);
        set_state(WIFI_PORTAL_STATE_CONNECTED);
        ESP_LOGI(TAG, "Connected to %s", s_saved_ssid);
        start_sntp();
    }
}

static void stop_radio(void)
{
    if (!s_started) return;
    if (s_retry_timer != NULL) esp_timer_stop(s_retry_timer);
    s_busy = true;
    esp_wifi_stop();
    s_busy = false;
    s_started = false;
    s_got_ip = false;
}

static void deinit_stack(void)
{
    stop_radio();
    if (s_retry_timer != NULL) {
        esp_timer_delete(s_retry_timer);
        s_retry_timer = NULL;
    }
    if (s_wifi_instance != NULL) {
        esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, s_wifi_instance);
        s_wifi_instance = NULL;
    }
    if (s_ip_instance != NULL) {
        esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, s_ip_instance);
        s_ip_instance = NULL;
    }
    if (s_inited) {
        esp_wifi_deinit();
        s_inited = false;
    }
    if (s_ap_netif != NULL) {
        esp_netif_destroy(s_ap_netif);
        s_ap_netif = NULL;
    }
    if (s_sta_netif != NULL) {
        esp_netif_destroy(s_sta_netif);
        s_sta_netif = NULL;
    }
}

static esp_err_t init_stack(void)
{
    if (s_inited) return ESP_OK;

    uint8_t mac[6] = { 0 };
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "EarthGlobe-%02X%02X", mac[4], mac[5]);

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    s_ap_netif = esp_netif_create_default_wifi_ap();
    s_sta_netif = esp_netif_create_default_wifi_sta();
    if (s_ap_netif == NULL || s_sta_netif == NULL) {
        deinit_stack();
        return ESP_FAIL;
    }

    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&config);
    if (err != ESP_OK) {
        deinit_stack();
        return err;
    }
    s_inited = true;

    // 凭据由应用自己写入 NVS，驱动侧不需要再持久化一份。
    esp_wifi_set_storage(WIFI_STORAGE_RAM);

    err = esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler,
                                              NULL, &s_wifi_instance);
    if (err == ESP_OK) {
        err = esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                  wifi_event_handler, NULL, &s_ip_instance);
    }
    if (err != ESP_OK) {
        deinit_stack();
        return err;
    }

    const esp_timer_create_args_t timer_args = {
        .callback = retry_timer_cb,
        .name = "wifi_retry",
    };
    err = esp_timer_create(&timer_args, &s_retry_timer);
    if (err != ESP_OK) {
        deinit_stack();
        return err;
    }
    return ESP_OK;
}

// 以指定模式（重）启动射频；STA 模式依赖 refresh_credentials() 已载入凭据。
static esp_err_t engine_apply(wifi_mode_t mode)
{
    esp_err_t err = init_stack();
    if (err != ESP_OK) return err;

    s_busy = true;
    if (s_retry_timer != NULL) esp_timer_stop(s_retry_timer);
    if (s_started) {
        esp_wifi_stop();
        s_started = false;
    }
    s_got_ip = false;

    wifi_config_t ap = { 0 };
    if (mode == WIFI_MODE_APSTA) {
        snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "%s", s_ap_ssid);
        ap.ap.ssid_len = (uint8_t)strlen((char *)ap.ap.ssid);
        snprintf((char *)ap.ap.password, sizeof(ap.ap.password), "%s", AP_PASSWORD);
        ap.ap.channel = AP_CHANNEL;
        ap.ap.max_connection = AP_MAX_CONN;
        ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
        ap.ap.pmf_cfg.required = false;
    }

    err = esp_wifi_set_mode(mode);
    if (err == ESP_OK && mode == WIFI_MODE_APSTA) err = esp_wifi_set_config(WIFI_IF_AP, &ap);
    if (err == ESP_OK && s_creds) err = esp_wifi_set_config(WIFI_IF_STA, &s_sta_cfg);
    if (err == ESP_OK) err = esp_wifi_start();
    s_busy = false;

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi start failed: %s", esp_err_to_name(err));
        // 状态栏据此显示为“不可用”，而不是一直停留在“连接中”。
        s_failures = WIFI_LINK_FAILED_ATTEMPTS;
        set_state(WIFI_PORTAL_STATE_ERROR);
        return err;
    }
    s_started = true;

    if (s_creds) {
        // 连接由 WIFI_EVENT_STA_START 统一发起，这里只更新状态。
        set_state(WIFI_PORTAL_STATE_CONNECTING);
    } else {
        set_state(mode == WIFI_MODE_APSTA ? WIFI_PORTAL_STATE_AP : WIFI_PORTAL_STATE_IDLE);
    }
    return ESP_OK;
}

// 用最新保存的凭据重连。只做轻量的配置切换，不重启射频，
// 这样配网热点不会断开，也避免在 HTTP 任务里执行重量级 Wi-Fi 初始化。
static void apply_saved_credentials(void)
{
    if (!s_started) return;

    if (s_retry_timer != NULL) esp_timer_stop(s_retry_timer);
    s_got_ip = false;
    s_failures = 0;
    set_state(WIFI_PORTAL_STATE_CONNECTING);

    s_busy = true;
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &s_sta_cfg);
    if (err == ESP_OK) {
        (void)esp_wifi_disconnect();
        err = esp_wifi_connect();
        if (err == ESP_ERR_WIFI_CONN) err = ESP_OK;
    }
    s_busy = false;

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Connect with saved credentials failed: %s", esp_err_to_name(err));
        set_state(WIFI_PORTAL_STATE_ERROR);
    }
}

static void url_decode(char *dst, size_t dst_size, const char *src)
{
    size_t di = 0;
    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_size; ++si) {
        if (src[si] == '+') {
            dst[di++] = ' ';
        } else if (src[si] == '%' && isxdigit((unsigned char)src[si + 1]) &&
                   isxdigit((unsigned char)src[si + 2])) {
            char hex[3] = { src[si + 1], src[si + 2], '\0' };
            dst[di++] = (char)strtol(hex, NULL, 16);
            si += 2;
        } else {
            dst[di++] = src[si];
        }
    }
    dst[di] = '\0';
}

static bool form_value(const char *body, const char *key, char *out, size_t out_size)
{
    const size_t key_len = strlen(key);
    const char *p = body;
    while (p != NULL && *p != '\0') {
        const char *end = strchr(p, '&');
        const size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len > key_len && strncmp(p, key, key_len) == 0 && p[key_len] == '=') {
            char raw[128];
            const size_t value_len = len - key_len - 1;
            if (value_len >= sizeof(raw)) return false;
            memcpy(raw, p + key_len + 1, value_len);
            raw[value_len] = '\0';
            url_decode(out, out_size, raw);
            return true;
        }
        p = end ? end + 1 : NULL;
    }
    return false;
}

static void html_escape(char *dst, size_t dst_size, const char *src)
{
    size_t di = 0;
    for (size_t si = 0; src[si] != '\0' && di + 1 < dst_size; ++si) {
        const char *replacement = NULL;
        switch (src[si]) {
        case '&': replacement = "&amp;"; break;
        case '<': replacement = "&lt;"; break;
        case '>': replacement = "&gt;"; break;
        case '"': replacement = "&quot;"; break;
        case '\'': replacement = "&#39;"; break;
        default: break;
        }
        if (replacement != NULL) {
            const size_t need = strlen(replacement);
            if (di + need >= dst_size) break;
            memcpy(dst + di, replacement, need);
            di += need;
        } else {
            dst[di++] = src[si];
        }
    }
    dst[di] = '\0';
}

static esp_err_t root_get_handler(httpd_req_t *req)
{
    char saved[96];
    if (s_creds) {
        html_escape(saved, sizeof(saved), s_saved_ssid);
    } else {
        snprintf(saved, sizeof(saved), "(none)");
    }

    char page[1800];
    const int len = snprintf(
        page, sizeof(page),
        "<!doctype html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Earth Globe Wi-Fi</title>"
        "<style>body{font-family:sans-serif;margin:2em;background:#0b1020;color:#e8eefc}"
        "input{width:100%%;padding:.6em;margin:.4em 0 1em;border-radius:8px;border:1px solid #445}"
        ".b{background:#2f6df6;color:#fff;border:0;padding:.8em 1.2em;border-radius:8px}"
        ".b2{background:#3a2030;color:#ffb3c1;border:1px solid #6b3247;padding:.6em 1em;"
        "border-radius:8px}"
        "label{font-size:.9em;color:#9fb0d0}</style></head><body>"
        "<h2>Earth Globe</h2>"
        "<p>状态：%s<br>已保存网络：%s</p>"
        "<form method='post' action='/save'>"
        "<label>Wi-Fi 名称（SSID）</label><input name='ssid' maxlength='32' required>"
        "<label>密码（开放网络留空）</label>"
        "<input name='pass' type='password' maxlength='64'>"
        "<button class='b' type='submit'>保存并连接</button></form>"
        "<form method='post' action='/forget' style='margin-top:1.6em'>"
        "<button class='b2' type='submit'>清除已保存的 Wi-Fi</button></form>"
        "<p style='font-size:.8em;color:#7f8fae'>热点：%s / 密码 %s<br>"
        "保存后设备会立即连接，并记住网络供下次开机自动连接。</p></body></html>",
        wifi_portal_status_text(), saved, s_ap_ssid, AP_PASSWORD);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    if (len <= 0) return httpd_resp_send_500(req);
    const size_t send_len = (size_t)len < sizeof(page) ? (size_t)len : sizeof(page) - 1;
    return httpd_resp_send(req, page, send_len);
}

// 读取完整表单体（可能被 TCP 分片）。
static int read_body(httpd_req_t *req, char *body, size_t body_size)
{
    if (req->content_len >= body_size) return -1;
    size_t received = 0;
    while (received < req->content_len) {
        const int ret = httpd_req_recv(req, body + received, req->content_len - received);
        if (ret == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (ret <= 0) return -1;
        received += (size_t)ret;
    }
    body[received] = '\0';
    return (int)received;
}

static void save_page(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req,
                       "<html><body style='font-family:sans-serif;background:#0b1020;"
                       "color:#e8eefc;margin:2em'>"
                       "<h3>已保存，正在连接 Wi-Fi…</h3>"
                       "<p>可以断开热点，回到设备查看顶部连接状态。</p>"
                       "</body></html>");
}

static esp_err_t save_post_handler(httpd_req_t *req)
{
    char body[256];
    if (read_body(req, body, sizeof(body)) <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "empty body");
        return ESP_FAIL;
    }

    char ssid[33] = { 0 };
    char password[65] = { 0 };
    if (!form_value(body, "ssid", ssid, sizeof(ssid)) || ssid[0] == '\0') {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing ssid");
        return ESP_FAIL;
    }
    (void)form_value(body, "pass", password, sizeof(password));

    if (app_settings_save_wifi(ssid, password) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "nvs write failed");
        return ESP_FAIL;
    }

    copy_credentials(ssid, password);
    save_page(req);
    ESP_LOGI(TAG, "Wi-Fi credentials saved, connecting");
    apply_saved_credentials();
    return ESP_OK;
}

static esp_err_t forget_post_handler(httpd_req_t *req)
{
    (void)app_settings_clear_wifi();

    memset(&s_sta_cfg, 0, sizeof(s_sta_cfg));
    s_saved_ssid[0] = '\0';
    s_creds = false;
    s_failures = 0;
    if (s_retry_timer != NULL) esp_timer_stop(s_retry_timer);
    if (s_started) {
        s_busy = true;
        esp_wifi_disconnect();
        s_busy = false;
    }
    s_got_ip = false;
    set_state(s_portal ? WIFI_PORTAL_STATE_AP : WIFI_PORTAL_STATE_IDLE);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req,
                       "<html><body style='font-family:sans-serif;background:#0b1020;"
                       "color:#e8eefc;margin:2em'>"
                       "<h3>已清除保存的 Wi-Fi</h3>"
                       "<p>关闭热点后设备将不再自动连接。</p></body></html>");
    ESP_LOGI(TAG, "Saved Wi-Fi credentials cleared");
    return ESP_OK;
}

static esp_err_t start_httpd(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 4;
    config.lru_purge_enable = true;

    if (httpd_start(&s_httpd, &config) != ESP_OK) {
        s_httpd = NULL;
        return ESP_FAIL;
    }
    const httpd_uri_t root = {
        .uri = "/",
        .method = HTTP_GET,
        .handler = root_get_handler,
    };
    const httpd_uri_t save = {
        .uri = "/save",
        .method = HTTP_POST,
        .handler = save_post_handler,
    };
    const httpd_uri_t forget = {
        .uri = "/forget",
        .method = HTTP_POST,
        .handler = forget_post_handler,
    };
    httpd_register_uri_handler(s_httpd, &root);
    httpd_register_uri_handler(s_httpd, &save);
    httpd_register_uri_handler(s_httpd, &forget);
    return ESP_OK;
}

esp_err_t wifi_portal_autoconnect_start(void)
{
    refresh_credentials();
    if (!s_creds) {
        set_state(WIFI_PORTAL_STATE_IDLE);
        ESP_LOGI(TAG, "No saved Wi-Fi network, staying offline");
        return ESP_OK;
    }
    if (s_started && !s_portal) return ESP_OK;

    ESP_LOGI(TAG, "Auto-connecting to saved network");
    return engine_apply(WIFI_MODE_STA);
}

esp_err_t wifi_portal_start(void)
{
    if (s_portal) return ESP_OK;

    refresh_credentials();
    s_portal = true;
    const esp_err_t err = engine_apply(WIFI_MODE_APSTA);
    if (err != ESP_OK) {
        s_portal = false;
        return err;
    }
    if (start_httpd() != ESP_OK) {
        ESP_LOGW(TAG, "HTTP portal start failed");
    }
    return ESP_OK;
}

void wifi_portal_stop(void)
{
    if (s_httpd != NULL) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
    if (!s_portal) return;
    s_portal = false;

    if (!s_started) {
        set_state(WIFI_PORTAL_STATE_IDLE);
        return;
    }

    if (!s_creds) {
        // 没有可用凭据：关闭射频，避免空转占用内存。
        stop_radio();
        set_state(WIFI_PORTAL_STATE_IDLE);
        return;
    }

    // 回到仅 STA 模式，保持后台自动连接。
    if (engine_apply(WIFI_MODE_STA) != ESP_OK) {
        ESP_LOGE(TAG, "Return to station mode failed");
    }
}

wifi_portal_state_t wifi_portal_state(void)
{
    if (s_got_ip && app_time_synced()) return WIFI_PORTAL_STATE_SYNCED;
    return s_state;
}

const char *wifi_portal_status_text(void)
{
    switch (wifi_portal_state()) {
    case WIFI_PORTAL_STATE_CONNECTED:
        return "Connected";
    case WIFI_PORTAL_STATE_SYNCED:
        return "Connected, time synced";
    case WIFI_PORTAL_STATE_CONNECTING:
        return "Connecting...";
    case WIFI_PORTAL_STATE_AP:
        return "Hotspot active";
    case WIFI_PORTAL_STATE_ERROR:
        return "Wi-Fi unavailable, retrying";
    case WIFI_PORTAL_STATE_IDLE:
    default:
        return s_creds ? "Idle" : "No saved network";
    }
}

const char *wifi_portal_ap_ssid(void)
{
    return s_ap_ssid;
}

const char *wifi_portal_ap_password(void)
{
    return AP_PASSWORD;
}

const char *wifi_portal_saved_ssid(void)
{
    return s_saved_ssid;
}

bool wifi_portal_connected(void)
{
    return s_got_ip;
}

bool wifi_portal_has_credentials(void)
{
    return s_creds;
}

bool wifi_portal_portal_active(void)
{
    return s_portal;
}

uint8_t wifi_portal_failures(void)
{
    return s_failures;
}
