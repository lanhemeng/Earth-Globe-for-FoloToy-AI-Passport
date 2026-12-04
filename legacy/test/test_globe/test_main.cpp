#include <unity.h>
#include <cmath>
#include <initializer_list>
#include "earth_core.h"

using namespace earth;

void setUp() {}
void tearDown() {}

static void lat_lon_of(const Vec3& w, float& lat, float& lon) {
  lat = std::asin(w.z) * 180.0f / M_PI;
  lon = std::atan2(w.y, w.x) * 180.0f / M_PI;
}

static void test_fast_atan2_accuracy() {
  float max_err = 0;
  for (int i = 0; i < 3600; ++i) {
    float a = (i / 3600.0f) * 2 * M_PI - M_PI + 1e-4f;
    for (float r : {0.01f, 1.0f, 100.0f}) {
      float y = r * std::sin(a), x = r * std::cos(a);
      float e = std::fabs(fastAtan2(y, x) - std::atan2(y, x));
      if (e > max_err) max_err = e;
    }
  }
  TEST_ASSERT_LESS_THAN_FLOAT(1e-4f, max_err);
  TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, fastAtan2(0.0f, 0.0f));
}

static void test_center_maps_to_view_center() {
  GlobeView v;
  v.setCenter(35.0f, 135.0f);
  Vec3 w;
  TEST_ASSERT_TRUE(v.screenToWorld(0, 0, w));
  float lat, lon;
  lat_lon_of(w, lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(1e-3, 35.0f, lat);
  TEST_ASSERT_FLOAT_WITHIN(1e-3, 135.0f, lon);
}

static void test_right_edge_is_east() {
  GlobeView v;
  v.setCenter(0, 0);
  Vec3 w;
  TEST_ASSERT_TRUE(v.screenToWorld(0.999999f, 0, w));
  float lat, lon;
  lat_lon_of(w, lat, lon);
  TEST_ASSERT_FLOAT_WITHIN(0.2, 0.0f, lat);
  TEST_ASSERT_FLOAT_WITHIN(0.2, 90.0f, lon);
}

static void test_top_edge_is_north_pole_when_equator_centered() {
  GlobeView v;
  v.setCenter(0, 50);
  Vec3 w;
  TEST_ASSERT_TRUE(v.screenToWorld(0, 0.999999f, w));
  TEST_ASSERT_FLOAT_WITHIN(1e-3, 1.0f, w.z);
}

static void test_outside_disc_is_rejected() {
  GlobeView v;
  Vec3 w;
  TEST_ASSERT_FALSE(v.screenToWorld(0.8f, 0.8f, w));
}

static void test_result_is_unit_vector() {
  GlobeView v;
  v.setCenter(-20, -60);
  Vec3 w;
  TEST_ASSERT_TRUE(v.screenToWorld(0.3f, -0.5f, w));
  TEST_ASSERT_FLOAT_WITHIN(1e-5, 1.0f, w.x * w.x + w.y * w.y + w.z * w.z);
}

static void test_world_to_uv() {
  float u, v;
  worldToUV(latLonToVec(0, 0), u, v);
  TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.5f, u);
  TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.5f, v);
  worldToUV(latLonToVec(45, 90), u, v);
  TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.75f, u);
  TEST_ASSERT_FLOAT_WITHIN(1e-4, 0.25f, v);
  worldToUV(latLonToVec(-89.9f, -179.99f), u, v);
  TEST_ASSERT_TRUE(u >= 0.0f && u < 1.0f);
  TEST_ASSERT_TRUE(v >= 0.0f && v < 1.0f);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_fast_atan2_accuracy);
  RUN_TEST(test_center_maps_to_view_center);
  RUN_TEST(test_right_edge_is_east);
  RUN_TEST(test_top_edge_is_north_pole_when_equator_centered);
  RUN_TEST(test_outside_disc_is_rejected);
  RUN_TEST(test_result_is_unit_vector);
  RUN_TEST(test_world_to_uv);
  return UNITY_END();
}
