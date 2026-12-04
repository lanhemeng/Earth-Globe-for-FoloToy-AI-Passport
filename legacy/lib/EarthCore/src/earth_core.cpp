#include "earth_core.h"

#include <cmath>
#include <cstring>

namespace earth {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;

double wrap360(double a) {
  a = std::fmod(a, 360.0);
  return a < 0 ? a + 360.0 : a;
}

double wrap180(double a) {
  a = wrap360(a);
  return a >= 180.0 ? a - 360.0 : a;
}
}  // namespace

// NOAA Solar Calculator の近似式 (Jean Meeus "Astronomical Algorithms" ベース)。
LatLon subsolarPoint(int64_t unix_utc_seconds) {
  const double jd = unix_utc_seconds / 86400.0 + 2440587.5;
  const double t = (jd - 2451545.0) / 36525.0;

  const double l0 = wrap360(280.46646 + t * (36000.76983 + t * 0.0003032));
  const double m = 357.52911 + t * (35999.05029 - 0.0001537 * t);
  const double e = 0.016708634 - t * (0.000042037 + 0.0000001267 * t);
  const double c = std::sin(m * kDeg) * (1.914602 - t * (0.004817 + 0.000014 * t)) +
                   std::sin(2 * m * kDeg) * (0.019993 - 0.000101 * t) +
                   std::sin(3 * m * kDeg) * 0.000289;
  const double omega = 125.04 - 1934.136 * t;
  const double lambda = l0 + c - 0.00569 - 0.00478 * std::sin(omega * kDeg);
  const double eps0 =
      23.0 + (26.0 + (21.448 - t * (46.815 + t * (0.00059 - t * 0.001813))) / 60.0) / 60.0;
  const double eps = eps0 + 0.00256 * std::cos(omega * kDeg);

  const double decl = std::asin(std::sin(eps * kDeg) * std::sin(lambda * kDeg)) / kDeg;

  const double y = std::pow(std::tan(eps * kDeg / 2), 2);
  const double l0r = l0 * kDeg, mr = m * kDeg;
  const double eot_min =
      4.0 / kDeg *
      (y * std::sin(2 * l0r) - 2 * e * std::sin(mr) + 4 * e * y * std::sin(mr) * std::cos(2 * l0r) -
       0.5 * y * y * std::sin(4 * l0r) - 1.25 * e * e * std::sin(2 * mr));

  int64_t sec_of_day = unix_utc_seconds % 86400;
  if (sec_of_day < 0) sec_of_day += 86400;
  const double utc_min = sec_of_day / 60.0;
  // 地方真太陽時 = UTC + 4*経度 + 均時差 = 正午 (720 分) となる経度。
  const double lon = (720.0 - utc_min - eot_min) / 4.0;

  return {decl, wrap180(lon)};
}

Vec3 latLonToVec(float lat_deg, float lon_deg) {
  const float la = lat_deg * static_cast<float>(kDeg);
  const float lo = lon_deg * static_cast<float>(kDeg);
  const float cl = std::cos(la);
  return {cl * std::cos(lo), cl * std::sin(lo), std::sin(la)};
}

namespace {
// 正の x の逆数。ESP32-S3 の FPU は除算命令を持たずソフトウェア除算が遅いため、
// ビット演算の初期値 + ニュートン法 3 回 (乗算のみ) で求める。相対誤差 ~1e-7。
inline float fastRecip(float x) {
  uint32_t i;
  std::memcpy(&i, &x, sizeof(i));
  i = 0x7EF311C7u - i;
  float r;
  std::memcpy(&r, &i, sizeof(r));
  r = r * (2.0f - x * r);
  r = r * (2.0f - x * r);
  r = r * (2.0f - x * r);
  return r;
}
}  // namespace

float fastAtan2(float y, float x) {
  const float ax = std::fabs(x), ay = std::fabs(y);
  const float mx = ax > ay ? ax : ay;
  if (mx == 0.0f) return 0.0f;
  const float mn = ax > ay ? ay : ax;
  const float a = mn * fastRecip(mx);
  const float s = a * a;
  // [0,1] での atan の minimax 多項式 (最大誤差 ~1e-5 rad)。
  float r = ((((-0.0117212f * s + 0.05265332f) * s - 0.11643287f) * s + 0.19354346f) * s -
             0.33262347f) * s + 0.99997726f;
  r *= a;
  if (ay > ax) r = 1.57079637f - r;
  if (x < 0) r = 3.14159274f - r;
  if (y < 0) r = -r;
  return r;
}

GlobeView::GlobeView() { setCenter(0, 0); }

void GlobeView::setCenter(float lat_deg, float lon_deg) {
  if (lat_deg > 90) lat_deg = 90;
  if (lat_deg < -90) lat_deg = -90;
  lat_deg_ = lat_deg;
  lon_deg_ = static_cast<float>(wrap180(lon_deg));
  const float la = lat_deg_ * static_cast<float>(kDeg);
  const float lo = lon_deg_ * static_cast<float>(kDeg);
  const float sla = std::sin(la), cla = std::cos(la);
  const float slo = std::sin(lo), clo = std::cos(lo);
  f_ = {cla * clo, cla * slo, sla};
  e_ = {-slo, clo, 0};
  n_ = {-sla * clo, -sla * slo, cla};
}

bool GlobeView::screenToWorld(float nx, float ny, Vec3& out) const {
  const float r2 = nx * nx + ny * ny;
  if (r2 > 1.0f) return false;
  const float nz = std::sqrt(1.0f - r2);
  out.x = nx * e_.x + ny * n_.x + nz * f_.x;
  out.y = nx * e_.y + ny * n_.y + nz * f_.y;
  out.z = nx * e_.z + ny * n_.z + nz * f_.z;
  return true;
}

void worldToUV(const Vec3& w, float& u, float& v) {
  constexpr float kInvTwoPi = static_cast<float>(1.0 / (2 * kPi));
  constexpr float kInvPi = static_cast<float>(1.0 / kPi);
  const float lon = fastAtan2(w.y, w.x);                                // -pi..pi
  const float lat = fastAtan2(w.z, std::sqrt(w.x * w.x + w.y * w.y));  // -pi/2..pi/2
  u = lon * kInvTwoPi + 0.5f;
  v = 0.5f - lat * kInvPi;
  if (u >= 1.0f) u -= 1.0f;
  if (u < 0.0f) u = 0.0f;
  if (v >= 1.0f) v = 0.99999f;
  if (v < 0.0f) v = 0.0f;
}

uint8_t dayWeight(float sun_dot) {
  // 太陽高度 約 -6° (sin=-0.1) で完全に夜、約 +3° (sin=0.05) で完全に昼。
  constexpr float kNight = -0.10f, kDay = 0.05f;
  if (sun_dot <= kNight) return 0;
  if (sun_dot >= kDay) return 255;
  const float t = (sun_dot - kNight) / (kDay - kNight);
  const float s = t * t * (3.0f - 2.0f * t);
  return static_cast<uint8_t>(s * 255.0f + 0.5f);
}

uint16_t blend565(uint16_t day, uint16_t night, uint8_t day_w) {
  if (day_w == 255) return day;
  if (day_w == 0) return night;
  const uint32_t w = day_w, iw = 255 - day_w;
  const uint32_t r = (((day >> 11) & 0x1F) * w + ((night >> 11) & 0x1F) * iw + 127) / 255;
  const uint32_t g = (((day >> 5) & 0x3F) * w + ((night >> 5) & 0x3F) * iw + 127) / 255;
  const uint32_t b = ((day & 0x1F) * w + (night & 0x1F) * iw + 127) / 255;
  return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

}  // namespace earth

namespace earth {

uint16_t lonToU16(float lon_deg) {
  const double u = (wrap180(lon_deg) + 180.0) / 360.0 * 65536.0;
  return static_cast<uint16_t>(static_cast<uint32_t>(u + 0.5) & 0xFFFF);
}

uint32_t geoEntry(const GlobeView& view, float nx, float ny) {
  const float r2 = nx * nx + ny * ny;
  if (r2 > 1.0f) return kOutside;
  const float nz = std::sqrt(1.0f - r2);
  // 中心経度 0 の視点基底で計算する: east=(0,1,0), north=(-s,0,c), forward=(c,0,s)。
  // 描画のたびに呼ばれるホットパスなので GlobeView::screenToWorld を通さず展開している。
  const float s = view.forward().z, c = view.north().z;  // sin, cos(中心緯度)
  const float wx = -ny * s + nz * c;
  const float wy = nx;
  const float wz = ny * c + nz * s;
  constexpr float kTo16 = static_cast<float>(65536.0 / (2 * kPi));
  const float lon = fastAtan2(wy, wx);                         // 中心からの相対経度
  const float lat = fastAtan2(wz, std::sqrt(wx * wx + wy * wy));
  const uint16_t u_rel = static_cast<uint16_t>(static_cast<int32_t>(std::lround(lon * kTo16)));
  int32_t v16 = static_cast<int32_t>(32768.0f - lat * 2.0f * kTo16 + 0.5f);
  if (v16 < 0) v16 = 0;
  if (v16 > 0xFFFE) v16 = 0xFFFE;  // kOutside と衝突させない
  return u_rel | (static_cast<uint32_t>(v16) << 16);
}

}  // namespace earth
