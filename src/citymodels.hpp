// The real buildings: houses, townhouses, the Brightwood Store, the school, the factory, the shop rows and the benches.
// Each GLB is loaded once; its many little meshes are merged into one mesh per material (a house has 64 of them), and
// the town just draws that few meshes again for every copy. Collision comes from the models themselves: the wall
// geometry is rasterised onto a grid, and the filled-in footprint becomes a handful of boxes.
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

namespace citymodels {

class Models {
public:
    void load(const std::string& dir) {
        const city::Plan& plan = city::plan();
        for (int m = 0; m < city::MODEL_COUNT; ++m) {
            bool used = false;
            for (const city::ModelPlacement& p : plan.models) if (p.model == m) used = true;
            if (!used) continue;
            Entry& e = entries_[m];
            const city::ModelDef& d = city::kModels[m];
            e.model = LoadModel((dir + d.file).c_str());
            if (e.model.meshCount <= 0) { TraceLog(LOG_WARNING, "CITY: could not load %s", d.file); continue; }
            for (int i = 0; i < e.model.materialCount; ++i) {              // smooth distant textures
                Texture2D& t = e.model.materials[i].maps[MATERIAL_MAP_DIFFUSE].texture;
                if (t.id > 0 && t.mipmaps <= 1) GenTextureMipmaps(&t);
                if (t.id > 0) SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
            }
            for (int i = 0; i < e.model.materialCount; ++i) e.baseColor.push_back(e.model.materials[i].maps[MATERIAL_MAP_DIFFUSE].color);
            const BoundingBox bb = GetModelBoundingBox(e.model);
            e.pivot = {0.5f * (bb.min.x + bb.max.x), d.baseRaw, 0.5f * (bb.min.z + bb.max.z)};
            if (m != city::M_BENCH) footprint(e, d);
            merge(e);
            e.ok = true;
            TraceLog(LOG_INFO, "CITY: %s: %zu merged meshes, %zu footprint boxes", d.file, e.groups.size(), e.boxes.size());
        }
        // one transform per placement, and the collision boxes in the world
        const float gy = (float)world::citySidewalkY() + 0.06f;           // a hair above the slab so the models' own ground doesn't flicker with it
        for (const city::ModelPlacement& p : plan.models) {
            const Entry& e = entries_[p.model];
            if (!e.ok) continue;
            const city::ModelDef& d = city::kModels[p.model];
            const int k = (p.facing - d.front) & 3;
            Matrix mx = MatrixTranslate(-e.pivot.x, -e.pivot.y, -e.pivot.z);
            mx = MatrixMultiply(mx, MatrixScale(d.scale, d.scale, d.scale));
            mx = MatrixMultiply(mx, MatrixRotateY(-k * PI / 2.0f));
            mx = MatrixMultiply(mx, MatrixTranslate((float)p.x, gy, (float)p.z));
            Instance in{p.model, mx, Vector3{(float)p.x, gy, (float)p.z}, p.tr, p.tg, p.tb};
            instances_.push_back(in);
            for (const city::Rect& r : e.boxes) {                           // footprint boxes -> world
                double ax = r.x0, az = r.z0, bx = r.x1, bz = r.z1;
                city::quarterTurns(k, ax, az); city::quarterTurns(k, bx, bz);
                city::modelBlockers().push_back({p.x + std::min(ax, bx), p.z + std::min(az, bz), p.x + std::max(ax, bx), p.z + std::max(az, bz)});
            }
        }
    }

    void release() {
        for (Entry& e : entries_) {
            for (Group& g : e.groups) UnloadMesh(g.mesh);
            if (e.ok) UnloadModel(e.model);
            e = Entry{};
        }
        instances_.clear();
    }

    // Main pass. `tint` is the world's day/night colour.
    void draw(Color tint, Vector3 focus) {
        const bool recv = shadow::system().ready();
        for (const Instance& in : instances_) {
            if (std::hypot(in.at.x - focus.x, in.at.z - focus.z) > 650.0f) continue;
            Entry& e = entries_[in.model];
            const Color c{(unsigned char)(tint.r * in.tr), (unsigned char)(tint.g * in.tg), (unsigned char)(tint.b * in.tb), 255};
            for (const Group& g : e.groups) {
                Material mat = e.model.materials[g.mat];
                if (recv) mat.shader = shadow::system().receiverShader();
                const Color b = e.baseColor[(std::size_t)g.mat];
                mat.maps[MATERIAL_MAP_DIFFUSE].color = Color{(unsigned char)(c.r * b.r / 255), (unsigned char)(c.g * b.g / 255), (unsigned char)(c.b * b.b / 255), b.a};
                DrawMesh(g.mesh, mat, in.m);
            }
        }
    }
    // Shadow-map pass: things within reach of the shadow map cast.
    void drawShadow(const Material& depth, Vector3 focus) const {
        for (const Instance& in : instances_) {
            if (in.model == city::M_BENCH) continue;
            if (std::hypot(in.at.x - focus.x, in.at.z - focus.z) > shadow::kRadius * 1.7f + 60.0f) continue;
            for (const Group& g : entries_[in.model].groups) DrawMesh(g.mesh, depth, in.m);
        }
    }

private:
    struct Group { Mesh mesh; int mat; };
    struct Entry {
        bool ok = false;
        Model model{};
        Vector3 pivot{};                       // footprint centre (x, z) and floor level (y), in model units
        std::vector<Group> groups;
        std::vector<city::Rect> boxes;         // footprint, metres, relative to the pivot, unrotated
        std::vector<Color> baseColor;          // each material's own colour (the dark glass of the house windows, say)
    };
    struct Instance { int model; Matrix m; Vector3 at; float tr, tg, tb; };

    // Merge every mesh that uses the same material into one (up to the 16-bit index limit).
    static void merge(Entry& e) {
        const Model& md = e.model;
        for (int mat = 0; mat < md.materialCount; ++mat) {
            std::vector<float> pos, nor, uv;
            std::vector<unsigned char> col;
            std::vector<unsigned short> idx;
            bool anyColor = false;
            auto flush = [&]() {
                if (idx.empty()) return;
                Mesh m{};
                m.vertexCount = (int)(pos.size() / 3);
                m.triangleCount = (int)(idx.size() / 3);
                m.vertices = static_cast<float*>(MemAlloc((unsigned)(pos.size() * sizeof(float))));
                m.normals = static_cast<float*>(MemAlloc((unsigned)(nor.size() * sizeof(float))));
                m.texcoords = static_cast<float*>(MemAlloc((unsigned)(uv.size() * sizeof(float))));
                m.indices = static_cast<unsigned short*>(MemAlloc((unsigned)(idx.size() * sizeof(unsigned short))));
                std::memcpy(m.vertices, pos.data(), pos.size() * sizeof(float));
                std::memcpy(m.normals, nor.data(), nor.size() * sizeof(float));
                std::memcpy(m.texcoords, uv.data(), uv.size() * sizeof(float));
                std::memcpy(m.indices, idx.data(), idx.size() * sizeof(unsigned short));
                if (anyColor) { m.colors = static_cast<unsigned char*>(MemAlloc((unsigned)col.size())); std::memcpy(m.colors, col.data(), col.size()); }
                UploadMesh(&m, false);
                e.groups.push_back({m, mat});
                pos.clear(); nor.clear(); uv.clear(); col.clear(); idx.clear(); anyColor = false;
            };
            for (int i = 0; i < md.meshCount; ++i) {
                if (md.meshMaterial[i] != mat) continue;
                const Mesh& m = md.meshes[i];
                if (m.vertices == nullptr || m.vertexCount <= 0) continue;
                if ((int)(pos.size() / 3) + m.vertexCount > 65000) flush();
                const unsigned short base = (unsigned short)(pos.size() / 3);
                pos.insert(pos.end(), m.vertices, m.vertices + 3 * m.vertexCount);
                if (m.normals) nor.insert(nor.end(), m.normals, m.normals + 3 * m.vertexCount); else nor.insert(nor.end(), 3 * (std::size_t)m.vertexCount, 0.0f);
                if (m.texcoords) uv.insert(uv.end(), m.texcoords, m.texcoords + 2 * m.vertexCount); else uv.insert(uv.end(), 2 * (std::size_t)m.vertexCount, 0.0f);
                if (m.colors) { anyColor = true; col.insert(col.end(), m.colors, m.colors + 4 * m.vertexCount); }
                else col.insert(col.end(), 4 * (std::size_t)m.vertexCount, (unsigned char)255);
                if (m.indices) for (int t = 0; t < 3 * m.triangleCount; ++t) idx.push_back((unsigned short)(base + m.indices[t]));
                else for (int t = 0; t < m.vertexCount; ++t) idx.push_back((unsigned short)(base + t));
            }
            flush();
        }
    }

    // Collision footprint: rasterise everything between knee and head height onto a grid, fill in the inside of walled
    // areas, and cover what is left with as few rectangles as possible.
    static void footprint(Entry& e, const city::ModelDef& d) {
        const float s = d.scale;
        const Model& md = e.model;
        std::vector<Vector3> tris;                                                  // metres, relative to the pivot, floor at y = 0
        float lox = 1e9f, hix = -1e9f, loz = 1e9f, hiz = -1e9f;
        for (int i = 0; i < md.meshCount; ++i) {
            const Mesh& m = md.meshes[i];
            if (!m.vertices) continue;
            const int n = m.indices ? 3 * m.triangleCount : m.vertexCount;
            for (int t = 0; t < n; ++t) {
                const int v = m.indices ? m.indices[t] : t;
                const Vector3 q{(m.vertices[3 * v] - e.pivot.x) * s, (m.vertices[3 * v + 1] - e.pivot.y) * s, (m.vertices[3 * v + 2] - e.pivot.z) * s};
                tris.push_back(q);
                lox = std::min(lox, q.x); hix = std::max(hix, q.x); loz = std::min(loz, q.z); hiz = std::max(hiz, q.z);
            }
        }
        if (tris.empty()) return;
        const float cell = std::clamp(std::max(hix - lox, hiz - loz) / 150.0f, 0.3f, 0.8f);
        const int W = (int)std::ceil((hix - lox) / cell) + 4, H = (int)std::ceil((hiz - loz) / cell) + 4;
        std::vector<char> wall((std::size_t)W * H, 0);
        auto mark = [&](float x, float z) {
            const int gx = (int)std::floor((x - lox) / cell) + 2, gz = (int)std::floor((z - loz) / cell) + 2;
            if (gx >= 0 && gx < W && gz >= 0 && gz < H) wall[(std::size_t)gz * W + gx] = 1;
        };
        const float yLo = 0.6f, yHi = 2.2f;                                         // knee to head: walls, not roofs, floors or porch roofs
        for (std::size_t t = 0; t + 2 < tris.size(); t += 3) {
            const Vector3 &a = tris[t], &b = tris[t + 1], &c = tris[t + 2];
            if (std::max({a.y, b.y, c.y}) < yLo || std::min({a.y, b.y, c.y}) > yHi) continue;
            const float edge = std::max({Vector3Distance(a, b), Vector3Distance(b, c), Vector3Distance(a, c)});
            const int n = std::clamp((int)std::ceil(edge / (cell * 0.5f)), 1, 400);
            for (int i = 0; i <= n; ++i)
                for (int j = 0; j <= n - i; ++j) {
                    const float u = (float)i / n, v = (float)j / n;
                    const Vector3 p{a.x + (b.x - a.x) * u + (c.x - a.x) * v, a.y + (b.y - a.y) * u + (c.y - a.y) * v, a.z + (b.z - a.z) * u + (c.z - a.z) * v};
                    if (p.y >= yLo && p.y <= yHi) mark(p.x, p.z);
                }
        }
        // what the outside can reach is open ground; everything else is building
        std::vector<char> open((std::size_t)W * H, 0);
        std::vector<int> stack{0};
        open[0] = 1;
        while (!stack.empty()) {
            const int cur = stack.back(); stack.pop_back();
            const int cx = cur % W, cz = cur / W;
            const int nb[4][2] = {{cx + 1, cz}, {cx - 1, cz}, {cx, cz + 1}, {cx, cz - 1}};
            for (const auto& q : nb) {
                if (q[0] < 0 || q[0] >= W || q[1] < 0 || q[1] >= H) continue;
                const std::size_t id = (std::size_t)q[1] * W + q[0];
                if (open[id] || wall[id]) continue;
                open[id] = 1;
                stack.push_back((int)id);
            }
        }
        std::vector<char> solid((std::size_t)W * H, 0);
        for (std::size_t i = 0; i < solid.size(); ++i) solid[i] = open[i] ? 0 : 1;
        // rows of solid cells -> rectangles, merged with the same run in the next row
        struct Run { int x0, x1, z0, z1; bool live; };
        std::vector<Run> runs, done;
        for (int z = 0; z < H; ++z) {
            std::vector<Run> row;
            for (int x = 0; x < W;) {
                if (!solid[(std::size_t)z * W + x]) { ++x; continue; }
                int x1 = x;
                while (x1 + 1 < W && solid[(std::size_t)z * W + x1 + 1]) ++x1;
                row.push_back({x, x1, z, z, true});
                x = x1 + 1;
            }
            for (Run& r : runs) r.live = false;
            for (Run& r : row) {
                bool merged = false;
                for (Run& p : runs)
                    if (p.z1 == z - 1 && p.x0 == r.x0 && p.x1 == r.x1) { p.z1 = z; p.live = true; r.live = false; merged = true; break; }
                if (!merged) runs.push_back(r);
            }
            std::vector<Run> still;
            for (Run& r : runs) (r.live || r.z1 == z ? still : done).push_back(r);
            runs.swap(still);
        }
        for (Run& r : runs) done.push_back(r);
        for (const Run& r : done)
            e.boxes.push_back({lox + (r.x0 - 2) * cell, loz + (r.z0 - 2) * cell, lox + (r.x1 + 1 - 2) * cell, loz + (r.z1 + 1 - 2) * cell});
    }

    Entry entries_[city::MODEL_COUNT];
    std::vector<Instance> instances_;
};

inline Models& models() {
    static Models m;
    return m;
}

}  // namespace citymodels