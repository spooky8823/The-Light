// The town at the foot of the tower: where the streets go, which lots hold which buildings, the petrol station.
// Pure C++ (no raylib) so the world maths (terrain, roads) and the headless tests can use it. citymesh.hpp turns the
// plan into triangles.
//
//   * The valley road is the main street and runs straight north along x = CX.
//   * Four more avenues run parallel to it and four cross streets join them: a grid of 4 x 3 blocks.
//   * Blocks next to the main street are the commercial centre (shops, diners, offices, flats); the outer
//     columns are houses with yards.
//   * The petrol station stands by the road on the way in, between the tower and the first cross street.
//   * Everything is axis-aligned, so collision is a list of boxes.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace city {

// ---- the grid -------------------------------------------------------------------------------------------
inline constexpr double CX = 20.0;                 // the main street (valley road) runs along this x
inline constexpr double PITCH_X = 110.0;           // avenue spacing
inline constexpr double PITCH_Z = 100.0;           // cross street spacing
inline constexpr int AVENUES = 5;                  // x = CX + (k - 2) * PITCH_X; k = 2 is the main street
inline constexpr int CROSS = 4;                    // z = Z0 + j * PITCH_Z
inline constexpr double Z0 = 100.0;
inline constexpr double HW = 4.5;                  // half width of a side street's paving
inline constexpr double SIDEWALK = 3.5;            // width of the sidewalk between kerb and building line
inline constexpr double MAIN_HW = 4.2;             // the valley road is a little narrower
inline constexpr double STREET_Z_FIRST = 70.0;     // avenues start here (30 m south of the first cross street)
inline constexpr double STREET_Z_LAST = Z0 + (CROSS - 1) * PITCH_Z + 30.0;
inline constexpr double MAIN_ROAD_END_Z = STREET_Z_LAST + 10.0;   // beyond this the valley road is traced across country

inline double avenueX(int k) { return CX + (k - 2) * PITCH_X; }
inline double crossZ(int j) { return Z0 + j * PITCH_Z; }
inline double edgeOf(int k) { return k == 2 ? MAIN_HW : HW; }      // half width of avenue k

// The footprint that gets levelled and cleared of forest: a rounded rectangle around the grid, the petrol
// station and the tower yard.
inline constexpr double FOOT_X0 = -225.0, FOOT_X1 = 265.0, FOOT_Z0 = -95.0, FOOT_Z1 = 520.0;
inline double footDist(double x, double z) {            // signed distance outside the footprint (negative inside)
    const double cx = 0.5 * (FOOT_X0 + FOOT_X1), cz = 0.5 * (FOOT_Z0 + FOOT_Z1);
    const double hx = 0.5 * (FOOT_X1 - FOOT_X0), hz = 0.5 * (FOOT_Z1 - FOOT_Z0);
    const double dx = std::fabs(x - cx) - hx, dz = std::fabs(z - cz) - hz;
    return std::hypot(std::max(dx, 0.0), std::max(dz, 0.0)) + std::min(std::max(dx, dz), 0.0);
}
inline double smooth01(double t) { t = std::clamp(t, 0.0, 1.0); return t * t * (3.0 - 2.0 * t); }
// 1 on the level ground of the town, easing to 0 over 70 m outside it.
inline double plateau(double x, double z) { return 1.0 - smooth01(footDist(x, z) / 70.0); }
// 1 where no forest or grass is allowed (town + a 50 m margin), thinning out to 0 by 250 m.
inline double clearing(double x, double z) { return 1.0 - smooth01((footDist(x, z) - 50.0) / 200.0); }

// ---- plan ----------------------------------------------------------------------------------------------
struct Rect { double x0, z0, x1, z1; };
struct Street { double x0, z0, x1, z1, hw; };       // straight, axis-aligned centre line
enum Kind { HOUSE = 0, SHOP, DINER, APARTMENT, OFFICE, STORE };
enum Sign { S_DINER = 0, S_CAFE, S_PHARMACY, S_GROCERY, S_PIZZA, S_HARDWARE, S_BAR, S_BOOKS, S_BAKERY, S_HOTEL,
            S_LAUNDRY, S_BARBER, S_PETROL, S_PRICES, SIGN_COUNT };

struct Building {
    double cx, cz, hx, hz;      // footprint centre and half sizes
    int front;                  // which way the shop front / front door faces: 0 +x, 1 +z, 2 -x, 3 -z
    int kind;                   // Kind
    int floors;
    double floorH, groundH;     // upper floor height, ground floor height
    double height;              // wall height above the ground
    int style;                  // facade variant
    int sign;                   // Sign, or -1
    uint32_t seed;
    double tr, tg, tb;          // colour tint (about 1.0)
};
struct Lamp { double x, z; int facing; };            // facing: which way the arm reaches (0 +x, 1 +z, 2 -x, 3 -z)
struct Petrol {
    bool hasStore = false;                           // the procedural store is gone: the Brightwood Store model stands there now
    Rect apron;                                      // the paved forecourt
    double canopyCx, canopyCz, canopyHx, canopyHz, canopyY;
    std::vector<Rect> pumps;                         // pump bodies
    std::vector<Rect> islands;                       // raised kerbs the pumps stand on
    std::vector<Rect> pillars;
    double poleX, poleZ;                             // price sign
    Building store;
};
// ---- real models (GLB files in assets/models) ---------------------------------------------------------------
enum ModelId { M_HOUSE = 0, M_APARTMENT, M_STORE, M_SCHOOL, M_FACTORY, M_STREET, M_BENCH, MODEL_COUNT };
enum RoomKind { R_HOUSE = 0, R_APARTMENT, R_STORE, R_SCHOOL, R_FACTORY, R_SHOP, ROOM_COUNT };
struct ModelDef {
    const char* file;
    const char* enterText;      // shown at the door: "[E] <text>"
    float scale;                // metres per model unit (the GLBs come in all sorts of units)
    float baseRaw;              // model-unit height of the floor (some models float above their origin)
    int front;                  // which way the entrance faces in the model's own space: 0 +x, 1 +z, 2 -x, 3 -z
    double sx, sz;              // footprint size in metres (before rotating)
    double zx0, zz0, zx1, zz1;  // door zone, in metres relative to the footprint centre (before rotating); empty if zx1 <= zx0
    int room;                   // interior the door leads to
};
// Measured from the models themselves (see tools/ and the notes in the commit). The school is shrunk so the campus fits a block.
inline const ModelDef kModels[MODEL_COUNT] = {
    /* house     */ {"american_house.glb", "Enter the house", 1.0f, 0.0f, 1, 9.69, 7.77, 1.125, 3.085, 4.125, 5.485, R_HOUSE},
    /* apartment */ {"apartment_home.glb", "Enter the apartments", 0.1f, 1.0f, 1, 18.78, 11.26, -7.99, 4.363, 8.01, 6.263, R_APARTMENT},
    /* store     */ {"brightwood_store_low_poly.glb", "Enter the store", 0.001f, 986.52f, 0, 22.44, 20.76, 8.826, -3.244, 12.426, 0.357, R_STORE},
    /* school    */ {"school.glb", "Enter the school", 0.6f, 0.0f, 1, 155.68 * 0.6, 113.12 * 0.6, -12.31 * 0.6, 41.08 * 0.6, 14.69 * 0.6, 53.08 * 0.6, R_SCHOOL},
    /* factory   */ {"factory.glb", "Enter the factory", 1.0f, 0.0f, 1, 80.49, 43.47, -27.735, 17.915, 0.265, 22.915, R_FACTORY},
    /* street    */ {"street_side.glb", "Enter the shop", 1.0f, 0.0f, 0, 20.33, 66.09, 7.015, -30.405, 11.315, 30.595, R_SHOP},
    /* bench     */ {"public_bench.glb", nullptr, 2.3f, 0.0f, 1, 1.79, 0.86, 0, 0, 0, 0, R_HOUSE},
};
struct ModelPlacement {
    int model;
    double x, z;                // world position of the footprint centre
    int facing;                 // which way the entrance faces in the world
    float tr, tg, tb;           // tint (1 = as modelled)
    Rect box;                   // footprint in the world
};
struct Door {
    Rect zone;                  // stand in here and press E
    int model;
    int facing;                 // outward direction of the entrance
    double exitX, exitZ;        // where you reappear when you come back out
};
struct Plan {
    std::vector<Street> streets;                     // everything except the main street (the valley road)
    std::vector<Rect> blocks;                        // sidewalk slabs
    std::vector<char> blockLawn;                     // parallel to blocks: 1 = lawn in the middle (houses), 0 = paved all over
    std::vector<Building> buildings;
    std::vector<ModelPlacement> models;
    std::vector<Door> doors;
    std::vector<Lamp> lamps;
    Petrol petrol;
    std::vector<Rect> blockers;                      // collision boxes
};

inline double h01(int a, int b, int c = 0) {          // deterministic hash in [0, 1)
    uint32_t h = (uint32_t)a * 374761393u + (uint32_t)b * 668265263u + (uint32_t)c * 2147483647u + 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (h & 0xFFFFFF) / 16777216.0;
}

inline Rect boundsOf(const Building& b) { return {b.cx - b.hx, b.cz - b.hz, b.cx + b.hx, b.cz + b.hz}; }

inline void quarterTurns(int k, double& x, double& z) {      // rotate (x, z) so that direction d becomes d + k
    for (int i = 0; i < (k & 3); ++i) { const double nx = -z; z = x; x = nx; }
}
inline const double kDirX[4] = {1, 0, -1, 0}, kDirZ[4] = {0, 1, 0, -1};

namespace detail {

inline Building makeBuilding(double x0, double x1, double z0, double z1, int front, int kind, int a, int b) {
    Building bl{};
    bl.cx = 0.5 * (x0 + x1); bl.cz = 0.5 * (z0 + z1);
    bl.hx = 0.5 * (x1 - x0); bl.hz = 0.5 * (z1 - z0);
    bl.front = front;
    bl.kind = kind;
    bl.seed = (uint32_t)(h01(a, b, 7) * 1e6);
    const double r = h01(a, b, 11), r2 = h01(a, b, 13);
    bl.style = (int)(r * 100) % 3;
    bl.sign = -1;
    bl.floorH = 3.4;
    bl.groundH = 3.4;
    switch (kind) {
        case HOUSE:     bl.floors = 1 + (r2 < 0.4 ? 1 : 0); bl.floorH = bl.groundH = 2.9; break;
        case SHOP:      bl.floors = 2 + (int)(r2 * 2); bl.groundH = 4.2; break;
        case DINER:     bl.floors = 1 + (r2 < 0.3 ? 1 : 0); bl.groundH = 4.2; break;
        case APARTMENT: bl.floors = 3 + (int)(r2 * 3); break;
        case OFFICE:    bl.floors = 4 + (int)(r2 * 4); bl.floorH = 3.7; bl.groundH = 4.4; break;
        default:        bl.floors = 1; bl.groundH = 4.0; break;
    }
    bl.height = bl.groundH + (bl.floors - 1) * bl.floorH;
    bl.tr = 0.88 + 0.22 * h01(a, b, 21);
    bl.tg = 0.88 + 0.22 * h01(a, b, 22);
    bl.tb = 0.88 + 0.22 * h01(a, b, 23);
    return bl;
}

// Splits [lo, hi] into lot widths between wMin and wMax. Calls place(start, end) for each lot.
template <class F>
inline void lots(double lo, double hi, double wMin, double wMax, double gap, int seed, F&& place) {
    double at = lo;
    int n = 0;
    while (hi - at >= wMin) {
        double w = wMin + (wMax - wMin) * h01(seed, n, 3);
        if (hi - at - w < wMin) w = hi - at;
        place(at, at + w);
        at += w + gap;
        ++n;
    }
}

// Puts a model on the map with its footprint centre at (x, z), its entrance toward `facing`.
inline void place(Plan& p, int model, double x, double z, int facing, float tr = 1.0f, float tg = 1.0f, float tb = 1.0f) {
    const ModelDef& d = kModels[model];
    const int k = (facing - d.front) & 3;
    ModelPlacement m{model, x, z, facing, tr, tg, tb, {}};
    double hx = 0.5 * d.sx, hz = 0.5 * d.sz;
    if (k & 1) std::swap(hx, hz);
    m.box = {x - hx, z - hz, x + hx, z + hz};
    p.models.push_back(m);
    if (d.zx1 > d.zx0) {
        double ax = d.zx0, az = d.zz0, bx = d.zx1, bz = d.zz1;
        quarterTurns(k, ax, az); quarterTurns(k, bx, bz);
        Door dr{};
        dr.zone = {x + std::min(ax, bx), z + std::min(az, bz), x + std::max(ax, bx), z + std::max(az, bz)};
        dr.model = model;
        dr.facing = facing;
        const double mx = 0.5 * (dr.zone.x0 + dr.zone.x1), mz = 0.5 * (dr.zone.z0 + dr.zone.z1);
        dr.exitX = mx + kDirX[facing & 3] * 1.5;
        dr.exitZ = mz + kDirZ[facing & 3] * 1.5;
        p.doors.push_back(dr);
    }
}
inline bool overlaps(const Rect& a, const Rect& b, double pad = 0.0) {
    return a.x0 < b.x1 + pad && a.x1 > b.x0 - pad && a.z0 < b.z1 + pad && a.z1 > b.z0 - pad;
}

}  // namespace detail

inline Plan makePlan() {
    Plan p;
    using namespace detail;

    // -- streets ----------------------------------------------------------------------------------------
    for (int k = 0; k < AVENUES; ++k)
        if (k != 2) p.streets.push_back({avenueX(k), STREET_Z_FIRST, avenueX(k), STREET_Z_LAST, HW});
    for (int j = 0; j < CROSS; ++j)
        for (int k = 0; k + 1 < AVENUES; ++k)       // each cross street runs from one avenue's edge (0.05 m into it) to the next
            p.streets.push_back({avenueX(k) + edgeOf(k) - 0.05, crossZ(j), avenueX(k + 1) - edgeOf(k + 1) + 0.05, crossZ(j), HW});

    // -- blocks and what stands in them -----------------------------------------------------------------
    int id = 0;
    for (int k = 0; k + 1 < AVENUES; ++k) {
        for (int j = 0; j + 1 < CROSS; ++j) {
            const Rect b{avenueX(k) + edgeOf(k), crossZ(j) + HW, avenueX(k + 1) - edgeOf(k + 1), crossZ(j + 1) - HW};
            const bool downtown = (k == 1 || k == 2);
            p.blocks.push_back(b);
            p.blockLawn.push_back(downtown ? 0 : 1);
            ++id;
            const bool core = downtown && j == 1;
            if (downtown) {
                const Rect ib{b.x0 + SIDEWALK, b.z0 + SIDEWALK, b.x1 - SIDEWALK, b.z1 - SIDEWALK};   // the building line
                // commercial ring: buildings along all four sides, a courtyard left in the middle
                const double dN = 22.0 + 4.0 * h01(id, 1), dS = 22.0 + 4.0 * h01(id, 2);
                const double dE = 20.0 + 4.0 * h01(id, 3), dW = 20.0 + 4.0 * h01(id, 4);
                auto pick = [&](int a, int bb) {
                    const double r = h01(a, bb, 31);
                    if (core) return r < 0.12 ? SHOP : (r < 0.25 ? DINER : (r < 0.55 ? OFFICE : APARTMENT));
                    return r < 0.30 ? SHOP : (r < 0.52 ? DINER : (r < 0.80 ? APARTMENT : OFFICE));
                };
                auto addRow = [&](double lo, double hi, double x0, double x1, double z0, double z1, bool alongX, int front, int sd) {
                    lots(lo, hi, 16.0, 28.0, 1.0, id * 10 + sd, [&](double s, double e) {
                        const int lot = (int)(s * 10);
                        const int kind = pick(id * 10 + sd, lot);
                        Building bl = alongX ? makeBuilding(s, e, z0, z1, front, kind, id * 10 + sd, lot)
                                             : makeBuilding(x0, x1, s, e, front, kind, id * 10 + sd, lot);
                        p.buildings.push_back(bl);
                    });
                };
                addRow(ib.x0, ib.x1, 0, 0, ib.z1 - dN, ib.z1, true, 1, 1);                                  // north side, fronts +z
                addRow(ib.x0, ib.x1, 0, 0, ib.z0, ib.z0 + dS, true, 3, 2);                                  // south side, fronts -z
                addRow(ib.z0 + dS + 1.0, ib.z1 - dN - 1.0, ib.x1 - dE, ib.x1, 0, 0, false, 0, 3);           // east side, fronts +x
                addRow(ib.z0 + dS + 1.0, ib.z1 - dN - 1.0, ib.x0, ib.x0 + dW, 0, 0, false, 2, 4);           // west side, fronts -x
            } else {
                // houses: set back from the street behind a front yard
                const double setback = 7.0;
                auto addHouses = [&](double lo, double hi, bool alongX, double fixedEdge, int dirIn, int front, int sd) {
                    lots(lo, hi, 20.0, 26.0, 2.0, id * 10 + sd, [&](double s, double e) {
                        const int lot = (int)(s * 10);
                        const double w = std::min(e - s, 11.0 + 4.0 * h01(id * 10 + sd, lot, 5));
                        const double d = 9.0 + 3.0 * h01(id * 10 + sd, lot, 6);
                        const double mid = 0.5 * (s + e);
                        const double near = fixedEdge + dirIn * setback, far = near + dirIn * d;
                        const double a0 = std::min(near, far), a1 = std::max(near, far);
                        Building bl = alongX ? makeBuilding(mid - w / 2, mid + w / 2, a0, a1, front, HOUSE, id * 10 + sd, lot)
                                             : makeBuilding(a0, a1, mid - w / 2, mid + w / 2, front, HOUSE, id * 10 + sd, lot);
                        p.buildings.push_back(bl);
                    });
                };
                const double reach = setback + 13.0;       // how deep the houses on a side reach into the block
                addHouses(b.x0 + 2.0, b.x1 - 2.0, true, b.z1, -1, 1, 1);                       // north side: front +z
                addHouses(b.x0 + 2.0, b.x1 - 2.0, true, b.z0, +1, 3, 2);                       // south side: front -z
                addHouses(b.z0 + reach, b.z1 - reach, false, b.x1, -1, 0, 3);                  // east side: front +x
                addHouses(b.z0 + reach, b.z1 - reach, false, b.x0, +1, 2, 4);                  // west side: front -x
            }
        }
    }

    // -- signs for the buildings that have a shop front ----------------------------------------------------
    for (Building& bl : p.buildings) {
        const double r = h01((int)(bl.seed % 100000), 3, 41);
        if (bl.kind == DINER) { static const int d[] = {S_DINER, S_CAFE, S_PIZZA, S_BAR, S_BAKERY}; bl.sign = d[(int)(r * 5) % 5]; }
        else if (bl.kind == SHOP) { static const int s[] = {S_PHARMACY, S_GROCERY, S_HARDWARE, S_BOOKS, S_LAUNDRY, S_BARBER}; bl.sign = s[(int)(r * 6) % 6]; }
        else if (bl.kind == APARTMENT && r < 0.25) bl.sign = S_HOTEL;
    }

    // -- petrol station, east of the main street on the way in -------------------------------------------------
    {
        Petrol& pt = p.petrol;
        pt.apron = {CX + MAIN_HW, 14.0, CX + 70.0, 84.0};
        pt.canopyCx = CX + 30.0; pt.canopyCz = 42.0; pt.canopyHx = 11.0; pt.canopyHz = 6.5; pt.canopyY = 5.4;
        for (int sx = -1; sx <= 1; sx += 2)
            for (int sz = -1; sz <= 1; sz += 2) {
                const double px = pt.canopyCx + sx * (pt.canopyHx - 1.6), pz = pt.canopyCz + sz * (pt.canopyHz - 1.4);
                pt.pillars.push_back({px - 0.35, pz - 0.35, px + 0.35, pz + 0.35});
            }
        for (int row = -1; row <= 1; row += 2) {
            const double iz = pt.canopyCz + row * 3.0;
            pt.islands.push_back({pt.canopyCx - 8.0, iz - 0.6, pt.canopyCx + 8.0, iz + 0.6});
            for (int col = -1; col <= 1; col += 2) {
                const double px = pt.canopyCx + col * 4.0;
                pt.pumps.push_back({px - 0.45, iz - 0.3, px + 0.45, iz + 0.3});
            }
        }
        pt.poleX = CX + 10.5; pt.poleZ = 24.0;
        pt.store = makeBuilding(CX + 42.0, CX + 58.0, 62.0, 71.0, 3, STORE, 9001, 1);
        pt.store.sign = S_PETROL;
        pt.store.tr = pt.store.tg = pt.store.tb = 1.0;
    }

    // -- the real models ------------------------------------------------------------------------------------------
    {
        using namespace detail;
        std::vector<Rect> reserved;                                       // what the big models take from the procedural town
        auto block = [&](int k, int j) { return Rect{avenueX(k) + edgeOf(k), crossZ(j) + HW, avenueX(k + 1) - edgeOf(k + 1), crossZ(j + 1) - HW}; };
        auto centre = [](const Rect& r, double& cx, double& cz) { cx = 0.5 * (r.x0 + r.x1); cz = 0.5 * (r.z0 + r.z1); };
        auto add = [&](int model, double x, double z, int facing, float tr = 1, float tg = 1, float tb = 1) {
            const size_t before = p.models.size();
            place(p, model, x, z, facing, tr, tg, tb);
            if (p.models.size() > before) reserved.push_back(p.models.back().box);
        };
        double cx, cz;
        // the school fills the north-east block (front toward the cross street to its south), the factory the north-west one
        centre(block(3, 2), cx, cz);
        add(M_SCHOOL, cx, cz, 3);
        centre(block(0, 2), cx, cz);
        add(M_FACTORY, cx, 332.9, 3);
        // a long row of shops on each side of the main street, in the middle block row: the facade stands on the building line
        const double lineW = avenueX(2) - MAIN_HW - SIDEWALK, lineE = avenueX(2) + MAIN_HW + SIDEWALK;
        add(M_STREET, lineW - 6.715, 250.0, 0);        // facing the road: east
        add(M_STREET, lineE + 6.715, 250.0, 2);        // and its twin across the street, facing west
        // the Brightwood Store is the petrol station's shop, its porch toward the pumps
        p.petrol.hasStore = false;
        add(M_STORE, 70.0, 66.0, 2);

        // procedural buildings that the big models cover are removed
        std::vector<Building> kept;
        for (const Building& bl : p.buildings) {
            bool hit = false;
            for (const Rect& r : reserved) if (overlaps(boundsOf(bl), r, 0.5)) { hit = true; break; }
            if (!hit) kept.push_back(bl);
        }
        p.buildings.clear();
        // what is left: houses become American houses, big enough apartment lots get a townhouse row
        for (const Building& bl : kept) {
            const bool alongX = bl.front == 1 || bl.front == 3;
            const double along = alongX ? 2 * bl.hx : 2 * bl.hz, depth = alongX ? 2 * bl.hz : 2 * bl.hx;
            if (bl.kind == HOUSE) {
                static const float tints[6][3] = {{1.0f, 1.0f, 1.0f}, {1.0f, 0.93f, 0.78f}, {0.82f, 0.90f, 1.0f}, {0.84f, 0.96f, 0.84f}, {1.0f, 0.86f, 0.86f}, {0.93f, 0.90f, 0.84f}};
                const int t = (int)(bl.seed % 6);
                place(p, M_HOUSE, bl.cx, bl.cz, bl.front, tints[t][0], tints[t][1], tints[t][2]);
            } else if (bl.kind == APARTMENT && along >= 19.6 && depth >= 11.8) {
                const ModelDef& d = kModels[M_APARTMENT];
                const double half = 0.5 * depth, mHalf = 0.5 * d.sz;                       // slide the row to the lot's front edge
                const double sx = bl.cx + kDirX[bl.front] * (half - mHalf), sz = bl.cz + kDirZ[bl.front] * (half - mHalf);
                place(p, M_APARTMENT, sx, sz, bl.front);
            } else {
                p.buildings.push_back(bl);
            }
        }
        // benches along the sidewalks, facing the traffic
        for (int k = 0; k < AVENUES; ++k)
            for (int j = 0; j + 1 < CROSS; ++j) {
                const double z = crossZ(j) + 50.0;
                for (int side = -1; side <= 1; side += 2) {
                    const double x = avenueX(k) + side * (edgeOf(k) + 1.0);
                    const Rect probe{x - 1, z - 1, x + 1, z + 1};
                    bool blocked = false;
                    for (const Rect& r : reserved) if (overlaps(probe, r)) blocked = true;
                    for (const ModelPlacement& m : p.models) if (m.model != M_BENCH && overlaps(probe, m.box)) blocked = true;
                    if (!blocked) place(p, M_BENCH, x, z, side < 0 ? 0 : 2);      // seat faces the road
                }
            }
    }

    // -- street lamps along the sidewalks --------------------------------------------------------------------
    const double lampStep = 40.0;
    auto nearCross = [&](double z) { for (int j = 0; j < CROSS; ++j) if (std::fabs(z - crossZ(j)) < HW + 4.0) return true; return false; };
    auto nearAvenue = [&](double x) { for (int k = 0; k < AVENUES; ++k) if (std::fabs(x - avenueX(k)) < edgeOf(k) + 4.0) return true; return false; };
    for (int k = 0; k < AVENUES; ++k)
        for (double z = STREET_Z_FIRST + 12.0; z < STREET_Z_LAST - 6.0; z += lampStep) {
            if (nearCross(z)) continue;
            p.lamps.push_back({avenueX(k) - edgeOf(k) - 0.8, z, 0});          // west pavement, arm reaches east
            p.lamps.push_back({avenueX(k) + edgeOf(k) + 0.8, z + 20.0, 2});   // east pavement, arm reaches west
        }
    for (int j = 0; j < CROSS; ++j)
        for (int k = 0; k + 1 < AVENUES; ++k)
            for (double x = avenueX(k) + 28.0; x < avenueX(k + 1) - 20.0; x += lampStep) {
                if (nearAvenue(x)) continue;
                p.lamps.push_back({x, crossZ(j) - HW - 0.8, 1});
                p.lamps.push_back({x + 20.0, crossZ(j) + HW + 0.8, 3});
            }

    // -- collision boxes -------------------------------------------------------------------------------------
    for (const Building& bl : p.buildings) p.blockers.push_back(boundsOf(bl));
    for (const Rect& r : p.petrol.pillars) p.blockers.push_back(r);
    for (const Rect& r : p.petrol.pumps) p.blockers.push_back(r);
    p.blockers.push_back({p.petrol.poleX - 0.3, p.petrol.poleZ - 0.3, p.petrol.poleX + 0.3, p.petrol.poleZ + 0.3});
    return p;
}

inline const Plan& plan() {
    static const Plan p = makePlan();
    return p;
}

// ---- queries ---------------------------------------------------------------------------------------------

// Pushes a circle (x, z, radius) out of every building. Returns true if it moved.
inline std::vector<Rect>& modelBlockers() {          // footprints of the real models, filled in when they are loaded
    static std::vector<Rect> v;
    return v;
}
inline bool resolve(double& x, double& z, double radius) {
    bool moved = false;
    for (int pass = 0; pass < 2; ++pass)
    for (const Rect& r : (pass == 0 ? plan().blockers : modelBlockers())) {
        if (x < r.x0 - radius || x > r.x1 + radius || z < r.z0 - radius || z > r.z1 + radius) continue;
        const double qx = std::clamp(x, r.x0, r.x1), qz = std::clamp(z, r.z0, r.z1);
        double dx = x - qx, dz = z - qz;
        const double d2 = dx * dx + dz * dz;
        if (d2 >= radius * radius) continue;
        if (d2 > 1e-12) {                             // centre outside the box: push straight out
            const double d = std::sqrt(d2), k = (radius - d) / d;
            x += dx * k; z += dz * k;
        } else {                                      // centre inside the box: leave by the nearest side
            const double l = x - r.x0, rr = r.x1 - x, b = z - r.z0, f = r.z1 - z;
            const double m = std::min(std::min(l, rr), std::min(b, f));
            if (m == l) x = r.x0 - radius; else if (m == rr) x = r.x1 + radius; else if (m == b) z = r.z0 - radius; else z = r.z1 + radius;
        }
        moved = true;
    }
    return moved;
}

// Is (x, z) on a sidewalk block or the petrol station's forecourt? Those stand slightly above the road.
inline bool onPavement(double x, double z) {
    const Plan& p = plan();
    if (x < FOOT_X0 || x > FOOT_X1 || z < FOOT_Z0 || z > FOOT_Z1) return false;
    for (const Rect& b : p.blocks) if (x >= b.x0 && x <= b.x1 && z >= b.z0 && z <= b.z1) return true;
    const Rect& a = p.petrol.apron;
    return x >= a.x0 && x <= a.x1 && z >= a.z0 && z <= a.z1;
}

}  // namespace city