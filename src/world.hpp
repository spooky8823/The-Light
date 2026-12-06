// Pure, deterministic, infinite world functions. Ported 1:1 from the_light.html
// (hash2 / vnoise / fbm / roadX / corridor / baseH) so the C++ world matches the prototype.
#pragma once
#include <cmath>
#include <cstdint>

namespace world {

inline double clampd(double v, double a, double b) { return v < a ? a : (v > b ? b : v); }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline double smooth(double a, double b, double x) {
    double t = clampd((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// JS Math.imul equivalent: 32-bit wrapping multiply.
inline int32_t imul(int32_t a, int32_t b) {
    return static_cast<int32_t>(static_cast<uint32_t>(a) * static_cast<uint32_t>(b));
}

inline double hash2(int32_t ix, int32_t iz) {
    int32_t h = static_cast<int32_t>(static_cast<uint32_t>(imul(ix, 374761393)) +
                                     static_cast<uint32_t>(imul(iz, 668265263)));
    h = imul(h ^ static_cast<int32_t>(static_cast<uint32_t>(h) >> 13), 1274126177);
    h ^= static_cast<int32_t>(static_cast<uint32_t>(h) >> 16);
    return static_cast<double>(static_cast<uint32_t>(h)) / 4294967296.0;
}

inline double vnoise(double x, double z) {
    const double fxf = std::floor(x), fzf = std::floor(z);
    const int32_t ix = static_cast<int32_t>(fxf), iz = static_cast<int32_t>(fzf);
    const double fx = x - fxf, fz = z - fzf;
    const double u = fx * fx * fx * (fx * (fx * 6 - 15) + 10);
    const double v = fz * fz * fz * (fz * (fz * 6 - 15) + 10);
    const double a = hash2(ix, iz), b = hash2(ix + 1, iz), c = hash2(ix, iz + 1), d = hash2(ix + 1, iz + 1);
    return (a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v) * 2 - 1;
}

inline double fbm(double x, double z, int octaves) {
    double s = 0, a = 1, n = 0;
    for (int i = 0; i < octaves; i++) {
        s += a * vnoise(x, z);
        n += a;
        a *= 0.5;
        const double t = x * 0.8 + z * 0.6;
        z = (-x * 0.6 + z * 0.8 + 7.3) * 2;
        x = t * 2 + 3.1;
    }
    return s / n;
}

struct Vec2d { double x, z; };
inline constexpr Vec2d TOWER{0, 0};
inline constexpr Vec2d SPOT_A{-789, 547};   // where the Light first appears
inline constexpr double CITY_Z = 3600;
inline constexpr double WOX = -1000, WOZ = 500;

inline double roadX(double z) {
    const double a = smooth(120, 520, z) * smooth(300, 900, std::fabs(z - CITY_Z));
    return a * (95 * std::sin(z / 760) + 55 * std::sin(z / 310 + 1.3));
}
inline double corridor(double x, double z) {
    return smooth(150, 420, z) * (1 - smooth(160, 760, std::fabs(x - roadX(z))));
}

// Natural terrain height (mountains + rolling land + fine detail), no tower/road/village overrides.
inline double baseH(double x, double z) {
    const double c = fbm((x + WOX) * .00055 + 3.1, (z + WOZ) * .00055 - 7.7, 3);
    const double m = smooth(-.25, .25, c);
    double rg = 1 - std::fabs(fbm((x + WOX) * .0011 + 11, (z + WOZ) * .0011 + 5, 4));
    rg = rg * rg;
    const double mt = (rg * 430 + fbm(x * .006, z * .006, 3) * 50) * m * (1 - corridor(x, z));
    const double det = fbm(x * .03, z * .03, 2) * 2.2 + vnoise(x * .17, z * .17) * .3;
    return 32 + fbm(x * .0028, z * .0028, 3) * 30 + mt + det;
}

// Height the player/camera should use. M1: natural terrain flattened under the watch tower.
inline double terrainH(double x, double z) {
    static const double TH = baseH(0, 0);
    const double dT = std::hypot(x - TOWER.x, z - TOWER.z);
    const double tw = 1 - smooth(24, 58, dT);
    return lerp(baseH(x, z), TH, tw);
}

}  // namespace world
