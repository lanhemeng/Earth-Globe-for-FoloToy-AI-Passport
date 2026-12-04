#pragma once
// 地球以外の天体 (月と惑星) 上の太陽直下点。
#include <cstdint>

#include "earth_core.h"

namespace earth {

enum class Body : uint8_t { Earth, Moon, Mercury, Venus, Mars, Jupiter, Saturn, Uranus, Neptune };
constexpr int kBodyCount = 9;

// unix_utc 時点で、天体の上で太陽が真上に来る地点 (惑星中心緯度、東経を正 -180..180)。
// 惑星の位置は JPL の近似軌道要素、自転は IAU (WGCCRE) の回転モデルで求める。
// 地球は subsolarPoint と同じ。
LatLon subsolarPointOn(Body body, int64_t unix_utc);

}  // namespace earth
