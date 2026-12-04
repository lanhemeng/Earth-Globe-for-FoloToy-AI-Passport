// Wi-Fi 顶部指示器的纯逻辑：状态归类、文案配色与重连退避。
// 不依赖 ESP-IDF / LVGL，便于主机测试。
#pragma once

#include <stdbool.h>
#include <stdint.h>

// 连续失败达到该次数后显示“不可用”，但后台仍按退避继续重试。
#define WIFI_LINK_FAILED_ATTEMPTS 3

typedef enum {
    WIFI_LINK_OFF = 0,     // 未保存网络或射频关闭
    WIFI_LINK_CONNECTING,  // 正在连接 / 重连
    WIFI_LINK_ONLINE,      // 已获得 IP
    WIFI_LINK_HOTSPOT,     // 配网热点模式，尚无可用凭据
    WIFI_LINK_FAILED,      // 连续失败，继续后台重试
} wifi_link_t;

typedef struct {
    const char *text;
    uint32_t color;  // 0xRRGGBB
} wifi_link_style_t;

// has_credentials：是否保存过 Wi-Fi；got_ip：STA 是否已获得 IP；
// portal_active：配网热点是否开启；failures：连续连接失败次数。
wifi_link_t wifi_link_classify(bool has_credentials, bool got_ip, bool portal_active,
                              uint8_t failures);

wifi_link_style_t wifi_link_style(wifi_link_t link);

// 第 attempt 次（从 0 开始）重连前的等待时间，单位毫秒。
uint32_t wifi_link_backoff_ms(uint8_t attempt, bool portal_active);
