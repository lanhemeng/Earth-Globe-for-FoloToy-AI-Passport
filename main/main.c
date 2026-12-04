// FoloToy AI Passport：地球昼夜显示应用。
// 三键操作：UP/DOWN 旋转地球，OK 打开菜单，OK 长按切换夜面显示。
#include "app_ui.h"
#include "bsp_battery.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_i2c.h"
#include "bsp_pins.h"
#include "esp_err.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "wifi_portal.h"

static const char *TAG = "app";

typedef struct {
    bsp_btn_t btn;
    bsp_btn_ev_t event;
} input_event_t;

static QueueHandle_t s_input_queue;

// 按键回调运行在共享 esp_timer 任务；只入队，不做其他工作。
static void on_key(bsp_btn_t btn, bsp_btn_ev_t event, void *user)
{
    (void)user;
    if (s_input_queue == NULL) return;
    const input_event_t input = { .btn = btn, .event = event };
    (void)xQueueSend(s_input_queue, &input, 0);
}

static void input_task(void *arg)
{
    (void)arg;
    input_event_t input;
    for (;;) {
        if (xQueueReceive(s_input_queue, &input, portMAX_DELAY) == pdTRUE) {
            app_ui_handle_key(input.btn, input.event);
        }
    }
}

static void nvs_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS needs erase: %s", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Earth Globe for FoloToy AI Passport starting");

    nvs_init();

    bsp_i2c_init();
    bsp_i2c_scan();

    if (bsp_display_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE(TAG, "Display/LVGL init failed, check SPI wiring (MOSI=%d SCLK=%d CS=%d DC=%d BL=%d)",
                 BSP_LCD_MOSI, BSP_LCD_SCLK, BSP_LCD_CS, BSP_LCD_DC, BSP_LCD_BL);
        return;
    }

    // 电池是可选项；缺失时 UI 显示 "--"。
    if (bsp_battery_init() != ESP_OK) {
        ESP_LOGW(TAG, "Battery gauge not initialized, battery display disabled");
    }

    s_input_queue = xQueueCreate(8, sizeof(input_event_t));
    if (s_input_queue == NULL) {
        ESP_LOGE(TAG, "Input queue create failed");
        return;
    }
    // 按键任务也会启动/停止 Wi-Fi 配网，栈需要容纳 Wi-Fi 驱动初始化调用。
    if (xTaskCreate(input_task, "app_input", 6144, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Input task create failed");
        return;
    }

    if (!bsp_lvgl_lock(1000)) {
        ESP_LOGE(TAG, "LVGL lock failed");
        return;
    }
    const esp_err_t ui_err = app_ui_init();
    bsp_lvgl_unlock();
    if (ui_err != ESP_OK) {
        ESP_LOGE(TAG, "UI init failed: %s", esp_err_to_name(ui_err));
        return;
    }

    const esp_err_t btn_err = bsp_button_init(on_key, NULL);
    if (btn_err != ESP_OK) {
        ESP_LOGE(TAG, "Button init failed: %s", esp_err_to_name(btn_err));
    }

    // 已保存过 Wi-Fi 时开机自动连接（无凭据则不启动射频）。
    const esp_err_t wifi_err = wifi_portal_autoconnect_start();
    if (wifi_err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi auto connect failed: %s", esp_err_to_name(wifi_err));
    }

    ESP_LOGI(TAG, "Ready");
}
