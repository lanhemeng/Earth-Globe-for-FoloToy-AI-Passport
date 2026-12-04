// 月球与行星表面的太阳直下点。
#pragma once

#include <stdint.h>

#include "earth_core.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    EARTH_BODY_EARTH = 0,
    EARTH_BODY_MOON,
    EARTH_BODY_MERCURY,
    EARTH_BODY_VENUS,
    EARTH_BODY_MARS,
    EARTH_BODY_JUPITER,
    EARTH_BODY_SATURN,
    EARTH_BODY_URANUS,
    EARTH_BODY_NEPTUNE,
    EARTH_BODY_COUNT
} earth_body_t;

// 行星位置使用 JPL 近似轨道要素，自转使用 IAU (WGCCRE) 模型。
earth_latlon_t earth_subsolar_point_on(earth_body_t body, int64_t unix_utc);

const char *earth_body_name_en(earth_body_t body);

#ifdef __cplusplus
}
#endif
