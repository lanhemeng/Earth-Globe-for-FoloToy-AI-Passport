// Wi-Fi 配网、凭据保存、开机自动连接与 SNTP 校时。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    WIFI_PORTAL_STATE_IDLE = 0,
    WIFI_PORTAL_STATE_AP,
    WIFI_PORTAL_STATE_CONNECTING,
    WIFI_PORTAL_STATE_CONNECTED,
    WIFI_PORTAL_STATE_SYNCED,
    WIFI_PORTAL_STATE_ERROR,
} wifi_portal_state_t;

// 开机调用：已保存凭据时在后台以 STA 模式自动连接；无凭据时不启动射频。
esp_err_t wifi_portal_autoconnect_start(void);

// 启动 SoftAP + 配网页面，并继续（或开始）使用已保存凭据连接。可重复调用。
esp_err_t wifi_portal_start(void);

// 关闭配网热点与网页；有凭据时保持/恢复后台 STA 连接。
void wifi_portal_stop(void);

wifi_portal_state_t wifi_portal_state(void);
const char *wifi_portal_status_text(void);
const char *wifi_portal_ap_ssid(void);
const char *wifi_portal_ap_password(void);
const char *wifi_portal_saved_ssid(void);

// 当前 STA 是否已获得 IP。
bool wifi_portal_connected(void);
// 是否保存过 Wi-Fi 凭据。
bool wifi_portal_has_credentials(void);
// 配网热点/网页是否正在运行。
bool wifi_portal_portal_active(void);
// 连续连接失败次数。
uint8_t wifi_portal_failures(void);
