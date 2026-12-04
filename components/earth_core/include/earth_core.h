// 硬件无关的地球昼夜渲染逻辑。保持纯 C，可在 PC 上与 ESP-IDF 之外的测试一起编译。
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float x, y, z;
} earth_vec3_t;

typedef struct {
    double lat_deg;
    double lon_deg;  // -180..180，东经为正
} earth_latlon_t;

// UNIX 时间（UTC 秒）对应的太阳直下点。
earth_latlon_t earth_subsolar_point(int64_t unix_utc_seconds);

// 纬度/经度 -> 单位向量。x: (0N,0E)，y: (0N,90E)，z: 北极。
earth_vec3_t earth_latlon_to_vec(float lat_deg, float lon_deg);

// 误差小于 1e-4 rad 的快速 atan2。
float earth_fast_atan2(float y, float x);

typedef struct {
    float lat_deg, lon_deg;
    earth_vec3_t e, n, f;
} earth_globe_view_t;

void earth_globe_view_init(earth_globe_view_t *view);
void earth_globe_view_set_center(earth_globe_view_t *view, float lat_deg, float lon_deg);

// 归一化屏幕坐标（nx 向右，ny 向上，半径 1 的圆内）-> 球面点。圆外返回 0。
int earth_screen_to_world(const earth_globe_view_t *view, float nx, float ny, earth_vec3_t *out);

// 世界坐标 -> 等距圆柱纹理 UV。u: 0 = 经度 -180，v: 0 = 北极。范围 [0,1)。
void earth_world_to_uv(const earth_vec3_t *w, float *u, float *v);

// 纹理坐标的 16 位定点表示。u16: 0 = 经度 -180（一圈 65536），v16: 0 = 北极。
// 表项 = (u_rel16 | v16 << 16)，u_rel16 是相对中心经度的值，加上中心经度的 u16 即可横向旋转。
#define EARTH_OUTSIDE 0xFFFFFFFFu

uint16_t earth_lon_to_u16(float lon_deg);

// 中心纬度对应的归一化屏幕坐标处的表项；中心经度被忽略。圆外返回 EARTH_OUTSIDE。
uint32_t earth_geo_entry(const earth_globe_view_t *view, float nx, float ny);

// sun_dot = 地表法线与太阳方向的内积（太阳高度的 sin）。返回昼纹理权重 0..255。
uint8_t earth_day_weight(float sun_dot);

// 按 day_w (0..255) 合成 RGB565 的昼色与夜色。
uint16_t earth_blend565(uint16_t day, uint16_t night, uint8_t day_w);

#ifdef __cplusplus
}
#endif
