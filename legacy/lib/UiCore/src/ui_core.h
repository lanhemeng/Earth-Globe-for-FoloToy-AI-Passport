#pragma once
// ハード非依存の UI ロジック。PC (native) でもテストできるよう Arduino 依存を持たない。
#include <cstdint>
#include <string>

namespace ui {

// Wi-Fi 参加用 QR コードの文字列 (WPA/WPA2)。SSID とパスワード中の \ ; , : " はエスケープする。
std::string wifiQrPayload(const std::string& ssid, const std::string& password);

// HTML のテキスト / 属性値として安全に埋め込めるようエスケープする。
std::string htmlEscape(const std::string& s);

// 経度から決める名目上の標準時差 (時間)。経度 15° ごと、-12..+12。
int nominalUtcOffsetHours(float lon_deg);

// "hh:mm:ss(UTC+x)" 形式の時刻表示。30 分・45 分単位の時差は "UTC+5:30" のように出す。
// unix_utc は UTC の UNIX 時刻、utc_offset_sec は UTC からの時差 (秒)。
std::string formatClock(int64_t unix_utc, int32_t utc_offset_sec);

// "YYYY-MM-DD" 形式の日付表示 (UTC+offset での日付)。utc_offset_sec は秒。
std::string formatDate(int64_t unix_utc, int32_t utc_offset_sec);

// POSIX TZ 文字列 (例: "EST5EDT,M3.2.0,M11.1.0") を解釈したもの。サマータイムのルールを含む。
struct PosixTz {
  struct Rule {
    char kind;          // 'M' = 月.週.曜日, 'J' = ユリウス日 (1..365, 閏日を数えない), 'n' = 0..365
    int month, week, wday, day;
    int32_t time_sec;   // その日の 0 時からの秒 (負や 24 時超もありうる)
  };
  int32_t std_offset_sec = 0;  // UTC からの時差 (東が正)
  bool has_dst = false;
  int32_t dst_offset_sec = 0;
  Rule start{}, end{};
};

bool parsePosixTz(const std::string& s, PosixTz& out);
// unix_utc 時点の UTC からの時差 (秒、東が正)。
int32_t utcOffsetSeconds(const PosixTz& tz, int64_t unix_utc);

// (x, y) で probe(x, y) が 0 以外ならその値。0 なら半径 radius px 以内を step px 間隔で調べ、
// 0 以外を返す最も近い点の値を返す。見つからなければ 0。
// 細い国 (日本など) を指でタップしやすくするための当たり判定の拡張に使う。
template <class Probe>
int nearestHit(int x, int y, int radius, int step, Probe probe) {
  const int direct = probe(x, y);
  if (direct) return direct;
  int best = 0, best_d2 = radius * radius + 1;
  for (int dy = -radius; dy <= radius; dy += step) {
    for (int dx = -radius; dx <= radius; dx += step) {
      const int d2 = dx * dx + dy * dy;
      if (d2 >= best_d2) continue;  // 半径外、またはより近い候補がある
      const int v = probe(x + dx, y + dy);
      if (v) {
        best = v;
        best_d2 = d2;
      }
    }
  }
  return best;
}

// 画面上のボタンの矩形。
struct Rect {
  int x, y, w, h;
};

// (px, py) が当たるボタンの番号。各ボタンを margin px 広げた範囲で判定し、
// 複数に当たるときは中心が最も近いボタンを選ぶ。どれにも当たらなければ -1。
int hitButton(const Rect* rects, int count, int px, int py, int margin);

// 指をほぼ動かさずに一定時間押し続けたことを検出する。
class LongPressDetector {
 public:
  LongPressDetector(uint32_t hold_ms, int move_tolerance_px)
      : hold_ms_(hold_ms), tolerance_(move_tolerance_px) {}

  // 毎フレーム呼ぶ。長押しが成立したフレームだけ true を返す (1 回の押下につき 1 回)。
  bool update(bool pressed, int x, int y, uint32_t now_ms);

 private:
  uint32_t hold_ms_;
  int tolerance_;
  bool tracking_ = false;
  bool canceled_ = false;
  int start_x_ = 0, start_y_ = 0;
  uint32_t start_ms_ = 0;
};

// ドラッグの軸固定。動き始めの方向で横 (東西) か縦 (南北) を決め、指を離すまで固定する。
class DragAxisLock {
 public:
  enum class Axis { None, Horizontal, Vertical };
  explicit DragAxisLock(int decide_px) : decide_px_(decide_px) {}

  // 毎フレーム呼ぶ。固定した軸以外の成分を 0 にした移動量を out_dx/out_dy に返す。
  // 軸が決まるまでは 0 を返す。
  void update(bool pressed, int dx, int dy, int& out_dx, int& out_dy);
  Axis axis() const { return axis_; }

 private:
  int decide_px_;
  Axis axis_ = Axis::None;
  int sum_x_ = 0, sum_y_ = 0;
};

}  // namespace ui
