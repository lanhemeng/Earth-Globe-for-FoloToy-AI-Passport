#include "earth_planets.h"

#include <math.h>
#include <stddef.h>

#define PLANET_PI 3.14159265358979323846
#define PLANET_DEG (PLANET_PI / 180.0)

typedef struct {
    double x, y, z;
} v3_t;

static v3_t v3_scale(v3_t a, double s)
{
    return (v3_t){ a.x * s, a.y * s, a.z * s };
}

static v3_t v3_add(v3_t a, v3_t b)
{
    return (v3_t){ a.x + b.x, a.y + b.y, a.z + b.z };
}

static double v3_dot(v3_t a, v3_t b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static v3_t v3_cross(v3_t a, v3_t b)
{
    return (v3_t){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

// JPL "Approximate Positions of the Planets" (E.M. Standish) Table 1 (1800-2050 AD)。
typedef struct {
    double a, da, e, de, i, di, l, dl, w, dw, o, dov;
} elements_t;

static const elements_t kMercury = { 0.38709927, 0.00000037, 0.20563593, 0.00001906, 7.00497902,
                                     -0.00594749, 252.25032350, 149472.67411175, 77.45779628,
                                     0.16047689, 48.33076593, -0.12534081 };
static const elements_t kVenus = { 0.72333566, 0.00000390, 0.00677672, -0.00004107, 3.39467605,
                                   -0.00078890, 181.97909950, 58517.81538729, 131.60246718,
                                   0.00268329, 76.67984255, -0.27769418 };
static const elements_t kEarthMoonBary = { 1.00000261, 0.00000562, 0.01671123, -0.00004392,
                                           -0.00001531, -0.01294668, 100.46457166, 35999.37244981,
                                           102.93768193, 0.32327364, 0.0, 0.0 };
static const elements_t kMars = { 1.52371034, 0.00001847, 0.09339410, 0.00007882, 1.84969142,
                                  -0.00813131, -4.55343205, 19140.30268499, -23.94362959,
                                  0.44441088, 49.55953891, -0.29257343 };
static const elements_t kJupiter = { 5.20288700, -0.00011607, 0.04838624, -0.00013253, 1.30439695,
                                     -0.00183714, 34.39644051, 3034.74612775, 14.72847983,
                                     0.21252668, 100.47390909, 0.20469106 };
static const elements_t kSaturn = { 9.53667594, -0.00125060, 0.05386179, -0.00050991, 2.48599187,
                                    0.00193609, 49.95424423, 1222.49362201, 92.59887831,
                                    -0.41897216, 113.66242448, -0.28867794 };
static const elements_t kUranus = { 19.18916464, -0.00196176, 0.04725744, -0.00004397, 0.77263783,
                                    -0.00242939, 313.23810451, 428.48202785, 170.95427630,
                                    0.40805281, 74.01692503, 0.04240589 };
static const elements_t kNeptune = { 30.06992276, 0.00026291, 0.00859048, 0.00005105, 1.77004347,
                                     0.00035372, -55.12002969, 218.45945325, 44.96476227,
                                     -0.32241464, 131.78422574, -0.00508664 };

static v3_t heliocentric(const elements_t *el, double t)
{
    const double a = el->a + el->da * t;
    const double e = el->e + el->de * t;
    const double i = (el->i + el->di * t) * PLANET_DEG;
    const double l = el->l + el->dl * t;
    const double w = el->w + el->dw * t;
    const double o = (el->o + el->dov * t) * PLANET_DEG;
    const double om = w * PLANET_DEG - o;
    double m = fmod(l - w, 360.0);
    if (m > 180.0) m -= 360.0;
    if (m < -180.0) m += 360.0;
    m *= PLANET_DEG;
    double ea = m + e * sin(m);
    for (int k = 0; k < 8; ++k) {
        ea -= (ea - e * sin(ea) - m) / (1.0 - e * cos(ea));
    }
    const double xp = a * (cos(ea) - e);
    const double yp = a * sqrt(1.0 - e * e) * sin(ea);
    const double co = cos(om), so = sin(om), cO = cos(o), sO = sin(o);
    const double ci = cos(i), si = sin(i);
    const double x = (co * cO - so * sO * ci) * xp + (-so * cO - co * sO * ci) * yp;
    const double y = (co * sO + so * cO * ci) * xp + (-so * sO + co * cO * ci) * yp;
    const double z = (so * si) * xp + (co * si) * yp;
    const double eps = 23.43928 * PLANET_DEG;
    return (v3_t){ x, y * cos(eps) - z * sin(eps), y * sin(eps) + z * cos(eps) };
}

typedef struct {
    double ra, dec, w;
} orientation_t;

static orientation_t orientation(earth_body_t body, double d, double t)
{
    switch (body) {
    case EARTH_BODY_MOON: {
#define MOON_E(a, b) (((a) + (b) * d) * PLANET_DEG)
        const double e1 = MOON_E(125.045, -0.0529921);
        const double e2 = MOON_E(250.089, -0.1059842);
        const double e3 = MOON_E(260.008, 13.0120009);
        const double e4 = MOON_E(176.625, 13.3407154);
        const double e5 = MOON_E(357.529, 0.9856003);
        const double e6 = MOON_E(311.589, 26.4057084);
        const double e7 = MOON_E(134.963, 13.0649930);
        const double e8 = MOON_E(276.617, 0.3287146);
        const double e9 = MOON_E(34.226, 1.7484877);
        const double e10 = MOON_E(15.134, -0.1589763);
        const double e11 = MOON_E(119.743, 0.0036096);
        const double e12 = MOON_E(239.961, 0.1643573);
        const double e13 = MOON_E(25.053, 12.9590088);
#undef MOON_E
        return (orientation_t){
            269.9949 + 0.0031 * t - 3.8787 * sin(e1) - 0.1204 * sin(e2) + 0.0700 * sin(e3) -
                0.0172 * sin(e4) + 0.0072 * sin(e6) - 0.0052 * sin(e10) + 0.0043 * sin(e13),
            66.5392 + 0.0130 * t + 1.5419 * cos(e1) + 0.0239 * cos(e2) - 0.0278 * cos(e3) +
                0.0068 * cos(e4) - 0.0029 * cos(e6) + 0.0009 * cos(e7) + 0.0008 * cos(e10) -
                0.0009 * cos(e13),
            38.3213 + 13.17635815 * d - 1.4e-12 * d * d + 3.5610 * sin(e1) + 0.1208 * sin(e2) -
                0.0642 * sin(e3) + 0.0158 * sin(e4) + 0.0252 * sin(e5) - 0.0066 * sin(e6) -
                0.0047 * sin(e7) - 0.0046 * sin(e8) + 0.0028 * sin(e9) + 0.0052 * sin(e10) +
                0.0040 * sin(e11) + 0.0019 * sin(e12) - 0.0044 * sin(e13)
        };
    }
    case EARTH_BODY_MERCURY:
        return (orientation_t){ 281.0103 - 0.0328 * t, 61.4155 - 0.0049 * t,
                                329.5988 + 6.1385108 * d };
    case EARTH_BODY_VENUS:
        return (orientation_t){ 272.76, 67.16, 160.20 - 1.4813688 * d };
    case EARTH_BODY_MARS:
        return (orientation_t){ 317.68143 - 0.1061 * t, 52.88650 - 0.0609 * t,
                                176.630 + 350.89198226 * d };
    case EARTH_BODY_JUPITER:
        return (orientation_t){ 268.056595 - 0.006499 * t, 64.495303 + 0.002413 * t,
                                284.95 + 870.5360000 * d };
    case EARTH_BODY_SATURN:
        return (orientation_t){ 40.589 - 0.036 * t, 83.537 - 0.004 * t,
                                38.90 + 810.7939024 * d };
    case EARTH_BODY_URANUS:
        return (orientation_t){ 257.311, -15.175, 203.81 - 501.1600928 * d };
    case EARTH_BODY_NEPTUNE: {
        const double n = (357.85 + 52.316 * t) * PLANET_DEG;
        return (orientation_t){ 299.36 + 0.70 * sin(n), 43.46 - 0.51 * cos(n),
                                249.978 + 541.1397757 * d - 0.48 * sin(n) };
    }
    default:
        return (orientation_t){ 0, 90, 0 };
    }
}

static const elements_t *elements_of(earth_body_t body)
{
    switch (body) {
    case EARTH_BODY_MERCURY: return &kMercury;
    case EARTH_BODY_VENUS: return &kVenus;
    case EARTH_BODY_MARS: return &kMars;
    case EARTH_BODY_JUPITER: return &kJupiter;
    case EARTH_BODY_SATURN: return &kSaturn;
    case EARTH_BODY_URANUS: return &kUranus;
    case EARTH_BODY_NEPTUNE: return &kNeptune;
    default: return &kEarthMoonBary;
    }
}

earth_latlon_t earth_subsolar_point_on(earth_body_t body, int64_t unix_utc)
{
    if (body == EARTH_BODY_EARTH) return earth_subsolar_point(unix_utc);

    const double d = (double)unix_utc / 86400.0 + 2440587.5 - 2451545.0;
    const double t = d / 36525.0;

    const v3_t r = heliocentric(elements_of(body), t);
    const double rn = sqrt(v3_dot(r, r));
    const v3_t sun = v3_scale(r, -1.0 / rn);

    const orientation_t o = orientation(body, d, t);
    const double ra = o.ra * PLANET_DEG, dec = o.dec * PLANET_DEG, w = o.w * PLANET_DEG;
    const v3_t p = { cos(dec) * cos(ra), cos(dec) * sin(ra), sin(dec) };
    const v3_t node = { -sin(ra), cos(ra), 0.0 };
    const v3_t x = v3_add(v3_scale(node, cos(w)), v3_scale(v3_cross(p, node), sin(w)));
    const v3_t y = v3_cross(p, x);

    earth_latlon_t out = { asin(v3_dot(sun, p)) / PLANET_DEG,
                           atan2(v3_dot(sun, y), v3_dot(sun, x)) / PLANET_DEG };
    return out;
}

const char *earth_body_name_en(earth_body_t body)
{
    static const char *const names[EARTH_BODY_COUNT] = {
        "Earth", "Moon", "Mercury", "Venus", "Mars", "Jupiter", "Saturn", "Uranus", "Neptune"
    };
    if (body < 0 || body >= EARTH_BODY_COUNT) return "?";
    return names[body];
}
