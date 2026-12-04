#include <unity.h>
#include <cmath>
#include <cstdio>
#include "planets.h"

using namespace earth;

void setUp() {}
void tearDown() {}

struct Truth {
  Body body;
  int64_t unix;  // 地球から見た時刻から光の到達時間を引いた、天体側の時刻
  double lon, lat;
};

// JPL Horizons (quantity 15) の太陽直下点。経度は東経を正、緯度は惑星中心緯度に換算済み。
// (tools/horizons_truth.py で生成)
static const Truth kTruth[] = {
  {Body::Moon, 1706205240 - 1, 3.15, -1.53},  // 2024-01-25 17:54 UTC (満月)
  {Body::Moon, 1780272000 - 1, -7.07, 1.58},  // 2026-06-01 00:00 UTC
  {Body::Mercury, 1706205240 - 609, 116.76, -0.02},
  {Body::Mercury, 1780272000 - 550, 174.44, 0.03},
  {Body::Venus, 1706205240 - 663, -55.26, -0.54},
  {Body::Venus, 1780272000 - 627, 67.67, -2.59},
  {Body::Mars, 1706205240 - 1168, -68.91, -3.20},
  {Body::Mars, 1780272000 - 1090, -164.74, -23.10},
  {Body::Jupiter, 1706205240 - 2429, -97.15, 3.12},
  {Body::Jupiter, 1780272000 - 2971, -8.68, 0.85},
  {Body::Saturn, 1706205240 - 5272, -116.90, 6.78},
  {Body::Saturn, 1780272000 - 4973, 9.21, -5.84},
  {Body::Uranus, 1706205240 - 9656, -69.34, 62.94},
  {Body::Uranus, 1780272000 - 10212, 78.35, 72.00},
  {Body::Neptune, 1706205240 - 15230, -71.43, -21.00},
  {Body::Neptune, 1780272000 - 15105, 78.64, -19.20},
};

static double lonDiff(double a, double b) {
  double d = std::fmod(a - b + 540.0, 360.0) - 180.0;
  return std::fabs(d);
}

static void check(const Truth& t) {
  const LatLon p = subsolarPointOn(t.body, t.unix);
  char msg[96];
  std::snprintf(msg, sizeof(msg), "body=%d got lon=%.2f lat=%.2f want lon=%.2f lat=%.2f",
                static_cast<int>(t.body), p.lon_deg, p.lat_deg, t.lon, t.lat);
  TEST_ASSERT_TRUE_MESSAGE(lonDiff(p.lon_deg, t.lon) < 1.5, msg);
  TEST_ASSERT_TRUE_MESSAGE(std::fabs(p.lat_deg - t.lat) < 0.5, msg);
}

static void test_moon() { check(kTruth[0]); check(kTruth[1]); }
static void test_mercury() { check(kTruth[2]); check(kTruth[3]); }
static void test_venus() { check(kTruth[4]); check(kTruth[5]); }
static void test_mars() { check(kTruth[6]); check(kTruth[7]); }
static void test_jupiter() { check(kTruth[8]); check(kTruth[9]); }
static void test_saturn() { check(kTruth[10]); check(kTruth[11]); }
static void test_uranus() { check(kTruth[12]); check(kTruth[13]); }
static void test_neptune() { check(kTruth[14]); check(kTruth[15]); }

static void test_earth_matches_existing_solar_model() {
  const LatLon a = subsolarPointOn(Body::Earth, 1718916660);
  const LatLon b = subsolarPoint(1718916660);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, b.lat_deg, a.lat_deg);
  TEST_ASSERT_DOUBLE_WITHIN(1e-9, b.lon_deg, a.lon_deg);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_moon);
  RUN_TEST(test_mercury);
  RUN_TEST(test_venus);
  RUN_TEST(test_mars);
  RUN_TEST(test_jupiter);
  RUN_TEST(test_saturn);
  RUN_TEST(test_uranus);
  RUN_TEST(test_neptune);
  RUN_TEST(test_earth_matches_existing_solar_model);
  return UNITY_END();
}
