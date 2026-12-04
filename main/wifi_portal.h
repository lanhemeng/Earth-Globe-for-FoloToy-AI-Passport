// Wi-Fi 配网与 SNTP 校时。
#pragma once

#include <stdbool.h>

#include "esp_err.h"

typedef enum {
    WIFI_PORTAL_STATE_IDLE = 0,
    WIFI_PORTAL_STATE_AP,
    WIFI_PORTAL_STATE_CONNECTING,
    WIFI_PORTAL_STATE_CONNECTED,
    WIFI_PORTAL_STATE_SYNCED,
    WIFI_PORTAL_STATE_ERROR,
} wifi_portal_state_t;

// 启动 SoftAP + 可选 STA 连接 + 配网页面。可重复调用。
esp_err_t wifi_portal_start(void);

// 停止配网与 Wi-Fi。启动 SNTP 后退出也不会清除已同步的系统时间。
void wifi_portal_stop(void);

wifi_portal_state_t wifi_portal_state(void);
const char *wifi_portal_status_text(void);
const char *wifi_portal_ap_ssid(void);
const char *wifi_portal_ap_password(void);

// 当前 STA 是否已获得 IP。
bool wifi_portal_connected(void);
