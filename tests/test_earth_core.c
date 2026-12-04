// EarthCore 主机测试：太阳直射点、几何表、昼夜权重与颜色合成。
#include <assert.h>
#include <math.h>
#include <stdio.h>

#include "earth_core.h"
#include "earth_planets.h"

static void test_subsolar(void)
{
    // 2024-06-20 12:00 UTC：太阳直射北回归线附近。
    earth_latlon_t summer = earth_subsolar_point(1718884800LL);
    assert(fabs(summer.lat_deg - 23.44) < 0.6);
    assert(fabs(summer.lon_deg) < 2.0);

    // 2024-12-21 12:00 UTC：太阳直射南回归线附近。
    earth_latlon_t winter = earth_subsolar_point(1734782400LL);
    assert(fabs(winter.lat_deg + 23.44) < 0.6);
    assert(fabs(winter.lon_deg) < 2.0);

    // 地球与显式天体接口一致。
    earth_latlon_t earth_body = earth_subsolar_point_on(EARTH_BODY_EARTH, 1718884800LL);
    assert(fabs(earth_body.lat_deg - summer.lat_deg) < 1e-9);
    assert(fabs(earth_body.lon_deg - summer.lon_deg) < 1e-9);
}

static void test_atan2(void)
{
    assert(fabs(earth_fast_atan2(0.0f, 1.0f)) < 1e-5f);
    assert(fabs(earth_fast_atan2(1.0f, 0.0f) - 1.5707964f) < 1e-4f);
    assert(fabs(earth_fast_atan2(1.0f, 1.0f) - 0.7853982f) < 1e-4f);
    assert(fabs(earth_fast_atan2(-1.0f, -1.0f) + 2.3561945f) < 1e-4f);
}

static void test_globe_geometry(void)
{
    earth_globe_view_t view;
    earth_globe_view_set_center(&view, 0.0f, 0.0f);

    const uint32_t center = earth_geo_entry(&view, 0.0f, 0.0f);
    assert(center != EARTH_OUTSIDE);
    const uint16_t u = (uint16_t)(center & 0xFFFF);
    assert(u == 0 || u == 0xFFFF);
    const uint32_t v = center >> 16;
    assert(v > 32760 && v < 32776);

    assert(earth_geo_entry(&view, 1.2f, 0.0f) == EARTH_OUTSIDE);
    assert(earth_lon_to_u16(0.0f) == 32768);
    assert(earth_lon_to_u16(-180.0f) == 0);
}

static void test_shading(void)
{
    assert(earth_day_weight(-1.0f) == 0);
    assert(earth_day_weight(1.0f) == 255);
    assert(earth_day_weight(0.0f) > 170 && earth_day_weight(0.0f) < 210);

    const uint16_t day = 0xFFFF;
    const uint16_t night = 0x0000;
    assert(earth_blend565(day, night, 255) == day);
    assert(earth_blend565(day, night, 0) == night);
    const uint16_t mid = earth_blend565(day, night, 128);
    assert(mid != day && mid != night);
}

static void test_planets(void)
{
    // 月球直射点应落在合理范围；不要求与 JPL 完全一致（见原始工程的 horizon 测试）。
    const earth_latlon_t moon = earth_subsolar_point_on(EARTH_BODY_MOON, 1734782400LL);
    assert(moon.lat_deg >= -90.0 && moon.lat_deg <= 90.0);
    assert(moon.lon_deg >= -180.0 && moon.lon_deg <= 180.0);
    assert(earth_body_name_en(EARTH_BODY_MARS) != NULL);
}

int main(void)
{
    test_subsolar();
    test_atan2();
    test_globe_geometry();
    test_shading();
    test_planets();
    printf("test_earth_core: PASS\n");
    return 0;
}
