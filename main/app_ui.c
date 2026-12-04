#include "app_ui.h"

#include <stdio.h>
#include <string.h>

#include "app_settings.h"
#include "app_time.h"
#include "bsp_battery.h"
#include "bsp_display.h"
#include "earth_data.h"
#include "earth_view.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "wifi_portal.h"

static const char *TAG = "app_ui";

#define SCREEN_W 240
#define SCREEN_H 320
#define GLOBE_SIZE 240
#define GLOBE_Y 44

typedef enum {
    PAGE_EARTH = 0,
    PAGE_MENU,
    PAGE_WIFI,
    PAGE_ABOUT,
} page_t;

typedef enum {
    MENU_BODY = 0,
    MENU_NIGHT,
    MENU_WIFI,
    MENU_BRIGHT,
    MENU_ABOUT,
    MENU_COUNT,
} menu_item_t;

static earth_data_t s_data;
static app_settings_t s_settings;
static earth_view_t *s_view;
static lv_obj_t *s_screen;
static lv_obj_t *s_clock;
static lv_obj_t *s_date;
static lv_obj_t *s_battery;
static lv_obj_t *s_hint;
static lv_obj_t *s_menu_rows[MENU_COUNT];
static lv_obj_t *s_menu_labels[MENU_COUNT];
static lv_obj_t *s_wifi_label;
static lv_timer_t *s_tick;
static page_t s_page;
static int s_menu_index;
static int64_t s_last_render;
static bool s_dirty;
static bool s_wifi_pending_start;
static bool s_wifi_pending_stop;
static volatile int s_battery_cached = -1;

static const char *const MENU_TITLES[MENU_COUNT] = {
    "Body", "Night side", "Wi-Fi time sync", "Brightness", "About",
};

static const uint8_t BRIGHTNESS_STEPS[] = { 25, 50, 75, 100 };

static void show_earth(void);
static void show_menu(void);
static void show_wifi(void);
static void show_about(void);

static void delete_screen(void)
{
    if (s_view != NULL) {
        earth_view_destroy(s_view);
        s_view = NULL;
    }
    if (s_screen != NULL) {
        lv_obj_delete(s_screen);
        s_screen = NULL;
    }
    s_clock = NULL;
    s_date = NULL;
    s_battery = NULL;
    s_hint = NULL;
    s_wifi_label = NULL;
    for (int i = 0; i < MENU_COUNT; ++i) {
        s_menu_rows[i] = NULL;
        s_menu_labels[i] = NULL;
    }
}

static lv_obj_t *make_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_obj_set_style_text_font(label, font, 0);
    lv_obj_set_style_text_color(label, lv_color_hex(color), 0);
    return label;
}

static void render_now(void)
{
    if (!earth_data_ready(&s_data) || s_view == NULL) return;
    int64_t utc = 0;
    if (!app_time_now(&utc)) utc = app_time_utc();
    earth_view_render(s_view, utc);
    s_last_render = utc;
    s_dirty = false;
}

static void update_status_lines(void)
{
    char clock[16];
    char date[16];
    app_time_format_clock(clock, sizeof(clock));
    app_time_format_date(date, sizeof(date));
    if (s_clock != NULL) lv_label_set_text(s_clock, clock);
    if (s_date != NULL) lv_label_set_text(s_date, date);

    if (s_battery != NULL) {
        if (s_battery_cached >= 0) {
            lv_label_set_text_fmt(s_battery, "%d%%", s_battery_cached);
        } else {
            lv_label_set_text(s_battery, "--");
        }
    }
}

// I2C 读取可能阻塞，放到独立任务中，避免占用 LVGL 任务。
static void battery_task(void *arg)
{
    (void)arg;
    for (;;) {
        s_battery_cached = bsp_battery_soc();
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}

static void tick_cb(lv_timer_t *timer)
{
    (void)timer;
    if (s_page == PAGE_EARTH) {
        update_status_lines();
        int64_t utc = 0;
        if (app_time_now(&utc)) {
            if (s_dirty || utc - s_last_render >= 60) render_now();
        }
    } else if (s_page == PAGE_WIFI && s_wifi_label != NULL) {
        lv_label_set_text_fmt(s_wifi_label,
                              "AP: %s\nPASS: %s\nURL: http://192.168.4.1\n\n%s",
                              wifi_portal_ap_ssid(), wifi_portal_ap_password(),
                              wifi_portal_status_text());
    }
}

static void show_earth(void)
{
    delete_screen();
    s_page = PAGE_EARTH;
    s_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);

    s_clock = make_label(s_screen, &lv_font_montserrat_20, 0xE8F1FF);
    lv_obj_set_pos(s_clock, 8, 2);
    s_date = make_label(s_screen, &lv_font_montserrat_14, 0x7F93B5);
    lv_obj_set_pos(s_date, 8, 24);

    s_battery = make_label(s_screen, &lv_font_montserrat_14, 0x7FD1A8);
    lv_obj_align(s_battery, LV_ALIGN_TOP_RIGHT, -8, 8);

    if (earth_data_ready(&s_data)) {
        earth_view_config_t cfg = {
            .width = GLOBE_SIZE,
            .height = GLOBE_SIZE,
            .center_lat = 0.0f,
            .center_lon = 139.69f,
            .body = (earth_body_t)s_settings.body,
            .show_night = s_settings.show_night,
        };
        if (earth_view_create(s_screen, &s_data, &cfg, &s_view) == ESP_OK) {
            lv_obj_t *globe = earth_view_obj(s_view);
            const int gw = earth_view_width(s_view);
            const int gh = earth_view_height(s_view);
            const int gx = (SCREEN_W - gw) / 2;
            const int gy = (SCREEN_H - gh) / 2;
            lv_obj_set_pos(globe, gx, gy);
            ESP_LOGI(TAG, "Globe at (%d,%d), %dx%d", gx, gy, gw, gh);
            render_now();
        } else {
            ESP_LOGE(TAG, "Globe view create failed");
        }
    }

    s_hint = make_label(s_screen, &lv_font_montserrat_14, 0x6F86AA);
    if (s_view != NULL) {
        lv_label_set_text(s_hint, "UP/DOWN rotate   OK menu");
    } else if (earth_data_ready(&s_data)) {
        lv_label_set_text(s_hint, "Renderer out of memory");
        lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    } else {
        lv_label_set_text(s_hint, "No texture data\nRun tools/make_earth_data.py");
        lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_align(s_hint, LV_ALIGN_BOTTOM_MID, 0, -8);

    update_status_lines();
    lv_screen_load(s_screen);
}

static void refresh_menu(void)
{
    for (int i = 0; i < MENU_COUNT; ++i) {
        if (s_menu_rows[i] == NULL) continue;
        const bool selected = i == s_menu_index;
        lv_obj_set_style_bg_color(s_menu_rows[i],
                                  lv_color_hex(selected ? 0x1E4B8F : 0x121A26), 0);
        lv_obj_set_style_border_color(s_menu_rows[i],
                                      lv_color_hex(selected ? 0x4C8DFF : 0x233247), 0);
        lv_obj_set_style_text_color(s_menu_labels[i],
                                    lv_color_hex(selected ? 0xFFFFFF : 0xB8C8E0), 0);
    }

    char text[64];
    snprintf(text, sizeof(text), "Body  %s", earth_body_name_en((earth_body_t)s_settings.body));
    lv_label_set_text(s_menu_labels[MENU_BODY], text);
    snprintf(text, sizeof(text), "Night side  %s", s_settings.show_night ? "ON" : "OFF");
    lv_label_set_text(s_menu_labels[MENU_NIGHT], text);
    lv_label_set_text(s_menu_labels[MENU_WIFI], "Wi-Fi time sync");
    snprintf(text, sizeof(text), "Brightness  %u%%", (unsigned)s_settings.brightness);
    lv_label_set_text(s_menu_labels[MENU_BRIGHT], text);
    lv_label_set_text(s_menu_labels[MENU_ABOUT], "About");
}

static void show_menu(void)
{
    delete_screen();
    s_page = PAGE_MENU;
    s_menu_index = 0;

    s_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = make_label(s_screen, &lv_font_montserrat_20, 0xE8F1FF);
    lv_label_set_text(title, "EARTH");
    lv_obj_set_pos(title, 12, 10);

    lv_obj_t *sub = make_label(s_screen, &lv_font_montserrat_14, 0x6F86AA);
    lv_label_set_text(sub, "Globe settings");
    lv_obj_set_pos(sub, 12, 36);

    for (int i = 0; i < MENU_COUNT; ++i) {
        lv_obj_t *row = lv_obj_create(s_screen);
        lv_obj_set_size(row, SCREEN_W - 24, 38);
        lv_obj_set_pos(row, 12, 66 + i * 44);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(row, 8, 0);
        lv_obj_set_style_border_width(row, 1, 0);
        lv_obj_set_style_pad_all(row, 0, 0);
        s_menu_rows[i] = row;

        lv_obj_t *label = make_label(row, &lv_font_montserrat_14, 0xB8C8E0);
        lv_label_set_text(label, MENU_TITLES[i]);
        lv_obj_align(label, LV_ALIGN_LEFT_MID, 10, 0);
        s_menu_labels[i] = label;
    }

    lv_obj_t *hint = make_label(s_screen, &lv_font_montserrat_14, 0x6F86AA);
    lv_label_set_text(hint, "UP/DOWN select   OK change");
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -10);

    refresh_menu();
    lv_screen_load(s_screen);
}

static void show_wifi(void)
{
    delete_screen();
    s_page = PAGE_WIFI;
    s_wifi_pending_start = true;

    s_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = make_label(s_screen, &lv_font_montserrat_20, 0xE8F1FF);
    lv_label_set_text(title, "WI-FI");
    lv_obj_set_pos(title, 12, 10);

    s_wifi_label = make_label(s_screen, &lv_font_montserrat_14, 0xB8C8E0);
    lv_obj_set_pos(s_wifi_label, 12, 48);
    lv_label_set_text(s_wifi_label, "Starting hotspot...");

    lv_obj_t *hint = make_label(s_screen, &lv_font_montserrat_14, 0x6F86AA);
    lv_label_set_text(hint, "OK: back");
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -10);

    lv_screen_load(s_screen);
}

static void show_about(void)
{
    delete_screen();
    s_page = PAGE_ABOUT;

    s_screen = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(s_screen, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_screen, LV_OPA_COVER, 0);
    lv_obj_clear_flag(s_screen, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *title = make_label(s_screen, &lv_font_montserrat_20, 0xE8F1FF);
    lv_label_set_text(title, "EARTH GLOBE");
    lv_obj_set_pos(title, 12, 10);

    lv_obj_t *body = make_label(s_screen, &lv_font_montserrat_14, 0xB8C8E0);
    lv_label_set_text_fmt(body,
                          "FoloToy AI Passport\n"
                          "ESP32-C3 / 240x320\n\n"
                          "Texture: %s\n"
                          "Body: %s\n"
                          "Time: %s\n\n"
                          "Day/night globe with\n"
                          "three-button control.",
                          earth_data_ready(&s_data) ? "OK" : "MISSING",
                          earth_body_name_en((earth_body_t)s_settings.body),
                          app_time_synced() ? "synced" : "no sync");
    lv_obj_set_pos(body, 12, 48);

    lv_obj_t *hint = make_label(s_screen, &lv_font_montserrat_14, 0x6F86AA);
    lv_label_set_text(hint, "OK: back");
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, -10);

    lv_screen_load(s_screen);
}

static void activate_menu_item(void)
{
    switch ((menu_item_t)s_menu_index) {
    case MENU_BODY: {
        uint8_t next = (uint8_t)((s_settings.body + 1) % EARTH_BODY_COUNT);
        s_settings.body = next;
        if (s_view != NULL) earth_view_set_body(s_view, (earth_body_t)next);
        app_settings_save(&s_settings);
        s_dirty = true;
        refresh_menu();
        break;
    }
    case MENU_NIGHT:
        s_settings.show_night = !s_settings.show_night;
        if (s_view != NULL) earth_view_set_night(s_view, s_settings.show_night);
        app_settings_save(&s_settings);
        s_dirty = true;
        refresh_menu();
        break;
    case MENU_WIFI:
        show_wifi();
        break;
    case MENU_BRIGHT: {
        size_t index = 0;
        for (size_t i = 0; i < sizeof(BRIGHTNESS_STEPS); ++i) {
            if (s_settings.brightness == BRIGHTNESS_STEPS[i]) {
                index = (i + 1) % sizeof(BRIGHTNESS_STEPS);
                break;
            }
        }
        s_settings.brightness = BRIGHTNESS_STEPS[index];
        bsp_display_backlight(s_settings.brightness);
        app_settings_save(&s_settings);
        refresh_menu();
        break;
    }
    case MENU_ABOUT:
        show_about();
        break;
    default:
        break;
    }
}

static void handle_key_locked(bsp_btn_t btn, bsp_btn_ev_t event)
{
    if (s_page == PAGE_EARTH) {
        if (event == BSP_BTN_CLICK) {
            if (btn == BSP_BTN_UP && s_view != NULL) {
                earth_view_rotate(s_view, -15.0f);
                render_now();
            } else if (btn == BSP_BTN_DOWN && s_view != NULL) {
                earth_view_rotate(s_view, 15.0f);
                render_now();
            } else if (btn == BSP_BTN_OK) {
                show_menu();
            }
        } else if (event == BSP_BTN_LONG) {
            if ((btn == BSP_BTN_UP || btn == BSP_BTN_DOWN) && s_view != NULL) {
                earth_view_rotate(s_view, btn == BSP_BTN_UP ? -45.0f : 45.0f);
                render_now();
            } else if (btn == BSP_BTN_OK) {
                s_settings.show_night = !s_settings.show_night;
                if (s_view != NULL) earth_view_set_night(s_view, s_settings.show_night);
                app_settings_save(&s_settings);
                render_now();
            }
        }
        return;
    }

    if (s_page == PAGE_MENU) {
        if (event == BSP_BTN_CLICK && btn == BSP_BTN_UP) {
            s_menu_index = (s_menu_index + MENU_COUNT - 1) % MENU_COUNT;
            refresh_menu();
        } else if (event == BSP_BTN_CLICK && btn == BSP_BTN_DOWN) {
            s_menu_index = (s_menu_index + 1) % MENU_COUNT;
            refresh_menu();
        } else if (event == BSP_BTN_CLICK && btn == BSP_BTN_OK) {
            activate_menu_item();
        } else if (event == BSP_BTN_LONG && btn == BSP_BTN_OK) {
            show_earth();
        }
        return;
    }

    if (s_page == PAGE_WIFI) {
        if (btn == BSP_BTN_OK && (event == BSP_BTN_CLICK || event == BSP_BTN_LONG)) {
            s_wifi_pending_stop = true;
        }
        return;
    }

    if (s_page == PAGE_ABOUT) {
        if (btn == BSP_BTN_OK && (event == BSP_BTN_CLICK || event == BSP_BTN_LONG)) {
            show_menu();
        }
    }
}

esp_err_t app_ui_init(void)
{
    app_time_init();
    app_settings_load(&s_settings);

    if (earth_data_init(&s_data) != ESP_OK) {
        ESP_LOGW(TAG, "Texture data unavailable");
    }

    bsp_display_backlight(s_settings.brightness);
    s_page = PAGE_EARTH;
    show_earth();

    s_tick = lv_timer_create(tick_cb, 1000, NULL);
    if (s_tick == NULL) return ESP_ERR_NO_MEM;

    if (xTaskCreate(battery_task, "battery", 2048, NULL, 3, NULL) != pdPASS) {
        ESP_LOGW(TAG, "Battery task create failed");
    }
    return ESP_OK;
}

void app_ui_handle_key(bsp_btn_t btn, bsp_btn_ev_t event)
{
    if (!bsp_lvgl_lock(300)) return;
    handle_key_locked(btn, event);
    bsp_lvgl_unlock();

    if (s_wifi_pending_start) {
        s_wifi_pending_start = false;
        esp_err_t err = wifi_portal_start();
        if (err != ESP_OK) ESP_LOGE(TAG, "Wi-Fi start failed: %s", esp_err_to_name(err));
    }

    if (s_wifi_pending_stop) {
        s_wifi_pending_stop = false;
        wifi_portal_stop();
        if (bsp_lvgl_lock(500)) {
            show_menu();
            bsp_lvgl_unlock();
        }
    }
}
