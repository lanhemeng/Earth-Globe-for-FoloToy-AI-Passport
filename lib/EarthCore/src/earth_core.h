#pragma once
// ハード非依存の地球描画ロジック。PC (native) でもテストできるよう Arduino 依存を持たない。
#include <cstdint>

namespace earth {

struct Vec3 {
  float x, y, z;
};

struct LatLon {
  double lat_deg;
  double lon_deg;  // -180..180, 東経が正
};

// ---- solar ----
// UNIX 時刻 (UTC 秒) における太陽直下点。
LatLon subsolarPoint(int64_t unix_utc_seconds);

// 緯度経度 → 単位ベクトル。x: (0N,0E), y: (0N,90E), z: 北極。
Vec3 latLonToVec(float lat_deg, float lon_deg);

// ---- globe ----
// 誤差 1e-4 rad 未満の高速 atan2。
float fastAtan2(float y, float x);

class GlobeView {
 public:
  GlobeView();
  // 画面中心に来る地点を指定する。
  void setCenter(float lat_deg, float lon_deg);
  float centerLat() const { return lat_deg_; }
  float centerLon() const { return lon_deg_; }

  // 正規化画面座標 (nx: 右が正, ny: 上が正, 半径 1 の円内) → 球面上の点 (世界座標)。
  // 円外なら false。
  bool screenToWorld(float nx, float ny, Vec3& out) const;

  // 視点基底 (east, north, forward)。行単位の高速描画で使う。
  const Vec3& east() const { return e_; }
  const Vec3& north() const { return n_; }
  const Vec3& forward() const { return f_; }

 private:
  float lat_deg_, lon_deg_;
  Vec3 e_, n_, f_;
};

// 世界座標 → 正距円筒テクスチャの UV。u: 0 = 経度 -180, v: 0 = 北極。範囲 [0,1)。
void worldToUV(const Vec3& w, float& u, float& v);

// ---- geometry table ----
// テクスチャ座標を 16bit 固定小数点で表す。u16: 0 = 経度 -180° (1 周 = 65536)、v16: 0 = 北極。
// テーブルの 1 要素は (u_rel16 | v16 << 16)。u_rel16 は画面中心の経度からの相対値なので、
// 中心経度の u16 を足すだけで横回転できる (16bit の桁あふれで経度が自然にラップする)。
constexpr uint32_t kOutside = 0xFFFFFFFFu;

uint16_t lonToU16(float lon_deg);

// view の中心緯度における正規化画面座標 (nx, ny) の要素。中心経度は無視する。円外は kOutside。
uint32_t geoEntry(const GlobeView& view, float nx, float ny);

// ---- shading ----
// sun_dot = 地表法線と太陽方向の内積 (= 太陽高度の sin)。
// 戻り値は昼テクスチャの重み 0..255。薄明帯でなめらかに変化する。
uint8_t dayWeight(float sun_dot);

// RGB565 の昼色と夜色を day_w (0..255) で合成する。
uint16_t blend565(uint16_t day, uint16_t night, uint8_t day_w);

}  // namespace earth
