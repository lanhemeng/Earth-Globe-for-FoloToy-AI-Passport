#include <unity.h>
#include "ui_core.h"

using namespace ui;

void setUp() {}
void tearDown() {}

// 期待値は Python の zoneinfo で計算したもの。
static int32_t off(const char* posix, int64_t t) {
  PosixTz tz;
  TEST_ASSERT_TRUE_MESSAGE(parsePosixTz(posix, tz), posix);
  return utcOffsetSeconds(tz, t);
}

static void test_fixed_offsets() {
  TEST_ASSERT_EQUAL_INT32(32400, off("JST-9", 1705276800));
  TEST_ASSERT_EQUAL_INT32(19800, off("IST-5:30", 1705276800));
  TEST_ASSERT_EQUAL_INT32(20700, off("<+0545>-5:45", 1705276800));
  TEST_ASSERT_EQUAL_INT32(-10800, off("<-03>3", 1705276800));
  TEST_ASSERT_EQUAL_INT32(0, off("UTC0", 1705276800));
}

static void test_new_york() {
  const char* ny = "EST5EDT,M3.2.0,M11.1.0";
  TEST_ASSERT_EQUAL_INT32(-18000, off(ny, 1705320000));
  TEST_ASSERT_EQUAL_INT32(-14400, off(ny, 1721044800));
  TEST_ASSERT_EQUAL_INT32(-18000, off(ny, 1710053999));
  TEST_ASSERT_EQUAL_INT32(-14400, off(ny, 1710054000));
  TEST_ASSERT_EQUAL_INT32(-14400, off(ny, 1730613599));
  TEST_ASSERT_EQUAL_INT32(-18000, off(ny, 1730613600));
}

static void test_sydney_southern_hemisphere() {
  const char* syd = "AEST-10AEDT,M10.1.0,M4.1.0/3";
  TEST_ASSERT_EQUAL_INT32(39600, off(syd, 1705276800));
  TEST_ASSERT_EQUAL_INT32(36000, off(syd, 1721001600));
  TEST_ASSERT_EQUAL_INT32(39600, off(syd, 1712419199));
  TEST_ASSERT_EQUAL_INT32(36000, off(syd, 1712419200));
  TEST_ASSERT_EQUAL_INT32(36000, off(syd, 1728143999));
  TEST_ASSERT_EQUAL_INT32(39600, off(syd, 1728144000));
}

static void test_jerusalem_hour_beyond_24() {
  const char* il = "IST-2IDT,M3.4.4/26,M10.5.0";
  TEST_ASSERT_EQUAL_INT32(7200, off(il, 1711670399));
  TEST_ASSERT_EQUAL_INT32(10800, off(il, 1711670400));
  TEST_ASSERT_EQUAL_INT32(10800, off(il, 1729983599));
  TEST_ASSERT_EQUAL_INT32(7200, off(il, 1729983600));
}

static void test_paris_last_sunday() {
  const char* eu = "CET-1CEST,M3.5.0,M10.5.0/3";
  TEST_ASSERT_EQUAL_INT32(3600, off(eu, 1711846799));
  TEST_ASSERT_EQUAL_INT32(7200, off(eu, 1711846800));
  TEST_ASSERT_EQUAL_INT32(7200, off(eu, 1729990799));
  TEST_ASSERT_EQUAL_INT32(3600, off(eu, 1729990800));
}

static void test_chatham_minutes_in_rule_time() {
  const char* ch = "<+1245>-12:45<+1345>,M9.5.0/2:45,M4.1.0/3:45";
  TEST_ASSERT_EQUAL_INT32(49500, off(ch, 1705276800));
  TEST_ASSERT_EQUAL_INT32(45900, off(ch, 1721001600));
}

static void test_invalid() {
  PosixTz tz;
  TEST_ASSERT_FALSE(parsePosixTz("", tz));
  TEST_ASSERT_FALSE(parsePosixTz("JST", tz));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_fixed_offsets);
  RUN_TEST(test_new_york);
  RUN_TEST(test_sydney_southern_hemisphere);
  RUN_TEST(test_jerusalem_hour_beyond_24);
  RUN_TEST(test_paris_last_sunday);
  RUN_TEST(test_chatham_minutes_in_rule_time);
  RUN_TEST(test_invalid);
  return UNITY_END();
}
