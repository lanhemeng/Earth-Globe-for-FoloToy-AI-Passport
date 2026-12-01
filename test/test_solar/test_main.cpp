#include <unity.h>
#include <cmath>
#include "earth_core.h"

using namespace earth;

void setUp() {}
void tearDown() {}

// 2024-06-20 20:51 UTC 夏至: 赤緯 ≒ +23.44°
static void test_summer_solstice_declination() {
  LatLon p = subsolarPoint(1718916660);
  TEST_ASSERT_DOUBLE_WITHIN(0.1, 23.44, p.lat_deg);
}

// 2024-12-21 09:20 UTC 冬至: 赤緯 ≒ -23.44°
static void test_winter_solstice_declination() {
  LatLon p = subsolarPoint(1734772800);
  TEST_ASSERT_DOUBLE_WITHIN(0.1, -23.44, p.lat_deg);
}

// 2024-03-20 03:06 UTC 春分: 赤緯 ≒ 0°
static void test_equinox_declination() {
  LatLon p = subsolarPoint(1710903960);
  TEST_ASSERT_DOUBLE_WITHIN(0.1, 0.0, p.lat_deg);
}

// 2024-01-01 12:00 UTC: 均時差 ≒ -3.2 分 → 太陽直下点経度 ≒ +0.8°
static void test_subsolar_longitude_noon() {
  LatLon p = subsolarPoint(1704110400);
  TEST_ASSERT_DOUBLE_WITHIN(0.15, 0.8, p.lon_deg);
}

// 2024-01-01 03:00 UTC: 日本 (135E) 付近が正午 → 経度 ≒ +135.8°
static void test_subsolar_longitude_japan_noon() {
  LatLon p = subsolarPoint(1704078000);
  TEST_ASSERT_DOUBLE_WITHIN(0.15, 135.8, p.lon_deg);
}

// 2024-01-01 00:00 UTC: 経度 ≒ 180.8 → -179.2 に正規化
static void test_subsolar_longitude_normalized() {
  LatLon p = subsolarPoint(1704067200);
  TEST_ASSERT_DOUBLE_WITHIN(0.15, -179.2, p.lon_deg);
}

static void test_latlon_to_vec() {
  Vec3 a = latLonToVec(0, 0);
  TEST_ASSERT_FLOAT_WITHIN(1e-5, 1.0f, a.x);
  Vec3 b = latLonToVec(0, 90);
  TEST_ASSERT_FLOAT_WITHIN(1e-5, 1.0f, b.y);
  Vec3 c = latLonToVec(90, 0);
  TEST_ASSERT_FLOAT_WITHIN(1e-5, 1.0f, c.z);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_summer_solstice_declination);
  RUN_TEST(test_winter_solstice_declination);
  RUN_TEST(test_equinox_declination);
  RUN_TEST(test_subsolar_longitude_noon);
  RUN_TEST(test_subsolar_longitude_japan_noon);
  RUN_TEST(test_subsolar_longitude_normalized);
  RUN_TEST(test_latlon_to_vec);
  return UNITY_END();
}
