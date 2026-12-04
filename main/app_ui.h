// 应用页面：地球主界面、菜单、Wi-Fi 配网、关于。
#pragma once

#include "bsp_button.h"
#include "esp_err.h"

// 初始化设置、纹理数据与 LVGL 主界面。必须在 LVGL 初始化后调用。
esp_err_t app_ui_init(void);

// 处理按键事件。内部会获取 LVGL 锁；调用者不得已持有 LVGL 锁。
void app_ui_handle_key(bsp_btn_t btn, bsp_btn_ev_t event);
