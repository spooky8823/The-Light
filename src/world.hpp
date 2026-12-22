// Pure, deterministic, infinite world functions.
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#include "citylayout.hpp"
#include "roads.hpp"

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
// Fine bumps (a couple of metres). Roads are designed on the ground *without* these: they level them out anyway.
inline double detail(double x, double z) { return fbm(x * .03, z * .03, 2) * 2.2 + vnoise(x * .17, z * .17) * .3; }
// The wild mountains are gone from around the spawn: none within 1.5 km of the tower, easing back in until they
// stand at full height 2.7 km out, as a far backdrop (the climbable mountain is a separate feature, see below).
inline double wildKeep(double x, double z) { return smooth(1500, 2700, std::hypot(x - TOWER.x, z - TOWER.z)); }
inline double baseLow(double x, double z) {
    const double c = fbm((x + WOX) * .00055 + 3.1, (z + WOZ) * .00055 - 7.7, 3);
    const double m = smooth(-.25, .25, c);
    double rg = 1 - std::fabs(fbm((x + WOX) * .0011 + 11, (z + WOZ) * .0011 + 5, 4));
    rg *= rg;
    const double mt = (rg * 430 + fbm(x * .006, z * .006, 3) * 50) * m * (1 - corridor(x, z)) * wildKeep(x, z);
    return 32 + fbm(x * .0028, z * .0028, 3) * 30 + mt;
}
inline double baseH(double x, double z) { return baseLow(x, z) + detail(x, z); }
// Natural brown patches, 0 (grassy) .. 1 (bare earth). Used by both the terrain colour and the plant scatter.
inline double bare(double x, double z) {
    return smooth(0.12, 0.34, fbm(x * .045 + 19, z * .045 - 7, 2)) * (1.0 - 0.92 * city::plateau(x, z));   // lawns, not dirt, round the town
}

// ---- The mountain -----------------------------------------------------------------------------------------
// The wild mountains are cliff-walled massifs (median slope 39 degrees) that no road could climb, so the world
// gets one purpose-built mountain with an average slope of ~20 degrees, standing in the open basin east of the
// valley road. It is a dome-topped cone: the rolling hills are faded out underneath it so the slopes are clean.
inline constexpr Vec2d MOUNTAIN{1450, 1700};
inline constexpr double MT_R = 1100;       // foot radius
inline constexpr double MT_H = 420;        // height of the (untruncated) cone
inline constexpr double MT_P = 1.5;        // profile exponent: steeper high up, easing out at the foot
inline constexpr double MT_DOME = 60;      // rounds off the apex into a summit plateau

inline double mountainProfile(double r) {
    const double u = std::sqrt(r * r + MT_DOME * MT_DOME) / MT_R;
    return u >= 1.0 ? 0.0 : MT_H * std::pow(1.0 - u, MT_P);
}
// Everything except the fine detail: base hills, wild mountains, the new mountain.
inline double lowH(double x, double z) {
    static const double BM = baseLow(MOUNTAIN.x, MOUNTAIN.z);
    double h = baseLow(x, z);
    const double r = std::hypot(x - MOUNTAIN.x, z - MOUNTAIN.z);
    if (r < MT_R) {
        h = lerp(BM, h, smooth(0.30 * MT_R, 1.00 * MT_R, r));
        h += mountainProfile(r) * (1.0 + 0.035 * fbm(x * .0025 + 17, z * .0025 - 9, 3));
    }
    return h;
}
// ---- The town ------------------------------------------------------------------------------------------
// The ground under the town is dead level: the average height of the land there, to the metre. Heights:
//   terrain T = cityH(); road paving R = T + 0.3 (the usual 0.3 m kerb; the carve then leaves the ground flat)
//   sidewalks and the petrol forecourt S = R + 0.12, the floor of every building.
inline double cityH() {
    static const double H = [] {
        double sum = 0;
        int n = 0;
        for (double x = city::FOOT_X0; x <= city::FOOT_X1; x += 40)
            for (double z = city::FOOT_Z0; z <= city::FOOT_Z1; z += 40) { sum += lowH(x, z); ++n; }
        return std::round(sum / n);
    }();
    return H;
}
inline double cityRoadY() { return cityH() + 0.30; }
inline double citySidewalkY() { return cityRoadY() + 0.12; }

// The ground as nature made it (no roads).
inline double naturalH(double x, double z) {
    static const double TH = baseH(0, 0);
    const double dT = std::hypot(x - TOWER.x, z - TOWER.z);
    const double tw = 1 - smooth(24, 58, dT);
    const double h = lerp(lowH(x, z) + detail(x, z), TH, tw);
    return lerp(h, cityH(), city::plateau(x, z));
}

// ---- Roads ------------------------------------------------------------------------------------------------
// Three roads, built once from the natural terrain:
//   valley road  from the tower yard north to the city, following the corridor the mountains already leave open
//   branch       turns off the valley road toward the mountain
//   spiral       the branch continues up the mountain at a steady grade, circling it to the summit
inline constexpr double ROAD_STEP = 4.0;           // metres between centre-line samples
inline constexpr double VALLEY_HW = 4.2, MOUNTAIN_HW = 3.4;
inline constexpr double VALLEY_MAX_GRADE = 0.09, MOUNTAIN_GRADE = 0.095, MOUNTAIN_MAX_GRADE = 0.11;
inline constexpr double JUNCTION_Z = 1700;
inline constexpr double VALLEY_JOIN_Z = 1000;       // the descent from the tower rejoins the corridor here
inline constexpr double DESCENT_GRADE = 0.075;         // where the branch leaves the valley road
inline constexpr double SPIRAL_START_R = 0.97 * MT_R, SPIRAL_END_R = 38;   // the road stops this far from the summit

// Which way the road turns as it climbs: -1 turns left (yaw increasing), +1 turns right.
inline constexpr double SPIRAL_DIR = -1;

inline double valleyX(double z) { return roadX(z) + 20.0 * (1 - smooth(60, 260, z)); }

// A grade-limited route: head for (tx,tz), but never steeper than `grade` on the natural ground. Where the slope
// is steeper than that, the route slants across it (a traverse) instead of going straight down, which is how a
// real road gets down an escarpment. Turning is limited so the result is drivable.
inline std::vector<roads::Sample> traceRoute(double x, double z, double tx, double tz, double grade,
                                              double stopDist = 10.0, double minRadius = 45.0, double heading0 = 1e9) {
    constexpr double step = 3.0, e = 8.0;
    auto wrap = [](double a) { while (a > M_PI) a -= 2 * M_PI; while (a < -M_PI) a += 2 * M_PI; return a; };
    std::vector<roads::Sample> out;
    out.push_back({x, z, 0, 0, 0});
    double heading = heading0 < 1e8 ? heading0 : std::atan2(tx - x, tz - z);
    for (int guard = 0; guard < 8000; ++guard) {
        const double dx = tx - x, dz = tz - z;
        if (std::hypot(dx, dz) < stopDist) break;
        const double gx = (lowH(x + e, z) - lowH(x - e, z)) / (2 * e);
        const double gz = (lowH(x, z + e) - lowH(x, z - e)) / (2 * e);
        const double S = std::hypot(gx, gz), alpha = std::atan2(gx, gz), want = std::atan2(dx, dz);
        double c = std::cos(want - alpha);
        if (S > grade) c = clampd(c, -grade / S, grade / S);
        const double a = std::acos(clampd(c, -1.0, 1.0));
        const double c1 = alpha + a, c2 = alpha - a;
        const double best = std::fabs(wrap(c1 - heading)) < std::fabs(wrap(c2 - heading)) ? c1 : c2;
        heading += clampd(wrap(best - heading), -step / minRadius, step / minRadius);
        x += std::sin(heading) * step;
        z += std::cos(heading) * step;
        out.push_back({x, z, 0, 0, 0});
    }
    return out;
}

// Soften corners: repeated [1 2 1] smoothing of the positions, ends held.
inline void softenPolyline(std::vector<roads::Sample>& p, int passes) {
    for (int k = 0; k < passes; ++k) {
        std::vector<roads::Sample> q = p;
        for (std::size_t i = 1; i + 1 < p.size(); ++i) {
            q[i].x = 0.25 * p[i - 1].x + 0.5 * p[i].x + 0.25 * p[i + 1].x;
            q[i].z = 0.25 * p[i - 1].z + 0.5 * p[i].z + 0.25 * p[i + 1].z;
        }
        p = q;
    }
}

struct RoadNet {
    roads::Network net;
    int valley = -1, branch = -1;
    double summitX = 0, summitZ = 0, summitY = 0;
    double junctionX = 0, junctionZ = 0;
};

inline RoadNet buildRoads() {
    using roads::Sample;
    RoadNet out;

    // -- valley road: x = valleyX(z) ---------------------------------------------------------------------
    // The tower stands on an escarpment, so the road first traverses down it (traceRoute), then follows the corridor.
    // It starts as the town's main street: dead straight along x = city::CX from the tower yard through the whole
    // grid, then heads off across country (heading north at first, so the join is smooth) to rejoin the corridor.
    std::vector<Sample> line;
    for (double z = -30; z <= city::MAIN_ROAD_END_Z; z += 3) line.push_back({city::CX, z, 0, 0, 0});
    {
        std::vector<Sample> away = traceRoute(city::CX, city::MAIN_ROAD_END_Z, valleyX(VALLEY_JOIN_Z), VALLEY_JOIN_Z,
                                               DESCENT_GRADE, 10.0, 45.0, 0.0);
        line.insert(line.end(), away.begin() + 1, away.end());
    }
    line.push_back({valleyX(VALLEY_JOIN_Z), VALLEY_JOIN_Z, 0, 0, 0});
    for (double z = VALLEY_JOIN_Z + 2; z <= 3560; z += 2) line.push_back({valleyX(z), z, 0, 0, 0});
    line = roads::resample(line, 3.0);
    softenPolyline(line, 300);                         // ~35 m of smoothing: the rejoin becomes a wide, gentle bend
    std::vector<Sample> v = roads::resample(line, ROAD_STEP);
    std::vector<double> ground(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) { ground[i] = naturalH(v[i].x, v[i].z); v[i].hw = VALLEY_HW; }
    roads::designProfile(v, ground, 80.0, VALLEY_MAX_GRADE, false, 0.0);
    for (Sample& q : v) q.y = lerp(q.y, cityRoadY(), city::plateau(q.x, q.z));   // exactly road level all through the town

    // junction: the valley sample closest to JUNCTION_Z
    std::size_t j = 0;
    for (std::size_t i = 0; i < v.size(); ++i)
        if (std::fabs(v[i].z - JUNCTION_Z) < std::fabs(v[j].z - JUNCTION_Z)) j = i;
    const Sample J = v[j];
    out.junctionX = J.x; out.junctionZ = J.z;
    double tx = v[j + 1].x - v[j - 1].x, tz = v[j + 1].z - v[j - 1].z;
    { const double l = std::hypot(tx, tz); tx /= l; tz /= l; }
    // branch leaves at right angles, on the mountain's side
    double ex = -tz, ez = tx;
    if (ex * (MOUNTAIN.x - J.x) + ez * (MOUNTAIN.z - J.z) < 0) { ex = -ex; ez = -ez; }

    // -- the spiral: a grade-limited route from the foot of the mountain to its summit -------------------------
    // On a cone, "head for the summit but never climb steeper than the grade" makes the road wind round the
    // mountain at a steady grade. Because it reads the real ground (not an ideal cone) it also steps around the
    // hills at the foot instead of trenching through them. The initial heading, turned inward of the tangent, sets
    // which way round it winds.
    const double th0 = std::atan2(0.0, -1.0);                       // start on the mountain's west flank (theta = pi)
    const double sx = MOUNTAIN.x + SPIRAL_START_R * std::cos(th0), sz = MOUNTAIN.z + SPIRAL_START_R * std::sin(th0);
    const double tanX = SPIRAL_DIR * -std::sin(th0), tanZ = SPIRAL_DIR * std::cos(th0);       // tangent
    const double inX = -std::cos(th0), inZ = -std::sin(th0);                                  // inward
    const double h0 = std::atan2(0.75 * tanX + 0.65 * inX, 0.75 * tanZ + 0.65 * inZ);
    std::vector<Sample> spiral = traceRoute(sx, sz, MOUNTAIN.x, MOUNTAIN.z, MOUNTAIN_GRADE, SPIRAL_END_R, 30.0, h0);
    softenPolyline(spiral, 10);
    const double bx = spiral.front().x, bz = spiral.front().z;
    // heading the spiral actually starts with (a road climbing at grade g heads inward of the pure tangent)
    double stx = spiral[1].x - spiral[0].x, stz = spiral[1].z - spiral[0].z;
    { const double l = std::hypot(stx, stz); stx /= l; stz /= l; }

    // -- branch: a smooth curve from the junction to the start of the spiral ------------------------------------
    std::vector<Sample> path;
    const double L = std::hypot(bx - J.x, bz - J.z), a = 0.38 * L;
    for (int i = 0; i <= 60; ++i) {
        const double t = i / 60.0, u = 1 - t;
        const double p1x = J.x + ex * a, p1z = J.z + ez * a, p2x = bx - stx * a, p2z = bz - stz * a;
        path.push_back({u * u * u * J.x + 3 * u * u * t * p1x + 3 * u * t * t * p2x + t * t * t * bx,
                        u * u * u * J.z + 3 * u * u * t * p1z + 3 * u * t * t * p2z + t * t * t * bz, 0, 0, 0});
    }
    path.insert(path.end(), spiral.begin() + 1, spiral.end());
    std::vector<Sample> b = roads::resample(path, ROAD_STEP);
    std::vector<double> bg(b.size());
    for (std::size_t i = 0; i < b.size(); ++i) bg[i] = naturalH(b[i].x, b[i].z);
    roads::designProfile(b, bg, 60.0, MOUNTAIN_MAX_GRADE, true, J.y);
    const double total = b.back().s;
    for (Sample& q : b) {
        const double flare = 3.0 * (1 - smooth(VALLEY_HW, VALLEY_HW + 16, q.s));            // bell-mouth at the junction
        const double bulb = 4.6 * smooth(total - 26, total - 6, q.s);                       // turning bulb at the summit
        q.hw = MOUNTAIN_HW + flare + bulb;
    }
    out.summitX = b.back().x; out.summitZ = b.back().z; out.summitY = b.back().y;

    out.valley = out.net.add({std::move(v)});
    out.branch = out.net.add({std::move(b)});
    for (const city::Street& st : city::plan().streets) {         // the town's side streets: straight, level, one road each
        roads::Road r;
        const double len = std::hypot(st.x1 - st.x0, st.z1 - st.z0);
        const int n = std::max(2, (int)std::round(len / ROAD_STEP) + 1);
        for (int i = 0; i < n; ++i) {
            const double t = (double)i / (n - 1);
            r.p.push_back({lerp(st.x0, st.x1, t), lerp(st.z0, st.z1, t), cityRoadY(), st.hw, len * t});
        }
        out.net.add(std::move(r));
    }
    out.net.index();
    return out;
}
inline const RoadNet& roadNet() {
    static const RoadNet n = buildRoads();
    return n;
}

struct TerrainSample { double h; double road; };           // road: 0..1, how much of the point is road bed / shoulder
inline TerrainSample terrainSample(double x, double z) {
    TerrainSample s{};
    s.h = roadNet().net.carve(x, z, naturalH(x, z), &s.road);
    return s;
}
// The terrain surface as the chunk meshes sample it (roads cut in, paving not included).
inline double terrainH(double x, double z) { return roadNet().net.carve(x, z, naturalH(x, z)); }

// Paving: is (x,z) on a road, and how high is the surface?
inline bool roadSurface(double x, double z, double& y) { return roadNet().net.surface(x, z, y); }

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

// What a pedestrian / a vehicle stands on: the paving where there is some, otherwise the terrain.
// While James is inside one of the placeholder interiors there is no terrain: the floor is flat.
inline bool g_inRoom = false;
inline double roomFloorY = 0.0;
inline double walkH(double x, double z) {
    if (g_inRoom) return roomFloorY;
    double y;
    if (roadSurface(x, z, y)) return y;
    return city::onPavement(x, z) ? citySidewalkY() : terrainH(x, z);
}
inline double driveH(double x, double z) {
    if (g_inRoom) return roomFloorY;
    double y;
    if (roadSurface(x, z, y)) return y;
    return city::onPavement(x, z) ? citySidewalkY() : meshH(x, z);
}
} // namespace world