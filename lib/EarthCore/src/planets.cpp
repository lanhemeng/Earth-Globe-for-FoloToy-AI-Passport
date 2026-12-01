#include "planets.h"

#include <cmath>

namespace earth {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg = kPi / 180.0;

struct V3 {
  double x, y, z;
};
V3 operator*(const V3& a, double s) { return {a.x * s, a.y * s, a.z * s}; }
V3 operator+(const V3& a, const V3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(const V3& a, const V3& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// JPL "Approximate Positions of the Planets" (E.M. Standish) Table 1 (1800-2050 AD)。
// a [au], e, I, L, 近日点経度 ϖ, 昇交点経度 Ω [deg] と、それぞれの 1 世紀あたりの変化量。
struct Elements {
  double a, da, e, de, i, di, l, dl, w, dw, o, dov;
};
const Elements kMercury = {0.38709927, 0.00000037, 0.20563593, 0.00001906, 7.00497902,
                           -0.00594749, 252.25032350, 149472.67411175, 77.45779628,
                           0.16047689, 48.33076593, -0.12534081};
const Elements kVenus = {0.72333566, 0.00000390, 0.00677672, -0.00004107, 3.39467605,
                         -0.00078890, 181.97909950, 58517.81538729, 131.60246718,
                         0.00268329, 76.67984255, -0.27769418};
const Elements kEarthMoonBary = {1.00000261, 0.00000562, 0.01671123, -0.00004392, -0.00001531,
                                 -0.01294668, 100.46457166, 35999.37244981, 102.93768193,
                                 0.32327364, 0.0, 0.0};
const Elements kMars = {1.52371034, 0.00001847, 0.09339410, 0.00007882, 1.84969142,
                        -0.00813131, -4.55343205, 19140.30268499, -23.94362959,
                        0.44441088, 49.55953891, -0.29257343};
const Elements kJupiter = {5.20288700, -0.00011607, 0.04838624, -0.00013253, 1.30439695,
                           -0.00183714, 34.39644051, 3034.74612775, 14.72847983,
                           0.21252668, 100.47390909, 0.20469106};
const Elements kSaturn = {9.53667594, -0.00125060, 0.05386179, -0.00050991, 2.48599187,
                          0.00193609, 49.95424423, 1222.49362201, 92.59887831,
                          -0.41897216, 113.66242448, -0.28867794};
const Elements kUranus = {19.18916464, -0.00196176, 0.04725744, -0.00004397, 0.77263783,
                          -0.00242939, 313.23810451, 428.48202785, 170.95427630,
                          0.40805281, 74.01692503, 0.04240589};
const Elements kNeptune = {30.06992276, 0.00026291, 0.00859048, 0.00005105, 1.77004347,
                           0.00035372, -55.12002969, 218.45945325, 44.96476227,
                           -0.32241464, 131.78422574, -0.00508664};

// 日心位置 (J2000 赤道座標 = ICRF 相当)。t は J2000 からのユリウス世紀。
V3 heliocentric(const Elements& el, double t) {
  const double a = el.a + el.da * t;
  const double e = el.e + el.de * t;
  const double i = (el.i + el.di * t) * kDeg;
  const double l = el.l + el.dl * t;
  const double w = el.w + el.dw * t;  // 近日点経度
  const double o = (el.o + el.dov * t) * kDeg;
  const double om = w * kDeg - o;  // 近日点引数
  double m = std::fmod(l - w, 360.0);
  if (m > 180.0) m -= 360.0;
  if (m < -180.0) m += 360.0;
  m *= kDeg;
  double ea = m + e * std::sin(m);  // ケプラー方程式をニュートン法で解く
  for (int k = 0; k < 8; ++k) ea -= (ea - e * std::sin(ea) - m) / (1.0 - e * std::cos(ea));
  const double xp = a * (std::cos(ea) - e);
  const double yp = a * std::sqrt(1.0 - e * e) * std::sin(ea);
  const double co = std::cos(om), so = std::sin(om), cO = std::cos(o), sO = std::sin(o);
  const double ci = std::cos(i), si = std::sin(i);
  const double x = (co * cO - so * sO * ci) * xp + (-so * cO - co * sO * ci) * yp;
  const double y = (co * sO + so * cO * ci) * xp + (-so * sO + co * cO * ci) * yp;
  const double z = (so * si) * xp + (co * si) * yp;
  const double eps = 23.43928 * kDeg;  // 黄道 → 赤道
  return {x, y * std::cos(eps) - z * std::sin(eps), y * std::sin(eps) + z * std::cos(eps)};
}

// IAU (WGCCRE) の回転モデル: 北極の赤経 α0・赤緯 δ0 と本初子午線の角度 W [deg]。
// d は J2000 からの日数、t はユリウス世紀。
struct Orientation {
  double ra, dec, w;
};

Orientation orientation(Body body, double d, double t) {
  switch (body) {
    case Body::Moon: {
      auto e = [d](double a, double b) { return (a + b * d) * kDeg; };
      const double e1 = e(125.045, -0.0529921), e2 = e(250.089, -0.1059842),
                   e3 = e(260.008, 13.0120009), e4 = e(176.625, 13.3407154),
                   e5 = e(357.529, 0.9856003), e6 = e(311.589, 26.4057084),
                   e7 = e(134.963, 13.0649930), e8 = e(276.617, 0.3287146),
                   e9 = e(34.226, 1.7484877), e10 = e(15.134, -0.1589763),
                   e11 = e(119.743, 0.0036096), e12 = e(239.961, 0.1643573),
                   e13 = e(25.053, 12.9590088);
      using std::cos;
      using std::sin;
      return {269.9949 + 0.0031 * t - 3.8787 * sin(e1) - 0.1204 * sin(e2) + 0.0700 * sin(e3) -
                  0.0172 * sin(e4) + 0.0072 * sin(e6) - 0.0052 * sin(e10) + 0.0043 * sin(e13),
              66.5392 + 0.0130 * t + 1.5419 * cos(e1) + 0.0239 * cos(e2) - 0.0278 * cos(e3) +
                  0.0068 * cos(e4) - 0.0029 * cos(e6) + 0.0009 * cos(e7) + 0.0008 * cos(e10) -
                  0.0009 * cos(e13),
              38.3213 + 13.17635815 * d - 1.4e-12 * d * d + 3.5610 * sin(e1) + 0.1208 * sin(e2) -
                  0.0642 * sin(e3) + 0.0158 * sin(e4) + 0.0252 * sin(e5) - 0.0066 * sin(e6) -
                  0.0047 * sin(e7) - 0.0046 * sin(e8) + 0.0028 * sin(e9) + 0.0052 * sin(e10) +
                  0.0040 * sin(e11) + 0.0019 * sin(e12) - 0.0044 * sin(e13)};
    }
    case Body::Mercury:
      return {281.0103 - 0.0328 * t, 61.4155 - 0.0049 * t, 329.5988 + 6.1385108 * d};
    case Body::Venus:
      return {272.76, 67.16, 160.20 - 1.4813688 * d};
    case Body::Mars:
      return {317.68143 - 0.1061 * t, 52.88650 - 0.0609 * t, 176.630 + 350.89198226 * d};
    case Body::Jupiter:
      return {268.056595 - 0.006499 * t, 64.495303 + 0.002413 * t, 284.95 + 870.5360000 * d};
    case Body::Saturn:
      return {40.589 - 0.036 * t, 83.537 - 0.004 * t, 38.90 + 810.7939024 * d};
    case Body::Uranus:
      return {257.311, -15.175, 203.81 - 501.1600928 * d};
    case Body::Neptune: {
      const double n = (357.85 + 52.316 * t) * kDeg;
      return {299.36 + 0.70 * std::sin(n), 43.46 - 0.51 * std::cos(n),
              249.978 + 541.1397757 * d - 0.48 * std::sin(n)};
    }
    case Body::Earth:
      break;
  }
  return {0, 90, 0};
}

const Elements& elementsOf(Body body) {
  switch (body) {
    case Body::Mercury: return kMercury;
    case Body::Venus: return kVenus;
    case Body::Mars: return kMars;
    case Body::Jupiter: return kJupiter;
    case Body::Saturn: return kSaturn;
    case Body::Uranus: return kUranus;
    case Body::Neptune: return kNeptune;
    default: return kEarthMoonBary;  // 月から見た太陽の方向は地球から見た方向で近似する
  }
}

}  // namespace

LatLon subsolarPointOn(Body body, int64_t unix_utc) {
  if (body == Body::Earth) return subsolarPoint(unix_utc);
  const double d = unix_utc / 86400.0 + 2440587.5 - 2451545.0;
  const double t = d / 36525.0;

  const V3 r = heliocentric(elementsOf(body), t);
  const double rn = std::sqrt(dot(r, r));
  const V3 sun = r * (-1.0 / rn);  // 天体から見た太陽の方向

  // 天体固定座標の基底: 北極 p、本初子午線の方向 x、y = p × x。
  const Orientation o = orientation(body, d, t);
  const double ra = o.ra * kDeg, dec = o.dec * kDeg, w = o.w * kDeg;
  const V3 p{std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec)};
  const V3 node{-std::sin(ra), std::cos(ra), 0.0};  // 天体の赤道と ICRF 赤道の交点 (昇交点)
  const V3 x = node * std::cos(w) + cross(p, node) * std::sin(w);
  const V3 y = cross(p, x);

  const double lat = std::asin(dot(sun, p)) / kDeg;
  const double lon = std::atan2(dot(sun, y), dot(sun, x)) / kDeg;
  return {lat, lon};
}

}  // namespace earth
