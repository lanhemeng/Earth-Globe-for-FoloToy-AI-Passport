#include <unity.h>
#include <cstring>
#include "texture_format.h"

using namespace texfmt;

void setUp() {}
void tearDown() {}

static Header makeHeader() {
  Header h{};
  std::memcpy(h.magic, "EART", 4);
  h.version = kVersion;
  h.day_w = 8; h.day_h = 4;
  h.night_w = 4; h.night_h = 2;
  h.cmap_w = 16; h.cmap_h = 8;
  h.country_count = 3;
  h.tzmap_w = 8; h.tzmap_h = 4;
  h.tz_count = 2;
  h.body_count = 8;
  return h;
}

static void test_header_layout() {
  TEST_ASSERT_EQUAL_UINT(32, sizeof(Header));
  TEST_ASSERT_EQUAL_UINT32(4, kVersion);
}

static void test_valid() {
  Header h = makeHeader();
  TEST_ASSERT_TRUE(isValid(h));
  h.version = 1;
  TEST_ASSERT_FALSE(isValid(h));
  h = makeHeader();
  h.cmap_w = 0;
  TEST_ASSERT_FALSE(isValid(h));
  h = makeHeader();
  h.tzmap_h = 0;
  TEST_ASSERT_FALSE(isValid(h));
}

static void test_offsets() {
  Header h = makeHeader();
  const size_t names = 32 + 64 + 16 + 128;
  TEST_ASSERT_EQUAL_UINT(32, dayOffset(h));
  TEST_ASSERT_EQUAL_UINT(32 + 8 * 4 * 2, nightOffset(h));
  TEST_ASSERT_EQUAL_UINT(32 + 64 + 4 * 2 * 2, cmapOffset(h));
  TEST_ASSERT_EQUAL_UINT(names, namesOffset(h));
  TEST_ASSERT_EQUAL_UINT(names + 3 * kNameRecordBytes, tzmapOffset(h));
  TEST_ASSERT_EQUAL_UINT(names + 3 * kNameRecordBytes + 8 * 4, tzRulesOffset(h));
  TEST_ASSERT_EQUAL_UINT(names + 3 * kNameRecordBytes + 32 + 2 * kTzRuleBytes, bodyTableOffset(h));
}

static void test_name_record_offset() {
  Header h = makeHeader();
  // 国番号 1 が先頭のレコード (0 は「国なし」)
  TEST_ASSERT_EQUAL_UINT(namesOffset(h), nameRecordOffset(h, 1));
  TEST_ASSERT_EQUAL_UINT(namesOffset(h) + 2 * kNameRecordBytes, nameRecordOffset(h, 3));
  TEST_ASSERT_EQUAL_UINT(kNameJaBytes + kNameEnBytes, kNameRecordBytes);
}

static void test_tz_rule_offset() {
  Header h = makeHeader();
  // タイムゾーン番号 1 が先頭 (0 は「不明」)
  TEST_ASSERT_EQUAL_UINT(tzRulesOffset(h), tzRuleOffset(h, 1));
  TEST_ASSERT_EQUAL_UINT(tzRulesOffset(h) + kTzRuleBytes, tzRuleOffset(h, 2));
}

static void test_body_table() {
  Header h = makeHeader();
  TEST_ASSERT_EQUAL_UINT(12, sizeof(BodyEntry));
  TEST_ASSERT_EQUAL_UINT(bodyTableOffset(h) + 8 * sizeof(BodyEntry), bodyDataOffset(h));
  h.body_count = 0;
  TEST_ASSERT_TRUE(isValid(h));  // 地球だけのデータも可
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_header_layout);
  RUN_TEST(test_valid);
  RUN_TEST(test_offsets);
  RUN_TEST(test_name_record_offset);
  RUN_TEST(test_tz_rule_offset);
  RUN_TEST(test_body_table);
  return UNITY_END();
}
