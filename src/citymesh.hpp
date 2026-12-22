// Builds the town from citylayout.hpp's plan: walls with drawn facades, roofs, shop signs, sidewalks, the petrol
// station and the street lamps. Every texture is drawn in code at start-up (no art files needed), and the whole town
// becomes a handful of static meshes (one per texture), drawn with the same shadow-receiving shader as the terrain.
#pragma once
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "citylayout.hpp"
#include "shadow.hpp"
#include "world.hpp"

namespace citymesh {

enum Tex {
    T_BRICK, T_CONCRETE, T_STUCCO, T_SIDING0, T_SIDING1, T_SIDING2, T_STORE, T_DINER, T_ROOF_FLAT, T_ROOF_TILE,
    T_PAVING, T_FORECOURT, T_LAWN, T_SOLID, T_SIGNS, T_COUNT
};
inline constexpr int kSignCols = 4, kSignRows = 4, kSignW = 256, kSignH = 128;

// ---- procedural textures ------------------------------------------------------------------------------------
namespace gen {

inline float hash(int x, int y, int s) {
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + (unsigned)s * 2147483647u + 1274126177u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
}
inline Color shade(Color c, int d) {
    return Color{(unsigned char)std::clamp((int)c.r + d, 0, 255), (unsigned char)std::clamp((int)c.g + d, 0, 255),
                 (unsigned char)std::clamp((int)c.b + d, 0, 255), c.a};
}
inline Color mix(Color a, Color b, float t) {
    return Color{(unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t),
                 (unsigned char)(a.b + (b.b - a.b) * t), 255};
}
// Per-pixel grain so flat colours don't look like plastic.
inline void grain(Image& img, int amount, int seed) {
    Color* px = static_cast<Color*>(img.data);
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x) {
            const int d = (int)((hash(x, y, seed) - 0.5f) * 2.0f * amount);
            Color& c = px[y * img.width + x];
            c = shade(c, d);
        }
}
inline void rect(Image& img, int x, int y, int w, int h, Color c) { ImageDrawRectangle(&img, x, y, w, h, c); }

// A window: trim, glass that is lighter toward the top, and optional mullions.
inline void window(Image& img, int x, int y, int w, int h, Color trim, Color glassTop, Color glassBottom, int mullionsX, bool sill) {
    rect(img, x - 6, y - 6, w + 12, h + 12, trim);
    for (int i = 0; i < h; ++i) rect(img, x, y + i, w, 1, mix(glassTop, glassBottom, (float)i / h));
    // a soft diagonal reflection
    for (int i = 0; i < h; ++i) {
        const int rx = x + (int)(w * 0.25f) + (int)(i * 0.35f);
        if (rx + 8 < x + w) rect(img, rx, y + i, 8, 1, mix(glassTop, WHITE, 0.18f));
    }
    for (int m = 1; m <= mullionsX; ++m) rect(img, x + w * m / (mullionsX + 1) - 2, y, 4, h, trim);
    rect(img, x, y + h / 2 - 2, w, 4, trim);
    if (sill) rect(img, x - 12, y + h + 6, w + 24, 8, shade(trim, -25));
}

inline Image brick(int seed) {
    Image img = GenImageColor(256, 256, Color{150, 76, 58, 255});
    for (int r = 0; r < 32; ++r)
        for (int c = 0; c < 9; ++c) {
            const int x = c * 32 - (r % 2) * 16, y = r * 8;
            const float v = hash(c, r, seed);
            rect(img, x, y, 32, 8, mix(Color{138, 66, 50, 255}, Color{168, 88, 66, 255}, v));
            rect(img, x, y, 32, 1, Color{196, 186, 170, 255});            // mortar
            rect(img, x, y, 1, 8, Color{196, 186, 170, 255});
        }
    window(img, 88, 58, 80, 130, Color{232, 228, 218, 255}, Color{86, 108, 130, 255}, Color{34, 44, 56, 255}, 1, true);
    rect(img, 76, 40, 104, 10, Color{190, 184, 172, 255});                 // lintel
    grain(img, 7, seed);
    return img;
}
inline Image concrete(int seed) {
    Image img = GenImageColor(256, 256, Color{150, 154, 158, 255});
    rect(img, 0, 0, 256, 6, Color{120, 124, 128, 255});                    // floor slab line
    rect(img, 0, 200, 256, 56, Color{128, 132, 138, 255});                 // spandrel panel under the glass
    for (int m = 0; m < 3; ++m) {
        const int x = 10 + m * 82;
        window(img, x + 8, 28, 56, 158, Color{70, 76, 84, 255}, Color{112, 150, 184, 255}, Color{48, 70, 96, 255}, 0, false);
    }
    grain(img, 5, seed);
    return img;
}
inline Image stucco(int seed) {
    Image img = GenImageColor(256, 256, Color{214, 196, 160, 255});
    window(img, 96, 62, 64, 112, Color{244, 240, 230, 255}, Color{98, 116, 134, 255}, Color{40, 50, 62, 255}, 1, true);
    rect(img, 40, 62, 36, 112, Color{74, 104, 84, 255});                    // shutters
    rect(img, 180, 62, 36, 112, Color{74, 104, 84, 255});
    for (int i = 0; i < 6; ++i) { rect(img, 44, 70 + i * 17, 28, 3, Color{58, 86, 68, 255}); rect(img, 184, 70 + i * 17, 28, 3, Color{58, 86, 68, 255}); }
    grain(img, 10, seed);
    return img;
}
inline Image siding(Color base, int seed) {
    Image img = GenImageColor(256, 256, base);
    for (int y = 0; y < 256; y += 14) { rect(img, 0, y, 256, 2, shade(base, -22)); rect(img, 0, y + 2, 256, 2, shade(base, 8)); }
    window(img, 94, 66, 68, 106, Color{248, 248, 244, 255}, Color{104, 126, 146, 255}, Color{44, 56, 70, 255}, 1, true);
    grain(img, 6, seed);
    return img;
}
// One bay of a shop front: 8 m wide, one ground floor tall. Glass - door - glass under a plain band for the sign.
inline Image storefront(Color wall, Color frame, bool diner, int seed) {
    Image img = GenImageColor(256, 256, wall);
    rect(img, 0, 0, 256, 54, shade(wall, -6));                              // sign band
    rect(img, 0, 232, 256, 24, shade(wall, -45));                           // kick plate
    const Color gt = diner ? Color{150, 176, 190, 255} : Color{96, 124, 146, 255};
    const Color gb = diner ? Color{70, 60, 52, 255} : Color{38, 52, 66, 255};
    const int top = diner ? 70 : 78;
    window(img, 14, top, 92, 232 - top - 4, frame, gt, gb, 1, false);
    window(img, 150, top, 92, 232 - top - 4, frame, gt, gb, 1, false);
    rect(img, 110, top - 6, 36, 232 - top + 6, frame);                      // door
    rect(img, 116, top, 24, 232 - top - 4, mix(gt, gb, 0.5f));
    rect(img, 133, 150, 4, 22, Color{210, 200, 160, 255});                  // handle
    if (diner) for (int x = 0; x < 256; x += 32) { rect(img, x, 54, 16, 8, Color{200, 40, 40, 255}); rect(img, x + 16, 54, 16, 8, Color{240, 240, 236, 255}); }
    grain(img, 5, seed);
    return img;
}
inline Image roofFlat(int seed) {
    Image img = GenImageColor(128, 128, Color{104, 104, 108, 255});
    grain(img, 14, seed);
    for (int i = 0; i < 6; ++i) rect(img, (int)(hash(i, 1, seed) * 110), (int)(hash(i, 2, seed) * 110), 14 + i * 3, 10, Color{84, 84, 88, 255});
    return img;
}
inline Image roofTile(int seed) {
    Image img = GenImageColor(128, 128, Color{170, 170, 170, 255});      // tinted per building by vertex colour
    for (int r = 0; r < 8; ++r) {
        rect(img, 0, r * 16, 128, 3, Color{110, 110, 110, 255});
        for (int c = 0; c < 8; ++c) rect(img, c * 16 + (r % 2) * 8, r * 16 + 3, 1, 13, Color{136, 136, 136, 255});
    }
    grain(img, 12, seed);
    return img;
}
inline Image paving(int seed, bool forecourt) {
    Image img = GenImageColor(256, 256, forecourt ? Color{124, 124, 122, 255} : Color{176, 176, 170, 255});
    grain(img, forecourt ? 9 : 7, seed);
    const Color joint = forecourt ? Color{96, 96, 94, 255} : Color{140, 140, 134, 255};
    rect(img, 0, 0, 256, 3, joint); rect(img, 0, 0, 3, 256, joint);
    rect(img, 0, 128, 256, 2, joint); rect(img, 128, 0, 2, 256, joint);
    return img;
}
inline Image lawn(int seed) {
    Image img = GenImageColor(128, 128, Color{66, 104, 48, 255});
    grain(img, 16, seed);
    for (int i = 0; i < 90; ++i) rect(img, (int)(hash(i, 1, seed) * 126), (int)(hash(i, 2, seed) * 126), 2, 2 + (i % 3), Color{84, 126, 58, 255});
    for (int i = 0; i < 40; ++i) rect(img, (int)(hash(i, 3, seed) * 124), (int)(hash(i, 4, seed) * 124), 4, 3, Color{54, 88, 40, 255});
    return img;
}
inline void signCell(Image& atlas, int index, const char* text, Color bg, Color fg, Color border) {
    const int ox = (index % kSignCols) * kSignW, oy = (index / kSignCols) * kSignH;
    ImageDrawRectangle(&atlas, ox, oy, kSignW, kSignH, bg);
    ImageDrawRectangleLines(&atlas, Rectangle{(float)ox + 3, (float)oy + 3, (float)kSignW - 6, (float)kSignH - 6}, 4, border);
    int size = 52;
    while (size > 12 && MeasureText(text, size) > kSignW - 28) size -= 2;
    ImageDrawText(&atlas, text, ox + (kSignW - MeasureText(text, size)) / 2, oy + (kSignH - size) / 2, size, fg);
}
inline Image signs() {
    Image a = GenImageColor(kSignCols * kSignW, kSignRows * kSignH, BLACK);
    const Color cream{244, 236, 214, 255};
    signCell(a, 0, "DINER", Color{190, 36, 36, 255}, WHITE, cream);
    signCell(a, 1, "CAFE", Color{62, 42, 32, 255}, cream, Color{200, 160, 100, 255});
    signCell(a, 2, "PHARMACY", Color{28, 134, 84, 255}, WHITE, WHITE);
    signCell(a, 3, "GROCERY", Color{236, 196, 44, 255}, Color{40, 40, 40, 255}, Color{40, 90, 40, 255});
    signCell(a, 4, "PIZZA", Color{170, 30, 30, 255}, Color{250, 220, 80, 255}, Color{250, 220, 80, 255});
    signCell(a, 5, "HARDWARE", Color{226, 116, 30, 255}, WHITE, Color{40, 40, 40, 255});
    signCell(a, 6, "BAR & GRILL", Color{28, 28, 44, 255}, Color{250, 190, 70, 255}, Color{250, 190, 70, 255});
    signCell(a, 7, "BOOKS", Color{60, 50, 108, 255}, WHITE, Color{200, 190, 240, 255});
    signCell(a, 8, "BAKERY", Color{240, 204, 170, 255}, Color{120, 70, 40, 255}, Color{120, 70, 40, 255});
    signCell(a, 9, "HOTEL", Color{24, 42, 86, 255}, Color{236, 196, 90, 255}, Color{236, 196, 90, 255});
    signCell(a, 10, "LAUNDRY", Color{60, 148, 200, 255}, WHITE, WHITE);
    signCell(a, 11, "BARBER", Color{210, 210, 210, 255}, Color{190, 40, 40, 255}, Color{40, 60, 150, 255});
    signCell(a, 12, "PETROL", Color{250, 206, 20, 255}, Color{200, 30, 30, 255}, Color{200, 30, 30, 255});
    signCell(a, 14, "EXIT", Color{20, 120, 60, 255}, WHITE, WHITE);
    // price board
    const int ox = (13 % kSignCols) * kSignW, oy = (13 / kSignCols) * kSignH;
    ImageDrawRectangle(&a, ox, oy, kSignW, kSignH, Color{24, 24, 30, 255});
    ImageDrawRectangleLines(&a, Rectangle{(float)ox + 3, (float)oy + 3, (float)kSignW - 6, (float)kSignH - 6}, 4, Color{250, 206, 20, 255});
    const char* lines[4] = {"REGULAR  3.49", "PREMIUM  3.89", "DIESEL   3.79", "OPEN 24 HOURS"};
    for (int i = 0; i < 4; ++i) ImageDrawText(&a, lines[i], ox + 16, oy + 12 + i * 28, 22, i == 3 ? Color{250, 206, 20, 255} : Color{120, 240, 130, 255});
    return a;
}

}  // namespace gen

// ---- mesh builder ---------------------------------------------------------------------------------------------
class Builder {
public:
    // One quad, corners given bottom-left, bottom-right, top-right, top-left as seen from outside. n is the outward
    // normal; shadeLo / shadeHi darken the bottom and top edges a little (cheap ambient occlusion).
    void quad(int tex, Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, Vector2 t0, Vector2 t1, Vector2 t2, Vector2 t3,
              Vector3 n, Color tint, float shadeLo = 1.0f, float shadeHi = 1.0f, bool flat = false) {
        Batch& b = batch_[tex];
        if (b.pos.size() / 3 + 4 > 60000) flush(tex);
        const unsigned short base = (unsigned short)(b.pos.size() / 3);
        const float s = flat ? 1.0f : lighting(n);          // signs and displays are lit from inside: no baked shading
        const Vector3 p[4] = {p0, p1, p2, p3};
        const Vector2 t[4] = {t0, t1, t2, t3};
        const float sh[4] = {shadeLo, shadeLo, shadeHi, shadeHi};
        for (int i = 0; i < 4; ++i) {
            b.pos.insert(b.pos.end(), {p[i].x, p[i].y, p[i].z});
            b.nor.insert(b.nor.end(), {n.x, n.y, n.z});
            b.uv.insert(b.uv.end(), {t[i].x, t[i].y});
            const float k = s * sh[i];
            b.col.insert(b.col.end(), {(unsigned char)std::clamp(tint.r * k, 0.0f, 255.0f), (unsigned char)std::clamp(tint.g * k, 0.0f, 255.0f),
                                       (unsigned char)std::clamp(tint.b * k, 0.0f, 255.0f), 255});
        }
        // Wind the triangles counter-clockwise as seen from outside (flip them if the corners came in the other order).
        const Vector3 g = Vector3CrossProduct(Vector3Subtract(p1, p0), Vector3Subtract(p3, p0));
        const bool flip = Vector3DotProduct(g, n) < 0.0f;
        const unsigned short a = base, c1 = (unsigned short)(base + 1), c2 = (unsigned short)(base + 2), d = (unsigned short)(base + 3);
        if (!flip) b.idx.insert(b.idx.end(), {a, c1, c2, a, c2, d});
        else b.idx.insert(b.idx.end(), {a, c2, c1, a, d, c2});
    }
    void quadSolid(Vector3 p0, Vector3 p1, Vector3 p2, Vector3 p3, Vector3 n, Color c, float lo = 1.0f, float hi = 1.0f) {
        const Vector2 z{0.5f, 0.5f};
        quad(T_SOLID, p0, p1, p2, p3, z, z, z, z, n, c, lo, hi);
    }
    // An axis-aligned box in plain colour (no bottom face).
    void box(double x0, double y0, double z0, double x1, double y1, double z1, Color c) {
        const float X0 = (float)x0, X1 = (float)x1, Y0 = (float)y0, Y1 = (float)y1, Z0 = (float)z0, Z1 = (float)z1;
        quadSolid({X1, Y0, Z0}, {X1, Y0, Z1}, {X1, Y1, Z1}, {X1, Y1, Z0}, {1, 0, 0}, c, 0.85f);
        quadSolid({X1, Y0, Z1}, {X0, Y0, Z1}, {X0, Y1, Z1}, {X1, Y1, Z1}, {0, 0, 1}, c, 0.85f);
        quadSolid({X0, Y0, Z1}, {X0, Y0, Z0}, {X0, Y1, Z0}, {X0, Y1, Z1}, {-1, 0, 0}, c, 0.85f);
        quadSolid({X0, Y0, Z0}, {X1, Y0, Z0}, {X1, Y1, Z0}, {X0, Y1, Z0}, {0, 0, -1}, c, 0.85f);
        quadSolid({X0, Y1, Z0}, {X1, Y1, Z0}, {X1, Y1, Z1}, {X0, Y1, Z1}, {0, 1, 0}, c);
    }
    // A textured wall from (ax,az) to (bx,bz) between y0 and y1. The texture is repeated `bays` times along it and
    // `rows` times up it.
    void wall(int tex, double ax, double az, double bx, double bz, double y0, double y1, int bays, double rows, Vector3 n,
              Color tint, float lo = 0.82f) {
        const Vector2 t0{0, (float)rows}, t1{(float)bays, (float)rows}, t2{(float)bays, 0}, t3{0, 0};
        quad(tex, {(float)ax, (float)y0, (float)az}, {(float)bx, (float)y0, (float)bz}, {(float)bx, (float)y1, (float)bz},
             {(float)ax, (float)y1, (float)az}, t0, t1, t2, t3, n, tint, lo, 1.0f);
    }
    // A sign panel on a wall: centred on (cx,cz), facing n, from y0 up to y0 + h.
    void sign(int cell, double cx, double cz, Vector3 n, double w, double y0, double h, double lift = 0.06) {
        const Vector3 r{n.z, 0.0f, -n.x};                       // to the viewer's right
        const float hx = (float)(w * 0.5), px = (float)(cx + n.x * lift), pz = (float)(cz + n.z * lift);
        const float u0 = (cell % kSignCols) / (float)kSignCols + 0.004f, u1 = (cell % kSignCols + 1) / (float)kSignCols - 0.004f;
        const float v0 = (cell / kSignCols) / (float)kSignRows + 0.006f, v1 = (cell / kSignCols + 1) / (float)kSignRows - 0.006f;
        quad(T_SIGNS, {px - r.x * hx, (float)y0, pz - r.z * hx}, {px + r.x * hx, (float)y0, pz + r.z * hx},
             {px + r.x * hx, (float)(y0 + h), pz + r.z * hx}, {px - r.x * hx, (float)(y0 + h), pz - r.z * hx},
             {u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}, n, WHITE, 1.0f, 1.0f, true);
    }
    // Turns what has been collected into meshes.
    void finish() { for (int t = 0; t < T_COUNT; ++t) flush(t); }
    struct Out { int tex; Mesh mesh; };
    std::vector<Out>& meshes() { return out_; }

private:
    struct Batch {
        std::vector<float> pos, nor, uv;
        std::vector<unsigned char> col;
        std::vector<unsigned short> idx;
    };
    // The same baked sun as the terrain and the roads use, so the town is shaded to match.
    static float lighting(Vector3 n) {
        static const Vector3 sun = Vector3Normalize({0.4f, 0.8f, 0.3f});
        return 0.55f + 0.45f * std::max(0.0f, Vector3DotProduct(n, sun));
    }
    void flush(int tex) {
        Batch& b = batch_[tex];
        if (b.idx.empty()) return;
        Mesh m{};
        m.vertexCount = (int)(b.pos.size() / 3);
        m.triangleCount = (int)(b.idx.size() / 3);
        m.vertices = static_cast<float*>(MemAlloc((unsigned)(b.pos.size() * sizeof(float))));
        m.normals = static_cast<float*>(MemAlloc((unsigned)(b.nor.size() * sizeof(float))));
        m.texcoords = static_cast<float*>(MemAlloc((unsigned)(b.uv.size() * sizeof(float))));
        m.colors = static_cast<unsigned char*>(MemAlloc((unsigned)b.col.size()));
        m.indices = static_cast<unsigned short*>(MemAlloc((unsigned)(b.idx.size() * sizeof(unsigned short))));
        std::memcpy(m.vertices, b.pos.data(), b.pos.size() * sizeof(float));
        std::memcpy(m.normals, b.nor.data(), b.nor.size() * sizeof(float));
        std::memcpy(m.texcoords, b.uv.data(), b.uv.size() * sizeof(float));
        std::memcpy(m.colors, b.col.data(), b.col.size());
        std::memcpy(m.indices, b.idx.data(), b.idx.size() * sizeof(unsigned short));
        UploadMesh(&m, false);
        out_.push_back({tex, m});
        b = Batch{};
    }
    Batch batch_[T_COUNT];
    std::vector<Out> out_;
};

// ---- placeholder interiors ---------------------------------------------------------------------------------------
// Behind every door is, for now, an empty plot of grass inside four plain walls (the real interiors come later). Each
// kind of building has its own room, far out of sight at (60000 + 200 * kind, 0). The door is in the south wall.
struct RoomSize { float w, d, h; };
inline RoomSize roomSize(int kind) {
    static const RoomSize s[city::ROOM_COUNT] = {{11, 9, 3.2f}, {16, 11, 3.4f}, {20, 15, 3.6f}, {36, 24, 4.5f}, {50, 28, 8.0f}, {10, 14, 3.5f}};
    return s[kind];
}
inline Vector2 roomOrigin(int kind) { return {60000.0f + 200.0f * kind, 0.0f}; }
inline Vector3 roomSpawn(int kind) { const RoomSize r = roomSize(kind); const Vector2 o = roomOrigin(kind); return {o.x, 0.0f, o.y - r.d * 0.5f + 2.2f}; }
// keeps a point inside the walls
inline void roomClamp(int kind, float& x, float& z) {
    const RoomSize r = roomSize(kind); const Vector2 o = roomOrigin(kind);
    x = std::clamp(x, o.x - r.w * 0.5f + 0.5f, o.x + r.w * 0.5f - 0.5f);
    z = std::clamp(z, o.y - r.d * 0.5f + 0.4f, o.y + r.d * 0.5f - 0.5f);
}
// standing near the exit door?
inline bool nearRoomExit(int kind, float x, float z) {
    const RoomSize r = roomSize(kind); const Vector2 o = roomOrigin(kind);
    return std::fabs(x - o.x) < 2.2f && z < o.y - r.d * 0.5f + 3.2f;
}

// ---- the town ---------------------------------------------------------------------------------------------------
class Town {
public:
    void build() {
        if (built_) return;
        makeTextures();
        const city::Plan& plan = city::plan();
        Builder b;
        const double S = world::citySidewalkY(), R = world::cityRoadY();
        base_ = (float)S;
        for (std::size_t i = 0; i < plan.blocks.size(); ++i) block(b, plan.blocks[i], S, plan.blockLawn[i] != 0);
        slabSides(b, plan.petrol.apron, S);
        slabTop(b, plan.petrol.apron, S, T_FORECOURT, 4.0);
        for (const city::Building& bl : plan.buildings) building(b, bl, S);
        if (plan.petrol.hasStore) building(b, plan.petrol.store, S);
        petrol(b, plan.petrol, S);
        for (const city::Lamp& l : plan.lamps) lamp(b, l, R, S);
        b.finish();
        for (auto& o : b.meshes()) meshes_.push_back({o.tex, o.mesh});
        for (int kind = 0; kind < city::ROOM_COUNT; ++kind) {              // the placeholder rooms
            Builder rb;
            room(rb, kind);
            rb.finish();
            for (auto& o : rb.meshes()) rooms_[kind].push_back({o.tex, o.mesh});
        }
        for (int t = 0; t < T_COUNT; ++t) {
            mats_[t] = LoadMaterialDefault();
            mats_[t].maps[MATERIAL_MAP_DIFFUSE].texture = tex_[t];
        }
        if (shadow::system().ready()) for (Material& m : mats_) m.shader = shadow::system().receiverShader();
        built_ = true;
        TraceLog(LOG_INFO, "CITY: %zu buildings, %zu meshes", plan.buildings.size() + 1, meshes_.size());
    }

    void release() {
        if (!built_) return;
        Material tmp = LoadMaterialDefault();
        const Shader plain = tmp.shader;                        // raylib's default shader: UnloadMaterial leaves it alone
        UnloadMaterial(tmp);
        for (Material& m : mats_) { m.shader = plain; m.maps[MATERIAL_MAP_DIFFUSE].texture = Texture2D{}; UnloadMaterial(m); }
        for (auto& m : meshes_) UnloadMesh(m.mesh);
        for (auto& list : rooms_) { for (auto& m : list) UnloadMesh(m.mesh); list.clear(); }
        for (Texture2D& t : tex_) if (t.id > 0) UnloadTexture(t);
        meshes_.clear();
        built_ = false;
    }

    // Main pass. tint is the day/night colour of the world.
    void draw(Color tint, Vector3 focus) {
        if (!built_ || far(focus)) return;
        rlDisableBackfaceCulling();
        for (Material& m : mats_) m.maps[MATERIAL_MAP_DIFFUSE].color = tint;
        for (const auto& m : meshes_) DrawMesh(m.mesh, mats_[m.tex], MatrixIdentity());
        rlEnableBackfaceCulling();
    }
    // Shadow-map pass: everything that stands up casts; the flat pavings don't.
    void drawShadow(const Material& depth, Vector3 focus) const {
        if (!built_ || far(focus)) return;
        for (const auto& m : meshes_)
            if (m.tex != T_PAVING && m.tex != T_FORECOURT && m.tex != T_LAWN) DrawMesh(m.mesh, depth, MatrixIdentity());
    }
    // The inside of a building, for now just grass and four walls.
    void drawRoom(int kind, Color tint) {
        if (!built_) return;
        rlDisableBackfaceCulling();
        for (Material& m : mats_) m.maps[MATERIAL_MAP_DIFFUSE].color = tint;
        for (const auto& m : rooms_[kind]) DrawMesh(m.mesh, mats_[m.tex], MatrixIdentity());
        rlEnableBackfaceCulling();
    }
    bool built() const { return built_; }

private:
    struct M { int tex; Mesh mesh; };

    // The town is a few hundred metres across; don't draw it from the far side of the map.
    static bool far(Vector3 f) { return std::hypot(f.x - city::CX, f.z - 220.0f) > 1100.0f; }

    void makeTextures() {
        auto load = [&](int t, Image img, bool repeat) {
            tex_[t] = LoadTextureFromImage(img);
            UnloadImage(img);
            if (repeat) { GenTextureMipmaps(&tex_[t]); SetTextureFilter(tex_[t], TEXTURE_FILTER_TRILINEAR); SetTextureWrap(tex_[t], TEXTURE_WRAP_REPEAT); }
            else SetTextureFilter(tex_[t], TEXTURE_FILTER_BILINEAR);
        };
        load(T_BRICK, gen::brick(1), true);
        load(T_CONCRETE, gen::concrete(2), true);
        load(T_STUCCO, gen::stucco(3), true);
        load(T_SIDING0, gen::siding(Color{232, 230, 220, 255}, 4), true);
        load(T_SIDING1, gen::siding(Color{150, 184, 200, 255}, 5), true);
        load(T_SIDING2, gen::siding(Color{178, 196, 158, 255}, 6), true);
        load(T_STORE, gen::storefront(Color{206, 196, 178, 255}, Color{52, 56, 62, 255}, false, 7), true);
        load(T_DINER, gen::storefront(Color{226, 224, 214, 255}, Color{150, 154, 160, 255}, true, 8), true);
        load(T_ROOF_FLAT, gen::roofFlat(9), true);
        load(T_ROOF_TILE, gen::roofTile(10), true);
        load(T_PAVING, gen::paving(11, false), true);
        load(T_FORECOURT, gen::paving(12, true), true);
        load(T_LAWN, gen::lawn(13), true);
        load(T_SOLID, GenImageColor(4, 4, WHITE), false);
        load(T_SIGNS, gen::signs(), false);
    }

    // The flat top of a slab.
    void slabTop(Builder& b, const city::Rect& r, double S, int tex, double tile) {
        const float x0 = (float)r.x0, x1 = (float)r.x1, z0 = (float)r.z0, z1 = (float)r.z1, y = (float)S;
        const float u = (float)((x1 - x0) / tile), v = (float)((z1 - z0) / tile);
        b.quad(tex, {x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}, {0, 0}, {u, 0}, {u, v}, {0, v}, {0, 1, 0}, WHITE);
    }
    // Kerb faces down from the slab's edge to the ground.
    void slabSides(Builder& b, const city::Rect& r, double S) {
        const float x0 = (float)r.x0, x1 = (float)r.x1, z0 = (float)r.z0, z1 = (float)r.z1, y = (float)S, yl = (float)(S - 0.6);
        const Vector2 a{0.1f, 0.1f};
        const Color k{190, 190, 184, 255};
        b.quad(T_PAVING, {x0, yl, z0}, {x1, yl, z0}, {x1, y, z0}, {x0, y, z0}, a, a, a, a, {0, 0, -1}, k, 0.7f, 1.0f);
        b.quad(T_PAVING, {x1, yl, z1}, {x0, yl, z1}, {x0, y, z1}, {x1, y, z1}, a, a, a, a, {0, 0, 1}, k, 0.7f, 1.0f);
        b.quad(T_PAVING, {x0, yl, z1}, {x0, yl, z0}, {x0, y, z0}, {x0, y, z1}, a, a, a, a, {-1, 0, 0}, k, 0.7f, 1.0f);
        b.quad(T_PAVING, {x1, yl, z0}, {x1, yl, z1}, {x1, y, z1}, {x1, y, z0}, a, a, a, a, {1, 0, 0}, k, 0.7f, 1.0f);
    }
    // A block: paved all over, or a paved ring (the sidewalk) round a lawn.
    void block(Builder& b, const city::Rect& r, double S, bool lawn) {
        slabSides(b, r, S);
        if (!lawn) { slabTop(b, r, S, T_PAVING, 3.0); return; }
        const double w = city::SIDEWALK;
        slabTop(b, {r.x0, r.z0, r.x1, r.z0 + w}, S, T_PAVING, 3.0);
        slabTop(b, {r.x0, r.z1 - w, r.x1, r.z1}, S, T_PAVING, 3.0);
        slabTop(b, {r.x0, r.z0 + w, r.x0 + w, r.z1 - w}, S, T_PAVING, 3.0);
        slabTop(b, {r.x1 - w, r.z0 + w, r.x1, r.z1 - w}, S, T_PAVING, 3.0);
        slabTop(b, {r.x0 + w, r.z0 + w, r.x1 - w, r.z1 - w}, S, T_LAWN, 4.0);
    }

    static Vector3 outward(int front) {
        static const Vector3 d[4] = {{1, 0, 0}, {0, 0, 1}, {-1, 0, 0}, {0, 0, -1}};
        return d[front & 3];
    }

    void building(Builder& b, const city::Building& bl, double S) {
        const double x0 = bl.cx - bl.hx, x1 = bl.cx + bl.hx, z0 = bl.cz - bl.hz, z1 = bl.cz + bl.hz;
        const double yb = S - 0.3, top = S + bl.height;
        const Color tint{(unsigned char)std::clamp(bl.tr * 255.0, 0.0, 255.0), (unsigned char)std::clamp(bl.tg * 255.0, 0.0, 255.0),
                         (unsigned char)std::clamp(bl.tb * 255.0, 0.0, 255.0), 255};
        const bool house = bl.kind == city::HOUSE;
        int upper = T_BRICK;
        if (house) upper = T_SIDING0 + bl.style % 3;
        else if (bl.kind == city::OFFICE) upper = T_CONCRETE;
        else upper = bl.style == 1 ? T_STUCCO : T_BRICK;
        const double tileH = house ? bl.floorH : (bl.height / std::max(1, bl.floors));

        struct Side { double ax, az, bx, bz; Vector3 n; int dir; };
        const Side sides[4] = {{x1, z0, x1, z1, {1, 0, 0}, 0}, {x1, z1, x0, z1, {0, 0, 1}, 1},
                               {x0, z1, x0, z0, {-1, 0, 0}, 2}, {x0, z0, x1, z0, {0, 0, -1}, 3}};
        for (const Side& s : sides) {
            const double len = std::hypot(s.bx - s.ax, s.bz - s.az);
            const bool front = s.dir == bl.front;
            const bool shopFront = front && !house;
            if (shopFront) {
                const int shopTex = bl.kind == city::DINER ? T_DINER : T_STORE;
                const int bays = std::max(1, (int)std::lround(len / 8.0));
                b.wall(shopTex, s.ax, s.az, s.bx, s.bz, yb, S + bl.groundH, bays, 1.0 + 0.3 / bl.groundH, s.n, tint);
                if (bl.floors > 1) {
                    const int ub = std::max(1, (int)std::lround(len / 4.0));
                    b.wall(upper, s.ax, s.az, s.bx, s.bz, S + bl.groundH, top, ub, bl.floors - 1, s.n, tint, 1.0f);
                }
                if (bl.sign >= 0) {
                    const double mx = 0.5 * (s.ax + s.bx), mz = 0.5 * (s.az + s.bz);
                    b.sign(bl.sign, mx, mz, s.n, std::min(len * 0.6, 8.0), S + bl.groundH - 1.12, 1.0);
                }
            } else {
                int bays = std::max(1, (int)std::lround(len / (house ? 3.5 : 4.0)));
                if (house && front) bays = std::max(2, bays - bays % 2);         // an even count: a window each side of the door
                b.wall(upper, s.ax, s.az, s.bx, s.bz, yb, top, bays, house ? (top - yb) / tileH : bl.floors + 0.3 / tileH, s.n, tint);
            }
        }
        if (house) {
            gableRoof(b, bl, S);
            // front door and step
            const Vector3 n = outward(bl.front);
            const double mx = bl.cx + n.x * bl.hx, mz = bl.cz + n.z * bl.hz;
            const Vector3 r{n.z, 0.0f, -n.x};
            const float dw = 0.55f;
            const Color door = bl.seed % 3 == 0 ? Color{110, 44, 38, 255} : (bl.seed % 3 == 1 ? Color{44, 70, 96, 255} : Color{70, 50, 34, 255});
            b.quadSolid({(float)(mx + n.x * 0.05 - r.x * dw), (float)S, (float)(mz + n.z * 0.05 - r.z * dw)},
                        {(float)(mx + n.x * 0.05 + r.x * dw), (float)S, (float)(mz + n.z * 0.05 + r.z * dw)},
                        {(float)(mx + n.x * 0.05 + r.x * dw), (float)(S + 2.1), (float)(mz + n.z * 0.05 + r.z * dw)},
                        {(float)(mx + n.x * 0.05 - r.x * dw), (float)(S + 2.1), (float)(mz + n.z * 0.05 - r.z * dw)}, n, door);
            const double sx = std::fabs(n.x) > 0.5 ? 0.9 : 1.1, sz = std::fabs(n.z) > 0.5 ? 0.9 : 1.1;
            b.box(mx + n.x * 0.8 - sx, S, mz + n.z * 0.8 - sz, mx + n.x * 0.8 + sx, S + 0.18, mz + n.z * 0.8 + sz, Color{170, 168, 160, 255});
        } else {
            flatRoof(b, bl, S, top);
        }
    }

    void flatRoof(Builder& b, const city::Building& bl, double S, double top) {
        const float x0 = (float)(bl.cx - bl.hx), x1 = (float)(bl.cx + bl.hx), z0 = (float)(bl.cz - bl.hz), z1 = (float)(bl.cz + bl.hz), y = (float)top;
        const float u = (x1 - x0) / 4.0f, v = (z1 - z0) / 4.0f;
        b.quad(T_ROOF_FLAT, {x0, y, z0}, {x1, y, z0}, {x1, y, z1}, {x0, y, z1}, {0, 0}, {u, 0}, {u, v}, {0, v}, {0, 1, 0}, WHITE);
        // parapet round the edge
        const Color pc{150, 148, 142, 255};
        const double t = 0.3, h = 0.7;
        b.box(x0, top, z0, x1, top + h, z0 + t, pc);
        b.box(x0, top, z1 - t, x1, top + h, z1, pc);
        b.box(x0, top, z0 + t, x0 + t, top + h, z1 - t, pc);
        b.box(x1 - t, top, z0 + t, x1, top + h, z1 - t, pc);
        // rooftop units
        const int n = 1 + (int)(bl.seed % 3);
        for (int i = 0; i < n; ++i) {
            const double fx = 0.25 + 0.5 * city::h01((int)bl.seed, i, 51), fz = 0.25 + 0.5 * city::h01((int)bl.seed, i, 52);
            const double ux = x0 + (x1 - x0) * fx, uz = z0 + (z1 - z0) * fz;
            b.box(ux - 1.0, top, uz - 0.8, ux + 1.0, top + 1.1 + 0.4 * i, uz + 0.8, Color{128, 132, 136, 255});
        }
        (void)S;
    }

    void gableRoof(Builder& b, const city::Building& bl, double S) {
        const double wallTop = S + bl.height, ov = 0.4;
        const bool alongX = bl.hx >= bl.hz;                       // the ridge runs along the longer side
        const double span = alongX ? bl.hz : bl.hx;               // half width the roof has to cover
        const double rise = span * 0.62, ridgeY = wallTop + rise, eaveY = wallTop - 0.12;
        static const Color roofs[4] = {{176, 98, 76, 255}, {104, 108, 118, 255}, {132, 104, 82, 255}, {94, 98, 92, 255}};
        const Color rc = roofs[bl.seed % 4];
        const Color gable{236, 232, 222, 255};
        const double L = (alongX ? bl.hx : bl.hz) + ov, W = span + ov;
        auto slope = [&](double ax, double az, double bx, double bz, double cx_, double cz_, double dx, double dz, Vector3 n) {
            // a = eave start, b = eave end, c = ridge end, d = ridge start
            const float len = (float)(2.0 * L) / 3.0f, up = (float)std::hypot(W, rise) / 3.0f;
            b.quad(T_ROOF_TILE, {(float)ax, (float)eaveY, (float)az}, {(float)bx, (float)eaveY, (float)bz}, {(float)cx_, (float)ridgeY, (float)cz_},
                   {(float)dx, (float)ridgeY, (float)dz}, {0, up}, {len, up}, {len, 0}, {0, 0}, n, rc, 0.8f, 1.0f);
        };
        if (alongX) {
            const double xa = bl.cx - L, xb = bl.cx + L, zs = bl.cz - W, zn = bl.cz + W;
            const Vector3 nn = Vector3Normalize({0.0f, (float)W, (float)rise}), ns = Vector3Normalize({0.0f, (float)W, (float)-rise});
            slope(xa, zn, xb, zn, xb, bl.cz, xa, bl.cz, nn);
            slope(xb, zs, xa, zs, xa, bl.cz, xb, bl.cz, ns);
            for (int side = -1; side <= 1; side += 2) {
                const float x = (float)(bl.cx + side * bl.hx);
                const Vector3 n{(float)side, 0, 0};
                const float u = (float)(2.0 * bl.hz / 4.0);
                const Vector2 lo0{0, 0.20f}, lo1{u, 0.20f}, ap{u * 0.5f, 0.02f};
                b.quad(T_SIDING0, {x, (float)wallTop, (float)(bl.cz - bl.hz)}, {x, (float)wallTop, (float)(bl.cz + bl.hz)},
                       {x, (float)ridgeY, (float)bl.cz}, {x, (float)ridgeY, (float)bl.cz}, lo0, lo1, ap, ap, n, gable, 0.85f, 1.0f);
            }
        } else {
            const double za = bl.cz - L, zb = bl.cz + L, xw = bl.cx - W, xe = bl.cx + W;
            const Vector3 ne = Vector3Normalize({(float)rise, (float)W, 0.0f}), nw = Vector3Normalize({(float)-rise, (float)W, 0.0f});
            slope(xe, zb, xe, za, bl.cx, za, bl.cx, zb, ne);
            slope(xw, za, xw, zb, bl.cx, zb, bl.cx, za, nw);
            for (int side = -1; side <= 1; side += 2) {
                const float z = (float)(bl.cz + side * bl.hz);
                const Vector3 n{0, 0, (float)side};
                const float u = (float)(2.0 * bl.hx / 4.0);
                const Vector2 lo0{0, 0.20f}, lo1{u, 0.20f}, ap{u * 0.5f, 0.02f};
                b.quad(T_SIDING0, {(float)(bl.cx - bl.hx), (float)wallTop, z}, {(float)(bl.cx + bl.hx), (float)wallTop, z},
                       {(float)bl.cx, (float)ridgeY, z}, {(float)bl.cx, (float)ridgeY, z}, lo0, lo1, ap, ap, n, gable, 0.85f, 1.0f);
            }
        }
    }

    void petrol(Builder& b, const city::Petrol& p, double S) {
        const Color white{232, 232, 228, 255}, red{196, 34, 34, 255}, grey{110, 112, 116, 255};
        // canopy: a slab on four pillars, white with a red band round the edge
        const double cy = p.canopyY;
        b.box(p.canopyCx - p.canopyHx, S + cy - 0.55, p.canopyCz - p.canopyHz, p.canopyCx + p.canopyHx, S + cy, p.canopyCz + p.canopyHz, white);
        b.box(p.canopyCx - p.canopyHx - 0.03, S + cy - 0.55, p.canopyCz - p.canopyHz - 0.03, p.canopyCx + p.canopyHx + 0.03, S + cy - 0.3,
              p.canopyCz + p.canopyHz + 0.03, red);
        // underside, so the canopy isn't hollow from below
        const float ux0 = (float)(p.canopyCx - p.canopyHx), ux1 = (float)(p.canopyCx + p.canopyHx);
        const float uz0 = (float)(p.canopyCz - p.canopyHz), uz1 = (float)(p.canopyCz + p.canopyHz), uy = (float)(S + cy - 0.55);
        b.quadSolid({ux0, uy, uz0}, {ux0, uy, uz1}, {ux1, uy, uz1}, {ux1, uy, uz0}, {0, -1, 0}, Color{200, 200, 196, 255});
        for (const city::Rect& r : p.pillars) b.box(r.x0, S, r.z0, r.x1, S + cy - 0.55, r.z1, grey);
        for (const city::Rect& r : p.islands) b.box(r.x0, S, r.z0, r.x1, S + 0.16, r.z1, Color{176, 176, 170, 255});
        for (const city::Rect& r : p.pumps) {
            b.box(r.x0, S + 0.16, r.z0, r.x1, S + 1.55, r.z1, red);
            b.box(r.x0 - 0.02, S + 1.55, r.z0 - 0.02, r.x1 + 0.02, S + 1.75, r.z1 + 0.02, white);          // light box on top
            const float cx = (float)(0.5 * (r.x0 + r.x1));
            for (int side = -1; side <= 1; side += 2) {                                                     // display on each long face
                const float z = (float)(side > 0 ? r.z1 + 0.012 : r.z0 - 0.012);
                const Vector3 n{0, 0, (float)side};
                b.quadSolid({cx - 0.28f, (float)S + 0.95f, z}, {cx + 0.28f, (float)S + 0.95f, z}, {cx + 0.28f, (float)S + 1.4f, z},
                            {cx - 0.28f, (float)S + 1.4f, z}, n, Color{30, 44, 40, 255});   // (a dark display)
            }
        }
        // price sign on a pole by the road: one slab with a panel on each face, turned to the traffic on the main street
        b.box(p.poleX - 0.16, S, p.poleZ - 0.16, p.poleX + 0.16, S + 3.9, p.poleZ + 0.16, grey);
        b.box(p.poleX - 1.6, S + 3.9, p.poleZ - 0.18, p.poleX + 1.6, S + 7.3, p.poleZ + 0.18, Color{40, 42, 46, 255});
        for (int side : {1, 3}) {
            const Vector3 n = outward(side);
            b.sign(city::S_PETROL, p.poleX, p.poleZ, n, 3.1, S + 6.0, 1.25, 0.2);
            b.sign(city::S_PRICES, p.poleX, p.poleZ, n, 3.1, S + 4.0, 1.9, 0.2);
        }
        b.sign(city::S_PETROL, p.canopyCx, p.canopyCz - p.canopyHz, {0, 0, -1}, 5.0, S + p.canopyY - 0.5, 0.65, 0.07);   // on the canopy edge
    }

    void room(Builder& b, int kind) {
        const RoomSize r = roomSize(kind);
        const Vector2 o = roomOrigin(kind);
        const float x0 = o.x - r.w * 0.5f, x1 = o.x + r.w * 0.5f, z0 = o.y - r.d * 0.5f, z1 = o.y + r.d * 0.5f, h = r.h;
        const Color wallc{226, 216, 196, 255};
        b.quad(T_LAWN, {x0 - 6, 0, z0 - 6}, {x1 + 6, 0, z0 - 6}, {x1 + 6, 0, z1 + 6}, {x0 - 6, 0, z1 + 6}, {0, 0}, {(x1 - x0 + 12) / 4, 0},
               {(x1 - x0 + 12) / 4, (z1 - z0 + 12) / 4}, {0, (z1 - z0 + 12) / 4}, {0, 1, 0}, WHITE);
        b.quadSolid({x0, 0, z0}, {x1, 0, z0}, {x1, h, z0}, {x0, h, z0}, {0, 0, 1}, wallc, 0.9f, 1.0f);     // south (the door)
        b.quadSolid({x1, 0, z1}, {x0, 0, z1}, {x0, h, z1}, {x1, h, z1}, {0, 0, -1}, wallc, 0.9f, 1.0f);    // north
        b.quadSolid({x0, 0, z1}, {x0, 0, z0}, {x0, h, z0}, {x0, h, z1}, {1, 0, 0}, wallc, 0.9f, 1.0f);     // west
        b.quadSolid({x1, 0, z0}, {x1, 0, z1}, {x1, h, z1}, {x1, h, z0}, {-1, 0, 0}, wallc, 0.9f, 1.0f);    // east
        const float dz = z0 + 0.03f;                                                                          // the door and its sign
        b.quadSolid({o.x - 0.6f, 0, dz}, {o.x + 0.6f, 0, dz}, {o.x + 0.6f, 2.2f, dz}, {o.x - 0.6f, 2.2f, dz}, {0, 0, 1}, Color{92, 62, 40, 255});
        b.sign(14, o.x, z0, {0, 0, 1}, 1.3, 2.35, 0.45, 0.04);
    }

    void lamp(Builder& b, const city::Lamp& l, double R, double S) {
        (void)R;
        const Color pole{44, 48, 52, 255}, head{236, 230, 196, 255};
        const double h = 6.6;
        b.box(l.x - 0.08, S, l.z - 0.08, l.x + 0.08, S + h, l.z + 0.08, pole);
        const Vector3 d = outward(l.facing);
        const double ex = l.x + d.x * 1.5, ez = l.z + d.z * 1.5;
        b.box(std::min(l.x, ex) - 0.06, S + h - 0.12, std::min(l.z, ez) - 0.06, std::max(l.x, ex) + 0.06, S + h, std::max(l.z, ez) + 0.06, pole);
        b.box(ex - 0.28, S + h - 0.2, ez - 0.28, ex + 0.28, S + h - 0.1, ez + 0.28, head);
    }

    Texture2D tex_[T_COUNT]{};
    Material mats_[T_COUNT]{};
    std::vector<M> meshes_;
    std::vector<M> rooms_[city::ROOM_COUNT];
    float base_ = 0.0f;
    bool built_ = false;
};

inline Town& town() {
    static Town t;
    return t;
}

}  // namespace citymesh