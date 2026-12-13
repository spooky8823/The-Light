// Pure, deterministic, infinite world functions.
#pragma once
#include <cmath>
#include <cstdint>

namespace world {
inline double clampd(double v, double a, double b) { return v < a ? a : (v > b ? b : v); }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline double smooth(double a, double b, double x) {
    const double t = clampd((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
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
    const double v = fz * fz * fz * (fz * (fz * 6 - 15) + 10);// Pure, deterministic, infinite world functions.
#pragma once
#include <cmath>
#include <cstdint>

namespace world {
inline double clampd(double v, double a, double b) { return v < a ? a : (v > b ? b : v); }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline double smooth(double a, double b, double x) {
    const double t = clampd((x - a) / (b - a), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}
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
    const double a = hash2(ix, iz), b = hash2(ix + 1, iz);
    const double c = hash2(ix, iz + 1), d = hash2(ix + 1, iz + 1);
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
inline constexpr Vec2d SPOT_A{-789, 547};
inline constexpr double CITY_Z = 3600;
inline constexpr double WOX = -1000, WOZ = 500;
inline double roadX(double z) {
    const double a = smooth(120, 520, z) * smooth(300, 900, std::fabs(z - CITY_Z));
    return a * (95 * std::sin(z / 760) + 55 * std::sin(z / 310 + 1.3));
}
inline double corridor(double x, double z) {
    return smooth(150, 420, z) * (1 - smooth(160, 760, std::fabs(x - roadX(z))));
}
inline double baseH(double x, double z) {
    const double c = fbm((x + WOX) * .00055 + 3.1, (z + WOZ) * .00055 - 7.7, 3);
    const double m = smooth(-.25, .25, c);
    double rg = 1 - std::fabs(fbm((x + WOX) * .0011 + 11, (z + WOZ) * .0011 + 5, 4));
    rg *= rg;
    const double mt = (rg * 430 + fbm(x * .006, z * .006, 3) * 50) * m * (1 - corridor(x, z));
    const double det = fbm(x * .03, z * .03, 2) * 2.2 + vnoise(x * .17, z * .17) * .3;
    return 32 + fbm(x * .0028, z * .0028, 3) * 30 + mt + det;
}
inline double terrainH(double x, double z) {
    static const double TH = baseH(0, 0);
    const double dT = std::hypot(x - TOWER.x, z - TOWER.z);
    const double tw = 1 - smooth(24, 58, dT);
    return lerp(baseH(x, z), TH, tw);
}

// Vertex spacing of the drawn terrain mesh (a 128 m chunk is 32 cells). main.cpp static_asserts this.
inline constexpr double GRID_STEP = 4.0;

// Height of the terrain *as drawn*. The chunk meshes only sample terrainH() at grid vertices and draw flat
// triangles between them (diagonal from (i+1,j) to (i,j+1), same as Chunk::build). Anything that has to
// visibly rest on the ground - the truck's wheels - uses this so it neither floats above nor sinks into
// the surface between vertices. Walking uses terrainH() directly.
inline double meshH(double x, double z) {
    const double gx = x / GRID_STEP, gz = z / GRID_STEP;
    const double ix = std::floor(gx), iz = std::floor(gz);
    const double fx = gx - ix, fz = gz - iz;
    const double x0 = ix * GRID_STEP, z0 = iz * GRID_STEP;
    const double a = terrainH(x0, z0), b = terrainH(x0 + GRID_STEP, z0);
    const double c = terrainH(x0, z0 + GRID_STEP), d = terrainH(x0 + GRID_STEP, z0 + GRID_STEP);
    if (fx + fz <= 1.0) return a + (b - a) * fx + (c - a) * fz;
    return d + (c - d) * (1.0 - fx) + (b - d) * (1.0 - fz);
}
} // namespace world
    const double a = hash2(ix, iz), b = hash2(ix + 1, iz);
    const double c = hash2(ix, iz + 1), d = hash2(ix + 1, iz + 1);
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
inline constexpr Vec2d SPOT_A{-789, 547};
inline constexpr double CITY_Z = 3600;
inline constexpr double WOX = -1000, WOZ = 500;
inline double roadX(double z) {
    const double a = smooth(120, 520, z) * smooth(300, 900, std::fabs(z - CITY_Z));
    return a * (95 * std::sin(z / 760) + 55 * std::sin(z / 310 + 1.3));
}
inline double corridor(double x, double z) {
    return smooth(150, 420, z) * (1 - smooth(160, 760, std::fabs(x - roadX(z))));
}
inline double baseH(double x, double z) {
    const double c = fbm((x + WOX) * .00055 + 3.1, (z + WOZ) * .00055 - 7.7, 3);
    const double m = smooth(-.25, .25, c);
    double rg = 1 - std::fabs(fbm((x + WOX) * .0011 + 11, (z + WOZ) * .0011 + 5, 4));
    rg *= rg;
    const double mt = (rg * 430 + fbm(x * .006, z * .006, 3) * 50) * m * (1 - corridor(x, z));
    const double det = fbm(x * .03, z * .03, 2) * 2.2 + vnoise(x * .17, z * .17) * .3;
    return 32 + fbm(x * .0028, z * .0028, 3) * 30 + mt + det;
}
inline double terrainH(double x, double z) {
    static const double TH = baseH(0, 0);
    const double dT = std::hypot(x - TOWER.x, z - TOWER.z);
    const double tw = 1 - smooth(24, 58, dT);
    return lerp(baseH(x, z), TH, tw);
}
} // namespace world
