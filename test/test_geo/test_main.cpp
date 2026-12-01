#include <unity.h>
#include <cstdint>
#include "earth_core.h"

using namespace earth;

void setUp() {}
void tearDown() {}

static uint16_t u_rel(uint32_t g) { return g & 0xFFFF; }
static uint16_t v16(uint32_t g) { return g >> 16; }

static void test_lon_to_u16() {
  TEST_ASSERT_EQUAL_UINT16(0, lonToU16(-180.0f));
  TEST_ASSERT_EQUAL_UINT16(32768, lonToU16(0.0f));
  TEST_ASSERT_EQUAL_UINT16(49152, lonToU16(90.0f));
  TEST_ASSERT_EQUAL_UINT16(0, lonToU16(180.0f));
  TEST_ASSERT_EQUAL_UINT16(16384, lonToU16(-90.0f));
  TEST_ASSERT_EQUAL_UINT16(49152, lonToU16(450.0f));
}

static void test_center_entry_has_zero_relative_lon() {
  GlobeView v;
  v.setCenter(30.0f, 100.0f);  // 中心経度は結果に影響しない
  uint32_t g = geoEntry(v, 0, 0);
  TEST_ASSERT_INT_WITHIN(2, 0, static_cast<int16_t>(u_rel(g)));
  // 緯度 30° → v = (90-30)/180
  TEST_ASSERT_UINT16_WITHIN(8, static_cast<uint16_t>(60.0 / 180.0 * 65536), v16(g));
}

static void test_right_edge_is_plus_90_deg() {
  GlobeView v;
  v.setCenter(0, -45.0f);
  uint32_t g = geoEntry(v, 0.999999f, 0);
  TEST_ASSERT_UINT16_WITHIN(60, 16384, u_rel(g));
  TEST_ASSERT_UINT16_WITHIN(60, 32768, v16(g));
}

static void test_left_edge_wraps_negative() {
  GlobeView v;
  v.setCenter(0, 0);
  uint32_t g = geoEntry(v, -0.5f, 0);  // 経度 -30°
  TEST_ASSERT_UINT16_WITHIN(8, static_cast<uint16_t>(65536 - 65536 / 12), u_rel(g));
}

static void test_outside() {
  GlobeView v;
  TEST_ASSERT_EQUAL_HEX32(kOutside, geoEntry(v, 0.9f, 0.9f));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_lon_to_u16);
  RUN_TEST(test_center_entry_has_zero_relative_lon);
  RUN_TEST(test_right_edge_is_plus_90_deg);
  RUN_TEST(test_left_edge_wraps_negative);
  RUN_TEST(test_outside);
  return UNITY_END();
}
