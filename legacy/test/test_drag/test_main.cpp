#include <unity.h>
#include "ui_core.h"

using namespace ui;

void setUp() {}
void tearDown() {}

static void test_nothing_until_axis_decided() {
  DragAxisLock lock(8);
  int dx, dy;
  lock.update(true, 3, 1, dx, dy);
  TEST_ASSERT_EQUAL_INT(0, dx);
  TEST_ASSERT_EQUAL_INT(0, dy);
  TEST_ASSERT_TRUE(lock.axis() == DragAxisLock::Axis::None);
}

static void test_horizontal_drag_ignores_vertical() {
  DragAxisLock lock(8);
  int dx, dy;
  lock.update(true, 3, 1, dx, dy);
  lock.update(true, 6, 2, dx, dy);  // 合計 (9,3) → 横に決定。この回の移動から反映
  TEST_ASSERT_TRUE(lock.axis() == DragAxisLock::Axis::Horizontal);
  TEST_ASSERT_EQUAL_INT(6, dx);
  TEST_ASSERT_EQUAL_INT(0, dy);
  lock.update(true, 4, 7, dx, dy);  // 途中で縦に動いても横のまま
  TEST_ASSERT_EQUAL_INT(4, dx);
  TEST_ASSERT_EQUAL_INT(0, dy);
}

static void test_vertical_drag_ignores_horizontal() {
  DragAxisLock lock(8);
  int dx, dy;
  lock.update(true, 2, -9, dx, dy);
  TEST_ASSERT_TRUE(lock.axis() == DragAxisLock::Axis::Vertical);
  TEST_ASSERT_EQUAL_INT(0, dx);
  TEST_ASSERT_EQUAL_INT(-9, dy);
}

static void test_release_resets_axis() {
  DragAxisLock lock(8);
  int dx, dy;
  lock.update(true, 10, 0, dx, dy);
  lock.update(false, 0, 0, dx, dy);
  TEST_ASSERT_TRUE(lock.axis() == DragAxisLock::Axis::None);
  lock.update(true, 0, 10, dx, dy);
  TEST_ASSERT_TRUE(lock.axis() == DragAxisLock::Axis::Vertical);
}

static void test_not_pressed_outputs_zero() {
  DragAxisLock lock(8);
  int dx = 5, dy = 5;
  lock.update(false, 3, 3, dx, dy);
  TEST_ASSERT_EQUAL_INT(0, dx);
  TEST_ASSERT_EQUAL_INT(0, dy);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_nothing_until_axis_decided);
  RUN_TEST(test_horizontal_drag_ignores_vertical);
  RUN_TEST(test_vertical_drag_ignores_horizontal);
  RUN_TEST(test_release_resets_axis);
  RUN_TEST(test_not_pressed_outputs_zero);
  return UNITY_END();
}
