#include <unity.h>
#include "ui_core.h"

using namespace ui;

void setUp() {}
void tearDown() {}

static void test_qr_payload_basic() {
  TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:EarthGlobe-AB12;P:12345678;;",
                           wifiQrPayload("EarthGlobe-AB12", "12345678").c_str());
}

static void test_qr_payload_escapes_special_chars() {
  TEST_ASSERT_EQUAL_STRING("WIFI:T:WPA;S:a\\;b\\,c;P:x\\:y\\\\z\\\";;",
                           wifiQrPayload("a;b,c", "x:y\\z\"").c_str());
}

static void test_html_escape() {
  TEST_ASSERT_EQUAL_STRING("&lt;a href=&quot;x&quot;&gt;Tom &amp; Jerry&#39;s&lt;/a&gt;",
                           htmlEscape("<a href=\"x\">Tom & Jerry's</a>").c_str());
  TEST_ASSERT_EQUAL_STRING("ホーム Wi-Fi", htmlEscape("ホーム Wi-Fi").c_str());
}

static void test_long_press_fires_after_hold() {
  LongPressDetector d(3000, 10);
  TEST_ASSERT_FALSE(d.update(true, 100, 100, 1000));
  TEST_ASSERT_FALSE(d.update(true, 103, 98, 3999));
  TEST_ASSERT_TRUE(d.update(true, 104, 99, 4000));
}

static void test_long_press_fires_only_once_per_press() {
  LongPressDetector d(3000, 10);
  d.update(true, 0, 0, 0);
  TEST_ASSERT_TRUE(d.update(true, 0, 0, 3000));
  TEST_ASSERT_FALSE(d.update(true, 0, 0, 5000));
  d.update(false, 0, 0, 5100);
  d.update(true, 0, 0, 6000);
  TEST_ASSERT_TRUE(d.update(true, 0, 0, 9000));
}

static void test_long_press_canceled_by_movement() {
  LongPressDetector d(3000, 10);
  d.update(true, 100, 100, 0);
  d.update(true, 115, 100, 500);  // ドラッグ開始
  TEST_ASSERT_FALSE(d.update(true, 100, 100, 3500));  // 戻ってきても取り消しのまま
}

static void test_long_press_reset_on_release() {
  LongPressDetector d(3000, 10);
  d.update(true, 0, 0, 0);
  d.update(false, 0, 0, 2000);
  d.update(true, 0, 0, 2500);
  TEST_ASSERT_FALSE(d.update(true, 0, 0, 4000));  // 新しい押下から 1.5 秒しか経っていない
  TEST_ASSERT_TRUE(d.update(true, 0, 0, 5500));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_qr_payload_basic);
  RUN_TEST(test_qr_payload_escapes_special_chars);
  RUN_TEST(test_html_escape);
  RUN_TEST(test_long_press_fires_after_hold);
  RUN_TEST(test_long_press_fires_only_once_per_press);
  RUN_TEST(test_long_press_canceled_by_movement);
  RUN_TEST(test_long_press_reset_on_release);
  return UNITY_END();
}
