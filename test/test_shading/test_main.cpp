#include <unity.h>
#include "earth_core.h"

using namespace earth;

void setUp() {}
void tearDown() {}

static void test_day_weight_extremes() {
  TEST_ASSERT_EQUAL_UINT8(255, dayWeight(1.0f));
  TEST_ASSERT_EQUAL_UINT8(255, dayWeight(0.2f));
  TEST_ASSERT_EQUAL_UINT8(0, dayWeight(-1.0f));
  TEST_ASSERT_EQUAL_UINT8(0, dayWeight(-0.2f));
}

static void test_day_weight_twilight_is_partial_and_monotonic() {
  uint8_t w = dayWeight(-0.03f);
  TEST_ASSERT_TRUE(w > 0 && w < 255);
  uint8_t prev = 0;
  for (int i = -200; i <= 200; ++i) {
    uint8_t cur = dayWeight(i / 1000.0f);
    TEST_ASSERT_TRUE(cur >= prev);
    prev = cur;
  }
}

static void test_blend565() {
  TEST_ASSERT_EQUAL_HEX16(0xF800, blend565(0xF800, 0x001F, 255));
  TEST_ASSERT_EQUAL_HEX16(0x001F, blend565(0xF800, 0x001F, 0));
  uint16_t mid = blend565(0xFFFF, 0x0000, 128);
  uint8_t r = mid >> 11, g = (mid >> 5) & 0x3F, b = mid & 0x1F;
  TEST_ASSERT_UINT8_WITHIN(1, 16, r);
  TEST_ASSERT_UINT8_WITHIN(1, 32, g);
  TEST_ASSERT_UINT8_WITHIN(1, 16, b);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_day_weight_extremes);
  RUN_TEST(test_day_weight_twilight_is_partial_and_monotonic);
  RUN_TEST(test_blend565);
  return UNITY_END();
}
