// LVGL canvas 上的地球/天体昼夜渲染。
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "earth_data.h"
#include "earth_planets.h"
#include "esp_err.h"
#include "lvgl.h"

typedef struct earth_view earth_view_t;

typedef struct {
    uint16_t width;
    uint16_t height;
    float center_lat;
    float center_lon;
    earth_body_t body;
    bool show_night;
} earth_view_config_t;

// 创建 canvas 并分配帧缓冲。调用者必须持有 LVGL 锁。
esp_err_t earth_view_create(lv_obj_t *parent, const earth_data_t *data,
                            const earth_view_config_t *cfg, earth_view_t **out);

// 销毁 canvas 与帧缓冲。调用者必须持有 LVGL 锁。
void earth_view_destroy(earth_view_t *view);

lv_obj_t *earth_view_obj(earth_view_t *view);

// canvas 的实际像素尺寸（可能因内存降级而小于配置值）。
uint16_t earth_view_width(const earth_view_t *view);
uint16_t earth_view_height(const earth_view_t *view);

void earth_view_set_center(earth_view_t *view, float lat, float lon);
void earth_view_rotate(earth_view_t *view, float delta_deg);
void earth_view_set_body(earth_view_t *view, earth_body_t body);
void earth_view_set_night(earth_view_t *view, bool show_night);

// 重绘当前帧。调用者必须持有 LVGL 锁。
void earth_view_render(earth_view_t *view, int64_t utc_seconds);
