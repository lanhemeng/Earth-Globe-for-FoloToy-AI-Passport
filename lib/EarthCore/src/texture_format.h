#pragma once
// flash の "earth" パーティションに置く地球データのバイナリ形式。
// tools/make_earth_data.py と一致させること。
//   [Header 32 bytes]
//   [昼 RGB565 LE  day_w * day_h * 2]
//   [夜 RGB565 LE  night_w * night_h * 2]
//   [国番号マップ  cmap_w * cmap_h bytes (正距円筒図法, 0 = 国なし, 1..country_count)]
//   [国名表        country_count * kNameRecordBytes (国番号 1 から順。UTF-8, NUL 終端)]
//   [TZ 番号マップ tzmap_w * tzmap_h bytes (正距円筒図法, 0 = 不明, 1..tz_count)]
//   [TZ 表         tz_count * kTzRuleBytes (TZ 番号 1 から順。POSIX TZ 文字列, NUL 終端)]
//   [天体の目次    body_count * BodyEntry (月, 水星, ..., 海王星の順)]
//   [天体の画像    JPEG (baseline)。位置と大きさは目次に書く]
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace texfmt {

constexpr uint8_t kPartitionSubtype = 0x40;
constexpr const char* kPartitionLabel = "earth";
constexpr uint32_t kVersion = 4;

constexpr size_t kNameJaBytes = 96;
constexpr size_t kNameEnBytes = 64;
constexpr size_t kNameRecordBytes = kNameJaBytes + kNameEnBytes;  // [日本語名][英語名]
constexpr size_t kTzRuleBytes = 48;

struct Header {
  char magic[4];  // "EART"
  uint32_t version;
  uint16_t day_w, day_h;
  uint16_t night_w, night_h;
  uint16_t cmap_w, cmap_h;
  uint16_t country_count;
  uint16_t reserved;
  uint16_t tzmap_w, tzmap_h;
  uint16_t tz_count;
  uint16_t body_count;
};
static_assert(sizeof(Header) == 32, "Header must be 32 bytes");

inline bool isValid(const Header& h) {
  return std::memcmp(h.magic, "EART", 4) == 0 && h.version == kVersion && h.day_w && h.day_h &&
         h.night_w && h.night_h && h.cmap_w && h.cmap_h && h.country_count <= 255 && h.tzmap_w && h.tzmap_h &&
         h.tz_count <= 255;
}

inline size_t dayOffset(const Header&) { return sizeof(Header); }
inline size_t nightOffset(const Header& h) { return dayOffset(h) + size_t(h.day_w) * h.day_h * 2; }
inline size_t cmapOffset(const Header& h) {
  return nightOffset(h) + size_t(h.night_w) * h.night_h * 2;
}
inline size_t namesOffset(const Header& h) { return cmapOffset(h) + size_t(h.cmap_w) * h.cmap_h; }
inline size_t tzmapOffset(const Header& h) {
  return namesOffset(h) + size_t(h.country_count) * kNameRecordBytes;
}
inline size_t tzRulesOffset(const Header& h) {
  return tzmapOffset(h) + size_t(h.tzmap_w) * h.tzmap_h;
}
// 地球以外の天体の画像 1 枚分の目次。offset はパーティション先頭からのバイト位置。
struct BodyEntry {
  uint32_t offset;
  uint32_t size;
  uint16_t w, h;
};
static_assert(sizeof(BodyEntry) == 12, "BodyEntry must be 12 bytes");

inline size_t bodyTableOffset(const Header& h) {
  return tzRulesOffset(h) + size_t(h.tz_count) * kTzRuleBytes;
}
// 天体の画像の手前まで (固定長部分) の大きさ。
inline size_t bodyDataOffset(const Header& h) {
  return bodyTableOffset(h) + size_t(h.body_count) * sizeof(BodyEntry);
}
// country_id は 1..country_count。
inline size_t nameRecordOffset(const Header& h, uint8_t country_id) {
  return namesOffset(h) + size_t(country_id - 1) * kNameRecordBytes;
}

// tz_id は 1..tz_count。
inline size_t tzRuleOffset(const Header& h, uint8_t tz_id) {
  return tzRulesOffset(h) + size_t(tz_id - 1) * kTzRuleBytes;
}

}  // namespace texfmt
