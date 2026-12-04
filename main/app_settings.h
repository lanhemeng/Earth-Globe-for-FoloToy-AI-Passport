// 应用设置（NVS）。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef struct {
    bool show_night;
    uint8_t body;
    uint8_t brightness;
    uint8_t rotate;  // 自动旋转档位：0=停止，1..4 = 1x/2x/4x/8x
    char wifi_ssid[33];
    char wifi_password[65];
} app_settings_t;

void app_settings_defaults(app_settings_t *settings);

// 读取设置；缺少的键使用默认值。
esp_err_t app_settings_load(app_settings_t *settings);

// 保存全部设置。
esp_err_t app_settings_save(const app_settings_t *settings);

// 单独保存 Wi-Fi 凭据（配网页面使用）。
esp_err_t app_settings_save_wifi(const char *ssid, const char *password);

// 清除已保存的 Wi-Fi 凭据。
esp_err_t app_settings_clear_wifi(void);
