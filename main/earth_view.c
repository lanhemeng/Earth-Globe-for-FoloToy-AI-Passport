#include "earth_view.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "earth_view";

#define VIEW_LUT 1024

struct earth_view {
    lv_obj_t *canvas;
    uint16_t *pixels;
    uint16_t width, height;
    float radius;
    float center_lat, center_lon;
    earth_body_t body;
    bool show_night;
    const earth_data_t *data;

    earth_globe_view_t globe;
    int64_t sun_utc;
    uint16_t sun_u16;
    float cos_lut[VIEW_LUT];
    uint8_t weight_lut[VIEW_LUT];
    float shade_a[VIEW_LUT];
    float shade_b[VIEW_LUT];
};

static uint16_t scale_rgb565(uint16_t c, uint8_t shift)
{
    // 昼夜过渡用；非地球天体没有夜景，按 1/8 亮度作为夜面。
    return (uint16_t)((c >> shift) & 0x18E3u);
}

static void update_sun(earth_view_t *view, int64_t utc)
{
    // 太阳直射点每分钟更新一次；旋转只改变中心经度，不需要重算 LUT。
    if (view->sun_utc != 0 && llabs(utc - view->sun_utc) < 60) return;
    const earth_latlon_t s = earth_subsolar_point_on(view->body, utc);
    const float decl = (float)s.lat_deg * (float)(M_PI / 180.0);
    for (int i = 0; i < VIEW_LUT; ++i) {
        const float lat = (0.5f - ((float)i + 0.5f) / VIEW_LUT) * (float)M_PI;
        view->shade_a[i] = sinf(lat) * sinf(decl);
        view->shade_b[i] = cosf(lat) * cosf(decl);
    }
    view->sun_u16 = earth_lon_to_u16((float)s.lon_deg);
    view->sun_utc = utc;
}

static inline uint16_t sample_texture(const uint16_t *tex, uint16_t tex_w, uint16_t tex_h,
                                      uint16_t u, uint32_t v)
{
    const uint32_t x = ((uint32_t)u * tex_w) >> 16;
    const uint32_t y = (v * tex_h) >> 16;
    return tex[y * tex_w + x];
}

void earth_view_set_center(earth_view_t *view, float lat, float lon)
{
    view->center_lat = lat;
    view->center_lon = lon;
    earth_globe_view_set_center(&view->globe, lat, lon);
}

void earth_view_rotate(earth_view_t *view, float delta_deg)
{
    earth_view_set_center(view, view->center_lat, view->center_lon + delta_deg);
}

void earth_view_set_body(earth_view_t *view, earth_body_t body)
{
    view->body = body;
    view->sun_utc = -1;
}

void earth_view_set_night(earth_view_t *view, bool show_night)
{
    view->show_night = show_night;
}

static inline uint16_t shade_pixel(const earth_view_t *view, uint16_t u, uint32_t v,
                                   const uint16_t *day_tex, uint16_t day_w, uint16_t day_h,
                                   const uint16_t *night_tex, uint16_t night_w, uint16_t night_h,
                                   bool earth)
{
    const uint32_t vi = v >> 6;
    const float sd = view->shade_a[vi] +
                     view->shade_b[vi] * view->cos_lut[(uint16_t)(u - view->sun_u16) >> 6];
    int wi = (int)(sd * (VIEW_LUT / 2) + (VIEW_LUT / 2));
    if (wi < 0) wi = 0;
    if (wi >= VIEW_LUT) wi = VIEW_LUT - 1;
    const uint8_t weight = view->show_night ? view->weight_lut[wi] : 255;

    const uint16_t d = sample_texture(day_tex, day_w, day_h, u, v);
    if (weight == 255) return d;
    const uint16_t n = earth ? sample_texture(night_tex, night_w, night_h, u, v)
                             : scale_rgb565(d, 3);
    if (weight == 0) return n;
    return earth_blend565(d, n, weight);
}

void earth_view_render(earth_view_t *view, int64_t utc_seconds)
{
    update_sun(view, utc_seconds);

    const bool earth = view->body == EARTH_BODY_EARTH;
    const uint16_t *day_tex = earth ? view->data->day : earth_data_body_texture(view->data, view->body);
    const uint16_t *night_tex = earth ? view->data->night : day_tex;
    if (day_tex == NULL) return;

    const uint16_t day_w = earth ? view->data->header->day_w : view->data->header->body_w;
    const uint16_t day_h = earth ? view->data->header->day_h : view->data->header->body_h;
    const uint16_t night_w = earth ? view->data->header->night_w : day_w;
    const uint16_t night_h = earth ? view->data->header->night_h : day_h;

    const uint16_t w = view->width, h = view->height;
    const float cx = (w - 1) * 0.5f, cy = (h - 1) * 0.5f;
    const float inv_r = 1.0f / view->radius;
    const uint16_t lon0 = earth_lon_to_u16(view->center_lon);
    const int half_x = (int)(cx + 0.5f);
    const int half_y = (int)(cy + 0.5f);
    // 中心纬度为 0 时几何关于水平和垂直轴都对称：只算右上四分之一，
    // 镜像到其余三个象限，从而在 C3 上做到逐像素渲染。
    const bool symmetric = fabsf(view->center_lat) < 0.01f;

    for (int y = 0; y < h; ++y) {
        // 渲染在输入任务里执行约 1 秒；定期让出 CPU，避免饿死 IDLE 触发任务看门狗。
        if ((y & 0x0F) == 0) vTaskDelay(1);
        const float ny = (cy - ((float)y + 0.5f)) * inv_r;
        uint16_t *row = view->pixels + (size_t)y * w;
        const int y_limit = symmetric ? half_y - 1 : (h - 1);
        if (y > y_limit) break;
        uint16_t *mirror_row = view->pixels + (size_t)(h - 1 - y) * w;
        const int x_start = symmetric ? half_x : 0;
        for (int x = x_start; x < w; ++x) {
            const float nx = ((float)x + 0.5f - cx) * inv_r;
            const float r2 = nx * nx + ny * ny;
            const int xm = w - 1 - x;
            if (r2 > 1.0f) {
                row[x] = 0;
                if (symmetric) {
                    row[xm] = 0;
                    mirror_row[x] = 0;
                    mirror_row[xm] = 0;
                }
                continue;
            }

            const uint32_t g = earth_geo_entry(&view->globe, nx, ny);
            if (g == EARTH_OUTSIDE) {
                row[x] = 0;
                if (symmetric) {
                    row[xm] = 0;
                    mirror_row[x] = 0;
                    mirror_row[xm] = 0;
                }
                continue;
            }

            const uint16_t ur = (uint16_t)g;
            const uint32_t v = (uint32_t)g >> 16;
            const uint16_t u_e = (uint16_t)(ur + lon0);
            row[x] = shade_pixel(view, u_e, v, day_tex, day_w, day_h, night_tex, night_w, night_h,
                                 earth);

            if (symmetric) {
                const uint16_t u_w = (uint16_t)((uint16_t)(0u - ur) + lon0);
                const uint32_t v_m = 0xFFFFu - v;
                row[xm] = shade_pixel(view, u_w, v, day_tex, day_w, day_h, night_tex, night_w,
                                      night_h, earth);
                if (mirror_row != row) {
                    mirror_row[x] = shade_pixel(view, u_e, v_m, day_tex, day_w, day_h, night_tex,
                                                night_w, night_h, earth);
                    mirror_row[xm] = shade_pixel(view, u_w, v_m, day_tex, day_w, day_h, night_tex,
                                                 night_w, night_h, earth);
                }
            }
        }
    }

    lv_obj_invalidate(view->canvas);
}

esp_err_t earth_view_create(lv_obj_t *parent, const earth_data_t *data,
                            const earth_view_config_t *cfg, earth_view_t **out)
{
    *out = NULL;
    if (!earth_data_ready(data) || cfg->width == 0 || cfg->height == 0) return ESP_ERR_INVALID_ARG;

    earth_view_t *view = calloc(1, sizeof(*view));
    if (view == NULL) return ESP_ERR_NO_MEM;

    // 无 PSRAM：优先全分辨率，逐级降级到能放入内部 RAM 的尺寸。
    static const uint16_t kSizes[] = { 240, 232, 224, 220, 200, 160, 120, 96 };
    uint16_t size = 0;
    for (size_t i = 0; i < sizeof(kSizes) / sizeof(kSizes[0]); ++i) {
        if (kSizes[i] > cfg->width) continue;
        const size_t bytes = (size_t)kSizes[i] * kSizes[i] * 2u;
        view->pixels = heap_caps_malloc(bytes, MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
        if (view->pixels != NULL) {
            size = kSizes[i];
            break;
        }
        ESP_LOGW(TAG, "Framebuffer %ux%u alloc failed (%u bytes), trying smaller", kSizes[i], kSizes[i],
                 (unsigned)bytes);
    }
    if (view->pixels == NULL) {
        ESP_LOGE(TAG, "Framebuffer alloc failed, largest free block %u bytes",
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL));
        free(view);
        return ESP_ERR_NO_MEM;
    }

    view->canvas = lv_canvas_create(parent);
    if (view->canvas == NULL) {
        heap_caps_free(view->pixels);
        free(view);
        return ESP_ERR_NO_MEM;
    }
    lv_canvas_set_buffer(view->canvas, view->pixels, size, size, LV_COLOR_FORMAT_RGB565);
    // canvas 的对象尺寸在布局前可能仍是 0；显式设置，供居中定位使用。
    lv_obj_set_size(view->canvas, size, size);
    view->width = size;
    view->height = size;
    view->radius = (float)size * 0.5f - 2.0f;
    ESP_LOGI(TAG, "Globe framebuffer %ux%u (%u bytes)", size, size, (unsigned)size * size * 2u);
    view->data = data;
    view->body = cfg->body;
    view->show_night = cfg->show_night;
    view->center_lat = cfg->center_lat;
    view->center_lon = cfg->center_lon;
    view->sun_utc = -1;
    earth_globe_view_set_center(&view->globe, cfg->center_lat, cfg->center_lon);

    for (int i = 0; i < VIEW_LUT; ++i) {
        view->cos_lut[i] = cosf(((float)i + 0.5f) * 2.0f * (float)M_PI / VIEW_LUT);
        view->weight_lut[i] = earth_day_weight(((float)i + 0.5f) * 2.0f / VIEW_LUT - 1.0f);
    }

    *out = view;
    return ESP_OK;
}

void earth_view_destroy(earth_view_t *view)
{
    if (view == NULL) return;
    if (view->canvas != NULL) lv_obj_delete(view->canvas);
    if (view->pixels != NULL) heap_caps_free(view->pixels);
    free(view);
}

lv_obj_t *earth_view_obj(earth_view_t *view)
{
    return view != NULL ? view->canvas : NULL;
}

uint16_t earth_view_width(const earth_view_t *view)
{
    return view != NULL ? view->width : 0;
}

uint16_t earth_view_height(const earth_view_t *view)
{
    return view != NULL ? view->height : 0;
}
