#include <unity.h>
#include "ui_core.h"

using namespace ui;

void setUp() {}
void tearDown() {}

static void test_offset_from_longitude() {
  TEST_ASSERT_EQUAL_INT(9, nominalUtcOffsetHours(139.69f));   // 東京
  TEST_ASSERT_EQUAL_INT(0, nominalUtcOffsetHours(0.0f));
  TEST_ASSERT_EQUAL_INT(-5, nominalUtcOffsetHours(-74.0f));   // ニューヨーク
  TEST_ASSERT_EQUAL_INT(0, nominalUtcOffsetHours(7.4f));
  TEST_ASSERT_EQUAL_INT(1, nominalUtcOffsetHours(7.6f));
  TEST_ASSERT_EQUAL_INT(-1, nominalUtcOffsetHours(-7.6f));
}

static void test_offset_range_edges() {
  TEST_ASSERT_EQUAL_INT(12, nominalUtcOffsetHours(179.9f));
  TEST_ASSERT_EQUAL_INT(-12, nominalUtcOffsetHours(-179.9f));
  TEST_ASSERT_EQUAL_INT(-5, nominalUtcOffsetHours(-74.0f + 360.0f));  // 範囲外も正規化
}

static void test_format_positive_offset() {
  TEST_ASSERT_EQUAL_STRING("09:00:00(UTC+9)", formatClock(0, 9 * 3600).c_str());
}

static void test_format_zero_offset() {
  TEST_ASSERT_EQUAL_STRING("23:59:59(UTC+0)", formatClock(1704067199, 0).c_str());
}

static void test_format_negative_offset_wraps_day() {
  TEST_ASSERT_EQUAL_STRING("18:59:59(UTC-5)", formatClock(1704067199, -5 * 3600).c_str());
  TEST_ASSERT_EQUAL_STRING("20:00:00(UTC-5)", formatClock(3600, -5 * 3600).c_str());
}

static void test_date_basic() {
  TEST_ASSERT_EQUAL_STRING("1970-01-01", formatDate(0, 9 * 3600).c_str());
  TEST_ASSERT_EQUAL_STRING("2023-12-31", formatDate(1704067199, 0).c_str());
}

static void test_date_changes_with_offset() {
  TEST_ASSERT_EQUAL_STRING("2024-01-01", formatDate(1704067199, 9 * 3600).c_str());   // 東側は翌日
  TEST_ASSERT_EQUAL_STRING("2023-12-31", formatDate(1704070800, -5 * 3600).c_str());  // 西側は前日
}

static void test_date_leap_day() {
  TEST_ASSERT_EQUAL_STRING("2024-02-29", formatDate(1709208000, 0).c_str());
}

static void test_format_fractional_offsets() {
  TEST_ASSERT_EQUAL_STRING("05:30:00(UTC+5:30)", formatClock(0, 19800).c_str());
  TEST_ASSERT_EQUAL_STRING("05:45:00(UTC+5:45)", formatClock(0, 20700).c_str());
  TEST_ASSERT_EQUAL_STRING("20:30:00(UTC-3:30)", formatClock(0, -12600).c_str());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_offset_from_longitude);
  RUN_TEST(test_offset_range_edges);
  RUN_TEST(test_format_positive_offset);
  RUN_TEST(test_format_zero_offset);
  RUN_TEST(test_format_negative_offset_wraps_day);
  RUN_TEST(test_date_basic);
  RUN_TEST(test_date_changes_with_offset);
  RUN_TEST(test_date_leap_day);
  RUN_TEST(test_format_fractional_offsets);
  return UNITY_END();
}
