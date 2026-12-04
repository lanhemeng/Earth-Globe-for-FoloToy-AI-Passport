#include <unity.h>
#include "ui_core.h"

using namespace ui;

void setUp() {}
void tearDown() {}

static void test_direct_hit_wins() {
  // 中心に国 5、近くに国 7 があっても中心を優先
  auto probe = [](int x, int y) { return (x == 0 && y == 0) ? 5 : (x == 3 ? 7 : 0); };
  TEST_ASSERT_EQUAL_INT(5, nearestHit(0, 0, 24, 3, probe));
}

static void test_finds_land_within_radius() {
  // x >= 10 の範囲に国 3 (細い国の海岸線から 10px 離れた所をタップした想定)
  auto probe = [](int x, int) { return x >= 10 ? 3 : 0; };
  TEST_ASSERT_EQUAL_INT(3, nearestHit(0, 0, 24, 3, probe));
}

static void test_picks_nearest_candidate() {
  // 右 12px に国 1、左 6px に国 2 → 近い国 2
  auto probe = [](int x, int) { return x >= 12 ? 1 : (x <= -6 ? 2 : 0); };
  TEST_ASSERT_EQUAL_INT(2, nearestHit(0, 0, 24, 3, probe));
}

static void test_nothing_beyond_radius() {
  auto probe = [](int x, int) { return x >= 30 ? 4 : 0; };
  TEST_ASSERT_EQUAL_INT(0, nearestHit(0, 0, 24, 3, probe));
}

static void test_offset_center() {
  auto probe = [](int x, int y) { return (x >= 105 && y <= 196) ? 8 : 0; };
  TEST_ASSERT_EQUAL_INT(8, nearestHit(100, 200, 24, 3, probe));
}

static const Rect kButtons[] = {{100, 100, 200, 50}, {100, 160, 200, 50}};  // すき間 10px

static void test_hit_inside() {
  TEST_ASSERT_EQUAL_INT(0, hitButton(kButtons, 2, 150, 120, 12));
  TEST_ASSERT_EQUAL_INT(1, hitButton(kButtons, 2, 150, 200, 12));
}

static void test_hit_in_margin() {
  TEST_ASSERT_EQUAL_INT(0, hitButton(kButtons, 2, 90, 120, 12));   // 左に 10px はみ出し
  TEST_ASSERT_EQUAL_INT(1, hitButton(kButtons, 2, 150, 218, 12));  // 下に 8px はみ出し
}

static void test_hit_gap_goes_to_nearest() {
  TEST_ASSERT_EQUAL_INT(0, hitButton(kButtons, 2, 150, 152, 12));
  TEST_ASSERT_EQUAL_INT(1, hitButton(kButtons, 2, 150, 158, 12));
}

static void test_hit_miss() {
  TEST_ASSERT_EQUAL_INT(-1, hitButton(kButtons, 2, 150, 60, 12));
  TEST_ASSERT_EQUAL_INT(-1, hitButton(kButtons, 2, 330, 120, 12));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_direct_hit_wins);
  RUN_TEST(test_finds_land_within_radius);
  RUN_TEST(test_picks_nearest_candidate);
  RUN_TEST(test_nothing_beyond_radius);
  RUN_TEST(test_offset_center);
  RUN_TEST(test_hit_inside);
  RUN_TEST(test_hit_in_margin);
  RUN_TEST(test_hit_gap_goes_to_nearest);
  RUN_TEST(test_hit_miss);
  return UNITY_END();
}
