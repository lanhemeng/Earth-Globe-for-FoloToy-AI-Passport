#include "ui_core.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ui {

namespace {
std::string qrEscape(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    if (c == '\\' || c == ';' || c == ',' || c == ':' || c == '"') out += '\\';
    out += c;
  }
  return out;
}
}  // namespace

std::string wifiQrPayload(const std::string& ssid, const std::string& password) {
  return "WIFI:T:WPA;S:" + qrEscape(ssid) + ";P:" + qrEscape(password) + ";;";
}

std::string htmlEscape(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += c;
    }
  }
  return out;
}

bool LongPressDetector::update(bool pressed, int x, int y, uint32_t now_ms) {
  if (!pressed) {
    tracking_ = false;
    return false;
  }
  if (!tracking_) {
    tracking_ = true;
    canceled_ = false;
    start_x_ = x;
    start_y_ = y;
    start_ms_ = now_ms;
    return false;
  }
  if (canceled_) return false;
  if (std::abs(x - start_x_) > tolerance_ || std::abs(y - start_y_) > tolerance_) {
    canceled_ = true;
    return false;
  }
  if (now_ms - start_ms_ >= hold_ms_) {
    canceled_ = true;  // 同じ押下で再発火させない
    return true;
  }
  return false;
}

int nominalUtcOffsetHours(float lon_deg) {
  float lon = std::fmod(lon_deg, 360.0f);
  if (lon >= 180.0f) lon -= 360.0f;
  if (lon < -180.0f) lon += 360.0f;
  const int h = static_cast<int>(std::lround(lon / 15.0f));
  return h > 12 ? 12 : (h < -12 ? -12 : h);
}

namespace {

// 1970-01-01 からの日数 ⇔ 年月日 (Howard Hinnant の days_from_civil / civil_from_days)。
int64_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const int64_t yoe = y - era * 400;
  const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

void civilFromDays(int64_t days, int& y, int& m, int& d) {
  days += 719468;
  const int64_t era = (days >= 0 ? days : days - 146096) / 146097;
  const int64_t doe = days - era * 146097;
  const int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const int64_t mp = (5 * doy + 2) / 153;
  d = static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
  m = static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
  y = static_cast<int>(yoe + era * 400 + (m <= 2 ? 1 : 0));
}

int64_t floorDiv(int64_t a, int64_t b) { return a / b - ((a % b != 0) && ((a < 0) != (b < 0))); }

bool isLeap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

const int kDaysInMonth[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

// ---- POSIX TZ の字句解析 ----
struct Cursor {
  const std::string& s;
  size_t i = 0;
  bool end() const { return i >= s.size(); }
  char peek() const { return end() ? '\0' : s[i]; }
};

bool parseName(Cursor& c) {
  if (c.peek() == '<') {
    const size_t close = c.s.find('>', c.i);
    if (close == std::string::npos || close - c.i < 2) return false;
    c.i = close + 1;
    return true;
  }
  const size_t start = c.i;
  while (!c.end() && std::isalpha(static_cast<unsigned char>(c.peek()))) ++c.i;
  return c.i - start >= 3;
}

bool parseNumber(Cursor& c, int& out) {
  if (!std::isdigit(static_cast<unsigned char>(c.peek()))) return false;
  out = 0;
  while (std::isdigit(static_cast<unsigned char>(c.peek()))) out = out * 10 + (c.s[c.i++] - '0');
  return true;
}

// [+-]hh[:mm[:ss]] → 秒
bool parseHms(Cursor& c, int32_t& out) {
  int sign = 1;
  if (c.peek() == '+' || c.peek() == '-') sign = c.s[c.i++] == '-' ? -1 : 1;
  int h, m = 0, sec = 0;
  if (!parseNumber(c, h)) return false;
  if (c.peek() == ':') {
    ++c.i;
    if (!parseNumber(c, m)) return false;
    if (c.peek() == ':') {
      ++c.i;
      if (!parseNumber(c, sec)) return false;
    }
  }
  out = sign * (h * 3600 + m * 60 + sec);
  return true;
}

bool parseRule(Cursor& c, PosixTz::Rule& r) {
  r = {};
  r.time_sec = 7200;  // 省略時は 02:00
  if (c.peek() == 'M') {
    ++c.i;
    r.kind = 'M';
    if (!parseNumber(c, r.month) || c.peek() != '.') return false;
    ++c.i;
    if (!parseNumber(c, r.week) || c.peek() != '.') return false;
    ++c.i;
    if (!parseNumber(c, r.wday)) return false;
    if (r.month < 1 || r.month > 12 || r.week < 1 || r.week > 5 || r.wday > 6) return false;
  } else if (c.peek() == 'J') {
    ++c.i;
    r.kind = 'J';
    if (!parseNumber(c, r.day) || r.day < 1 || r.day > 365) return false;
  } else {
    r.kind = 'n';
    if (!parseNumber(c, r.day) || r.day > 365) return false;
  }
  if (c.peek() == '/') {
    ++c.i;
    if (!parseHms(c, r.time_sec)) return false;
  }
  return true;
}

// ルールが示す、その年の切り替え時刻 (地方時、1970 からの秒)。
int64_t ruleLocalSeconds(const PosixTz::Rule& r, int year) {
  const int64_t jan1 = daysFromCivil(year, 1, 1);
  int64_t day;
  if (r.kind == 'M') {
    const int64_t first = daysFromCivil(year, r.month, 1);
    const int wd_first = static_cast<int>(((first % 7) + 11) % 7);  // 1970-01-01 は木曜 (4)
    day = first + (r.wday - wd_first + 7) % 7 + (r.week - 1) * 7;
    const int dim = kDaysInMonth[r.month - 1] + (r.month == 2 && isLeap(year) ? 1 : 0);
    while (day >= first + dim) day -= 7;  // 第 5 週 = 最終週
  } else if (r.kind == 'J') {
    day = jan1 + r.day - 1 + (isLeap(year) && r.day >= 60 ? 1 : 0);
  } else {
    day = jan1 + r.day;
  }
  return day * 86400 + r.time_sec;
}

std::string offsetLabel(int32_t offset_sec) {
  const char sign = offset_sec < 0 ? '-' : '+';
  const int32_t a = offset_sec < 0 ? -offset_sec : offset_sec;
  char buf[16];
  if (a % 3600 == 0) {
    std::snprintf(buf, sizeof(buf), "UTC%c%d", sign, static_cast<int>(a / 3600));
  } else {
    std::snprintf(buf, sizeof(buf), "UTC%c%d:%02d", sign, static_cast<int>(a / 3600),
                  static_cast<int>(a / 60 % 60));
  }
  return buf;
}

}  // namespace

std::string formatClock(int64_t unix_utc, int32_t utc_offset_sec) {
  int64_t sec = (unix_utc + utc_offset_sec) % 86400;
  if (sec < 0) sec += 86400;
  char buf[24];
  std::snprintf(buf, sizeof(buf), "%02d:%02d:%02d", static_cast<int>(sec / 3600),
                static_cast<int>(sec / 60 % 60), static_cast<int>(sec % 60));
  return std::string(buf) + "(" + offsetLabel(utc_offset_sec) + ")";
}

std::string formatDate(int64_t unix_utc, int32_t utc_offset_sec) {
  int y, m, d;
  civilFromDays(floorDiv(unix_utc + utc_offset_sec, 86400), y, m, d);
  char buf[16];
  std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", y, m, d);
  return buf;
}

bool parsePosixTz(const std::string& s, PosixTz& out) {
  out = PosixTz{};
  Cursor c{s};
  int32_t v;
  if (!parseName(c) || !parseHms(c, v)) return false;
  out.std_offset_sec = -v;  // POSIX は西が正なので反転する
  if (c.end()) return true;
  if (!parseName(c)) return false;
  out.has_dst = true;
  out.dst_offset_sec = out.std_offset_sec + 3600;
  if (c.peek() != ',' && !c.end()) {
    if (!parseHms(c, v)) return false;
    out.dst_offset_sec = -v;
  }
  if (c.end()) {  // ルール省略時は米国式
    out.start = {'M', 3, 2, 0, 0, 7200};
    out.end = {'M', 11, 1, 0, 0, 7200};
    return true;
  }
  if (c.peek() != ',') return false;
  ++c.i;
  if (!parseRule(c, out.start) || c.peek() != ',') return false;
  ++c.i;
  if (!parseRule(c, out.end)) return false;
  return c.end();
}

int32_t utcOffsetSeconds(const PosixTz& tz, int64_t unix_utc) {
  if (!tz.has_dst) return tz.std_offset_sec;
  int year, m, d;
  civilFromDays(floorDiv(unix_utc + tz.std_offset_sec, 86400), year, m, d);
  // 開始時刻は標準時、終了時刻はサマータイムでの地方時で書かれている。
  const int64_t start = ruleLocalSeconds(tz.start, year) - tz.std_offset_sec;
  const int64_t end = ruleLocalSeconds(tz.end, year) - tz.dst_offset_sec;
  const bool dst = start < end ? (unix_utc >= start && unix_utc < end)    // 北半球
                               : (unix_utc < end || unix_utc >= start);  // 南半球
  return dst ? tz.dst_offset_sec : tz.std_offset_sec;
}

int hitButton(const Rect* rects, int count, int px, int py, int margin) {
  int best = -1, best_d2 = 0;
  for (int i = 0; i < count; ++i) {
    const Rect& r = rects[i];
    // ボタンの矩形までの距離 (中なら 0)。margin 以内なら候補とし、最も近いものを選ぶ。
    const int dx = px < r.x ? r.x - px : (px >= r.x + r.w ? px - (r.x + r.w - 1) : 0);
    const int dy = py < r.y ? r.y - py : (py >= r.y + r.h ? py - (r.y + r.h - 1) : 0);
    if (dx > margin || dy > margin) continue;
    const int d2 = dx * dx + dy * dy;
    if (best < 0 || d2 < best_d2) {
      best = i;
      best_d2 = d2;
    }
  }
  return best;
}

void DragAxisLock::update(bool pressed, int dx, int dy, int& out_dx, int& out_dy) {
  out_dx = out_dy = 0;
  if (!pressed) {
    axis_ = Axis::None;
    sum_x_ = sum_y_ = 0;
    return;
  }
  if (axis_ == Axis::None) {
    sum_x_ += dx;
    sum_y_ += dy;
    const int ax = std::abs(sum_x_), ay = std::abs(sum_y_);
    if (ax < decide_px_ && ay < decide_px_) return;
    axis_ = ax >= ay ? Axis::Horizontal : Axis::Vertical;
  }
  if (axis_ == Axis::Horizontal) {
    out_dx = dx;
  } else {
    out_dy = dy;
  }
}

}  // namespace ui
