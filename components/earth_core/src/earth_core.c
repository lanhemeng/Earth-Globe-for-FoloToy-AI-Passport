#include "earth_core.h"

#include <math.h>
#include <string.h>

#define EARTH_PI 3.14159265358979323846
#define EARTH_DEG (EARTH_PI / 180.0)

static double wrap360(double a)
{
    a = fmod(a, 360.0);
    return a < 0 ? a + 360.0 : a;
}

static double wrap180(double a)
{
    a = wrap360(a);
    return a >= 180.0 ? a - 360.0 : a;
}

earth_latlon_t earth_subsolar_point(int64_t unix_utc_seconds)
{
    const double jd = (double)unix_utc_seconds / 86400.0 + 2440587.5;
    const double t = (jd - 2451545.0) / 36525.0;

    const double l0 = wrap360(280.46646 + t * (36000.76983 + t * 0.0003032));
    const double m = 357.52911 + t * (35999.05029 - 0.0001537 * t);
    const double e = 0.016708634 - t * (0.000042037 + 0.0000001267 * t);
    const double c = sin(m * EARTH_DEG) * (1.914602 - t * (0.004817 + 0.000014 * t)) +
                     sin(2 * m * EARTH_DEG) * (0.019993 - 0.000101 * t) +
                     sin(3 * m * EARTH_DEG) * 0.000289;
    const double omega = 125.04 - 1934.136 * t;
    const double lambda = l0 + c - 0.00569 - 0.00478 * sin(omega * EARTH_DEG);
    const double eps0 =
        23.0 + (26.0 + (21.448 - t * (46.815 + t * (0.00059 - t * 0.001813))) / 60.0) / 60.0;
    const double eps = eps0 + 0.00256 * cos(omega * EARTH_DEG);

    const double decl = asin(sin(eps * EARTH_DEG) * sin(lambda * EARTH_DEG)) / EARTH_DEG;

    const double y = pow(tan(eps * EARTH_DEG / 2), 2);
    const double l0r = l0 * EARTH_DEG, mr = m * EARTH_DEG;
    const double eot_min =
        4.0 / EARTH_DEG *
        (y * sin(2 * l0r) - 2 * e * sin(mr) + 4 * e * y * sin(mr) * cos(2 * l0r) -
         0.5 * y * y * sin(4 * l0r) - 1.25 * e * e * sin(2 * mr));

    int64_t sec_of_day = unix_utc_seconds % 86400;
    if (sec_of_day < 0) sec_of_day += 86400;
    const double utc_min = (double)sec_of_day / 60.0;
    const double lon = (720.0 - utc_min - eot_min) / 4.0;

    earth_latlon_t out = { decl, wrap180(lon) };
    return out;
}

earth_vec3_t earth_latlon_to_vec(float lat_deg, float lon_deg)
{
    const float la = lat_deg * (float)EARTH_DEG;
    const float lo = lon_deg * (float)EARTH_DEG;
    const float cl = cosf(la);
    earth_vec3_t v = { cl * cosf(lo), cl * sinf(lo), sinf(la) };
    return v;
}

static float fast_recip(float x)
{
    uint32_t i;
    float r;
    memcpy(&i, &x, sizeof(i));
    i = 0x7EF311C7u - i;
    memcpy(&r, &i, sizeof(r));
    r = r * (2.0f - x * r);
    r = r * (2.0f - x * r);
    r = r * (2.0f - x * r);
    return r;
}

float earth_fast_atan2(float y, float x)
{
    const float ax = fabsf(x), ay = fabsf(y);
    const float mx = ax > ay ? ax : ay;
    if (mx == 0.0f) return 0.0f;
    const float mn = ax > ay ? ay : ax;
    const float a = mn * fast_recip(mx);
    const float s = a * a;
    float r = ((((-0.0117212f * s + 0.05265332f) * s - 0.11643287f) * s + 0.19354346f) * s -
               0.33262347f) * s + 0.99997726f;
    r *= a;
    if (ay > ax) r = 1.57079637f - r;
    if (x < 0) r = 3.14159274f - r;
    if (y < 0) r = -r;
    return r;
}

void earth_globe_view_init(earth_globe_view_t *view)
{
    earth_globe_view_set_center(view, 0.0f, 0.0f);
}

void earth_globe_view_set_center(earth_globe_view_t *view, float lat_deg, float lon_deg)
{
    if (lat_deg > 90.0f) lat_deg = 90.0f;
    if (lat_deg < -90.0f) lat_deg = -90.0f;
    view->lat_deg = lat_deg;
    view->lon_deg = (float)wrap180(lon_deg);
    const float la = lat_deg * (float)EARTH_DEG;
    const float lo = view->lon_deg * (float)EARTH_DEG;
    const float sla = sinf(la), cla = cosf(la);
    const float slo = sinf(lo), clo = cosf(lo);
    view->f = (earth_vec3_t){ cla * clo, cla * slo, sla };
    view->e = (earth_vec3_t){ -slo, clo, 0.0f };
    view->n = (earth_vec3_t){ -sla * clo, -sla * slo, cla };
}

int earth_screen_to_world(const earth_globe_view_t *view, float nx, float ny, earth_vec3_t *out)
{
    const float r2 = nx * nx + ny * ny;
    if (r2 > 1.0f) return 0;
    const float nz = sqrtf(1.0f - r2);
    out->x = nx * view->e.x + ny * view->n.x + nz * view->f.x;
    out->y = nx * view->e.y + ny * view->n.y + nz * view->f.y;
    out->z = nx * view->e.z + ny * view->n.z + nz * view->f.z;
    return 1;
}

void earth_world_to_uv(const earth_vec3_t *w, float *u, float *v)
{
    const float lon = earth_fast_atan2(w->y, w->x);
    const float lat = earth_fast_atan2(w->z, sqrtf(w->x * w->x + w->y * w->y));
    *u = lon * (float)(1.0 / (2 * EARTH_PI)) + 0.5f;
    *v = 0.5f - lat * (float)(1.0 / EARTH_PI);
    if (*u >= 1.0f) *u -= 1.0f;
    if (*u < 0.0f) *u = 0.0f;
    if (*v >= 1.0f) *v = 0.99999f;
    if (*v < 0.0f) *v = 0.0f;
}

uint8_t earth_day_weight(float sun_dot)
{
    const float kNight = -0.10f, kDay = 0.05f;
    if (sun_dot <= kNight) return 0;
    if (sun_dot >= kDay) return 255;
    const float t = (sun_dot - kNight) / (kDay - kNight);
    const float s = t * t * (3.0f - 2.0f * t);
    return (uint8_t)(s * 255.0f + 0.5f);
}

uint16_t earth_blend565(uint16_t day, uint16_t night, uint8_t day_w)
{
    if (day_w == 255) return day;
    if (day_w == 0) return night;
    const uint32_t w = day_w, iw = 255 - day_w;
    const uint32_t r = (((day >> 11) & 0x1F) * w + ((night >> 11) & 0x1F) * iw + 127) / 255;
    const uint32_t g = (((day >> 5) & 0x3F) * w + ((night >> 5) & 0x3F) * iw + 127) / 255;
    const uint32_t b = ((day & 0x1F) * w + (night & 0x1F) * iw + 127) / 255;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

uint16_t earth_lon_to_u16(float lon_deg)
{
    const double u = (wrap180(lon_deg) + 180.0) / 360.0 * 65536.0;
    return (uint16_t)((uint32_t)(u + 0.5) & 0xFFFF);
}

uint32_t earth_geo_entry(const earth_globe_view_t *view, float nx, float ny)
{
    const float r2 = nx * nx + ny * ny;
    if (r2 > 1.0f) return EARTH_OUTSIDE;
    const float nz = sqrtf(1.0f - r2);
    // 以中心经度 0 的视角基底计算：east=(0,1,0)，north=(-s,0,c)，forward=(c,0,s)。
    const float s = view->f.z, c = view->n.z;
    const float wx = -ny * s + nz * c;
    const float wy = nx;
    const float wz = ny * c + nz * s;
    const float kTo16 = (float)(65536.0 / (2 * EARTH_PI));
    const float lon = earth_fast_atan2(wy, wx);
    const float lat = earth_fast_atan2(wz, sqrtf(wx * wx + wy * wy));
    const uint16_t u_rel = (uint16_t)(int32_t)(lon * kTo16);
    int32_t v16 = (int32_t)(32768.0f - lat * 2.0f * kTo16 + 0.5f);
    if (v16 < 0) v16 = 0;
    if (v16 > 0xFFFE) v16 = 0xFFFE;
    return (uint32_t)u_rel | ((uint32_t)v16 << 16);
}
