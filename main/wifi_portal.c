#include "wifi_portal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "wifi_portal";

#define AP_PASSWORD "earth1234"
#define AP_CHANNEL 6
#define AP_MAX_CONN 2

static wifi_portal_state_t s_state = WIFI_PORTAL_STATE_IDLE;
static char s_status[80] = "Idle";
static char s_ap_ssid[32] = "EarthGlobe";
static bool s_started;
static bool s_sntp_started;
static bool s_sta_configured;
static esp_netif_t *s_ap_netif;
static esp_netif_t *s_sta_netif;
static httpd_handle_t s_httpd;
static esp_event_handler_instance_t s_wifi_instance;
static esp_event_handler_instance_t s_ip_instance;

static void set_status(const char *text)
{
    snprintf(s_status, sizeof(s_status), "%s", text);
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

static void apply_sta_credentials(const char *ssid, const char *password)
{
    wifi_config_t sta = { 0 };
    size_t ssid_len = strlen(ssid);
    if (ssid_len > sizeof(sta.sta.ssid) - 1) ssid_len = sizeof(sta.sta.ssid) - 1;
    memcpy(sta.sta.ssid, ssid, ssid_len);
    sta.sta.ssid[ssid_len] = '\0';

    size_t pass_len = strlen(password);
    if (pass_len > sizeof(sta.sta.password) - 1) pass_len = sizeof(sta.sta.password) - 1;
    memcpy(sta.sta.password, password, pass_len);
    sta.sta.password[pass_len] = '\0';
    sta.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    esp_wifi_set_config(WIFI_IF_STA, &sta);
    s_sta_configured = true;
    s_state = WIFI_PORTAL_STATE_CONNECTING;
    set_status("Saved, connecting...");
    esp_wifi_connect();
}

static esp_err_t root_get_handler(httpd_req_t *req)
{
    char page[1400];
    const int len = snprintf(
        page, sizeof(page),
        "<!doctype html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Earth Globe Wi-Fi</title>"
        "<style>body{font-family:sans-serif;margin:2em;background:#0b1020;color:#e8eefc}"
        "input{width:100%%;padding:.6em;margin:.4em 0 1em;border-radius:8px;border:1px solid #445}"
        ".b{background:#2f6df6;color:#fff;border:0;padding:.8em 1.2em;border-radius:8px}"
        "label{font-size:.9em;color:#9fb0d0}</style></head><body>"
        "<h2>Earth Globe</h2><p>%s</p>"
        "<form method='post' action='/save'>"
        "<label>Wi-Fi 名称（SSID）</label><input name='ssid' maxlength='32' required>"
        "<label>密码</label><input name='pass' type='password' maxlength='64'>"
        "<button class='b' type='submit'>保存并连接</button></form>"
        "<p style='font-size:.8em;color:#7f8fae'>AP: EarthGlobe / 密码 earth1234<br>"
        "保存后设备会立即尝试连接。</p></body></html>",
        s_status);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, page, len);
}

static esp_err_t save_post_handler(httpd_req_t *req)
{
    char body[256];
    const size_t want = req->content_len < sizeof(body) - 1 ? req->content_len : sizeof(body) - 1;
    const int received = httpd_req_recv(req, body, want);
    if (received <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "empty body");
        return ESP_FAIL;
    }
    body[received] = '\0';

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

    apply_sta_credentials(ssid, password);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr(req,
                       "<html><body style='font-family:sans-serif'>"
                       "<h3>已保存，正在连接 Wi-Fi…</h3>"
                       "<p>可以断开热点，回到设备查看校时状态。</p></body></html>");
    ESP_LOGI(TAG, "Wi-Fi credentials saved, connecting");
    return ESP_OK;
}

static esp_err_t start_httpd(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 4;
    config.stack_size = 4096;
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
    httpd_register_uri_handler(s_httpd, &root);
    httpd_register_uri_handler(s_httpd, &save);
    return ESP_OK;
}

static void start_sntp(void)
{
    if (s_sntp_started) return;
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();
    s_sntp_started = true;
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)data;
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_AP_START) {
            if (s_state == WIFI_PORTAL_STATE_IDLE) s_state = WIFI_PORTAL_STATE_AP;
            set_status("Hotspot active");
        } else if (id == WIFI_EVENT_STA_START) {
            if (s_sta_configured) {
                s_state = WIFI_PORTAL_STATE_CONNECTING;
                set_status("Connecting...");
                esp_wifi_connect();
            }
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            if (s_sta_configured) {
                s_state = WIFI_PORTAL_STATE_CONNECTING;
                set_status("Connect failed, retrying...");
                esp_wifi_connect();
            }
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        s_state = WIFI_PORTAL_STATE_CONNECTED;
        set_status("Connected, syncing time...");
        start_sntp();
    }
}

esp_err_t wifi_portal_start(void)
{
    if (s_started) return ESP_OK;

    uint8_t mac[6] = { 0 };
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    snprintf(s_ap_ssid, sizeof(s_ap_ssid), "EarthGlobe-%02X%02X", mac[4], mac[5]);

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    s_ap_netif = esp_netif_create_default_wifi_ap();
    s_sta_netif = esp_netif_create_default_wifi_sta();
    if (s_ap_netif == NULL || s_sta_netif == NULL) return ESP_FAIL;

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&init);
    if (err != ESP_OK) return err;

    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, NULL,
                                        &s_wifi_instance);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, NULL,
                                        &s_ip_instance);

    wifi_config_t ap = { 0 };
    snprintf((char *)ap.ap.ssid, sizeof(ap.ap.ssid), "%s", s_ap_ssid);
    ap.ap.ssid_len = (uint8_t)strlen((char *)ap.ap.ssid);
    snprintf((char *)ap.ap.password, sizeof(ap.ap.password), "%s", AP_PASSWORD);
    ap.ap.channel = AP_CHANNEL;
    ap.ap.max_connection = AP_MAX_CONN;
    ap.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap.ap.pmf_cfg.required = false;

    app_settings_t settings;
    app_settings_load(&settings);
    s_sta_configured = settings.wifi_ssid[0] != '\0';

    wifi_config_t sta = { 0 };
    if (s_sta_configured) {
        size_t ssid_len = strlen(settings.wifi_ssid);
        if (ssid_len > sizeof(sta.sta.ssid) - 1) ssid_len = sizeof(sta.sta.ssid) - 1;
        memcpy(sta.sta.ssid, settings.wifi_ssid, ssid_len);
        sta.sta.ssid[ssid_len] = '\0';

        size_t pass_len = strlen(settings.wifi_password);
        if (pass_len > sizeof(sta.sta.password) - 1) pass_len = sizeof(sta.sta.password) - 1;
        memcpy(sta.sta.password, settings.wifi_password, pass_len);
        sta.sta.password[pass_len] = '\0';
        sta.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    }

    err = esp_wifi_set_mode(WIFI_MODE_APSTA);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &ap);
    if (err == ESP_OK && s_sta_configured) err = esp_wifi_set_config(WIFI_IF_STA, &sta);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi start failed: %s", esp_err_to_name(err));
        esp_wifi_deinit();
        return err;
    }

    s_started = true;
    s_state = WIFI_PORTAL_STATE_AP;
    set_status("Hotspot active");
    if (start_httpd() != ESP_OK) {
        ESP_LOGW(TAG, "HTTP portal start failed");
        set_status("Portal failed");
    }
    return ESP_OK;
}

void wifi_portal_stop(void)
{
    if (!s_started) return;
    if (s_httpd != NULL) {
        httpd_stop(s_httpd);
        s_httpd = NULL;
    }
    esp_wifi_stop();
    esp_event_handler_instance_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, s_wifi_instance);
    esp_event_handler_instance_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, s_ip_instance);
    s_wifi_instance = NULL;
    s_ip_instance = NULL;
    esp_wifi_deinit();
    if (s_ap_netif != NULL) {
        esp_netif_destroy(s_ap_netif);
        s_ap_netif = NULL;
    }
    if (s_sta_netif != NULL) {
        esp_netif_destroy(s_sta_netif);
        s_sta_netif = NULL;
    }
    if (s_sntp_started) {
        esp_sntp_stop();
        s_sntp_started = false;
    }
    s_started = false;
    s_sta_configured = false;
    s_state = WIFI_PORTAL_STATE_IDLE;
    set_status("Stopped");
}

wifi_portal_state_t wifi_portal_state(void)
{
    if (s_started && app_time_synced()) return WIFI_PORTAL_STATE_SYNCED;
    return s_state;
}

const char *wifi_portal_status_text(void)
{
    return s_status;
}

const char *wifi_portal_ap_ssid(void)
{
    return s_ap_ssid;
}

const char *wifi_portal_ap_password(void)
{
    return AP_PASSWORD;
}

bool wifi_portal_connected(void)
{
    return s_state == WIFI_PORTAL_STATE_CONNECTED || s_state == WIFI_PORTAL_STATE_SYNCED;
}
