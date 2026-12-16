// Trees, grass and leaf litter with distance-based detail. Assets are baked by tools/prep_assets.py.
// Detail fades in steps with distance from the player:
//   trees: full model -> thinned -> very sparse leaf cards -> flat picture of the tree (merged per chunk)
//   grass: full clump -> thinner clump -> a few broad blades -> nothing (the ground is already green)
// Every model is drawn instanced: one draw call per mesh per frame, however many copies there are.
// Trees and grass sway in the wind (vertex shader), trees cast projected shadows that follow the sun, and
// leaves now and then drift down from nearby broadleaf trees. Leaf litter thins out with distance like the rest.
#pragma once
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "world.hpp"

namespace veg {
// Every detail step starts much further out than before, so nothing pops in right in front of the player.
// kTreeHi is where the very first drop in detail happens (full model -> thinned), kTreeNear the last (model -> flat picture).
inline constexpr float kTreeHi = 65.0f, kTreeMid = 110.0f, kTreeNear = 170.0f;
inline constexpr float kGrassHi = 30.0f, kGrassMid = 50.0f, kGrassFar = 80.0f, kLitterFar = 80.0f;
inline constexpr float kShadowDist = 70.0f, kLeafDist = 45.0f;
inline constexpr int kMaxLeaves = 70;
inline constexpr float kTreeCell = 7.5f, kGrassCell = 16.0f, kGrassStep = 1.15f;

enum Variant { CONIFER0, CONIFER1, CONIFER2, OAK0, OAK1, OAK2, STREET0, STREET1, TREE_KINDS };

struct Tree { Vector3 pos, up; Matrix xf, litterXf; int variant; float height, radius, litterRank, gx, gz; bool litter; };
struct ChunkVeg { std::vector<Tree> trees; Mesh farMesh{}; };

// Wind: sways things more the higher up the model a vertex is (squared, so trunks and roots stay put), with slow
// gusts rolling across the land and a faster flutter on top. 'base' is the instance origin so each tree moves as one.
inline const char* kWindGlsl = R"(
uniform float uTime; uniform float uAmp; uniform float uInvH;
vec3 windOffset(vec3 base, vec3 wp, float localY) {
    float t = clamp(localY * uInvH, 0.0, 1.0); t *= t;
    float gust = 0.65 + 0.35 * sin(uTime * 0.45 + base.x * 0.02 + base.z * 0.017);
    float ph = uTime * 1.5 + base.x * 0.11 + base.z * 0.08;
    float sway = (0.55 + 0.45 * sin(ph) + 0.25 * sin(ph * 2.3 + 1.7)) * gust;
    float fl = sin(uTime * 6.5 + wp.x * 1.3 + wp.y * 2.1 + wp.z * 0.9) * 0.10;
    return vec3(0.82 * sway + fl, fl * 0.5, 0.57 * sway - fl) * uAmp * t;
}
)";
inline const char* kVs = R"(#version 330
in vec3 vertexPosition; in vec2 vertexTexCoord; in vec4 vertexColor;
in mat4 instanceTransform;
uniform mat4 mvp;
out vec2 uv; out vec4 col;
void main() {
    uv = vertexTexCoord; col = vertexColor;
    vec4 wp = instanceTransform * vec4(vertexPosition, 1.0);
    wp.xyz += windOffset(instanceTransform[3].xyz, wp.xyz, vertexPosition.y);
    gl_Position = mvp * wp;
}
)";
// Shadows: one soft, dappled canopy-shaped patch per tree, laid on the ground on the side away from the sun.
// (Projecting the real leaf cards piled up into solid black streaks and broke on steep slopes.)
inline const char* kShadowVs = R"(#version 330
in vec3 vertexPosition; in vec2 vertexTexCoord;
in mat4 instanceTransform;
uniform mat4 mvp;
out vec2 uv; out vec2 wxz;
void main() {
    uv = vertexTexCoord;
    vec4 w = instanceTransform * vec4(vertexPosition, 1.0);
    wxz = w.xz;
    gl_Position = mvp * w;
}
)";
inline const char* kShadowFs = R"(#version 330
in vec2 uv; in vec2 wxz;
uniform float uAlpha; uniform float uTime;
out vec4 finalColor;
float h(vec2 p) { return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453); }
float vn(vec2 p) {
    vec2 i = floor(p), f = fract(p); f = f * f * (3.0 - 2.0 * f);
    return mix(mix(h(i), h(i + vec2(1, 0)), f.x), mix(h(i + vec2(0, 1)), h(i + vec2(1, 1)), f.x), f.y);
}
void main() {
    float edge = 1.0 - smoothstep(0.2, 1.0, length(uv));
    float d = 0.5 * vn(wxz * 1.3 + vec2(uTime * 0.35, uTime * 0.2)) + 0.5 * vn(wxz * 3.1 - vec2(uTime * 0.5, 0.0));
    finalColor = vec4(0.0, 0.015, 0.0, uAlpha * edge * (0.5 + 0.7 * d));   // dappled, light shimmering through leaves
}
)";
inline const char* kFs = R"(#version 330
in vec2 uv; in vec4 col;
uniform sampler2D texture0; uniform vec4 colDiffuse;
out vec4 finalColor;
void main() {
    vec4 t = texture(texture0, uv);
    if (t.a < 0.35) discard;
    finalColor = vec4(t.rgb * col.rgb * colDiffuse.rgb, 1.0);
}
)";
// Far trees: the normal holds the tree's chunk-local position; trees close enough to be models are dropped.
inline const char* kFarVs = R"(#version 330
in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal;
uniform mat4 mvp; uniform vec2 focus; uniform float nearDist;
out vec2 uv;
void main() {
    uv = vertexTexCoord;
    gl_Position = distance(vertexNormal.xz, focus) < nearDist ? vec4(2.0, 2.0, 2.0, 1.0) : mvp * vec4(vertexPosition, 1.0);
}
)";
inline const char* kFarFs = R"(#version 330
in vec2 uv;
uniform sampler2D texture0; uniform vec4 colDiffuse;
out vec4 finalColor;
void main() {
    vec4 t = texture(texture0, uv);
    if (t.a < 0.3) discard;
    finalColor = vec4(t.rgb * colDiffuse.rgb, 1.0);
}
)";

class Vegetation {
public:
    void load(const std::string& dir) {
        dir_ = dir;
        auto withWind = [](const char* src) {
            std::string out = src;
            out.insert(out.find('\n') + 1, kWindGlsl);
            return out;
        };
        shader_ = LoadShaderFromMemory(withWind(kVs).c_str(), kFs);
        shader_.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocationAttrib(shader_, "instanceTransform");
        mainLocs_.time = GetShaderLocation(shader_, "uTime"); mainLocs_.amp = GetShaderLocation(shader_, "uAmp");
        mainLocs_.invH = GetShaderLocation(shader_, "uInvH");
        shadowMat_ = LoadMaterialDefault();
        shadowMat_.shader = LoadShaderFromMemory(kShadowVs, kShadowFs);
        shadowMat_.shader.locs[SHADER_LOC_MATRIX_MODEL] = GetShaderLocationAttrib(shadowMat_.shader, "instanceTransform");
        shadowTimeLoc_ = GetShaderLocation(shadowMat_.shader, "uTime");
        alphaLoc_ = GetShaderLocation(shadowMat_.shader, "uAlpha");
        // unit square on the ground; its texcoords run -1..1 so the shader can soften the edge
        shadowQuad_ = upload({-1, 0, -1, -1, 0, 1, 1, 0, 1, -1, 0, -1, 1, 0, 1, 1, 0, -1},
                             {-1, -1, -1, 1, 1, 1, -1, -1, 1, 1, 1, -1}, {});
        farMat_ = LoadMaterialDefault();
        farMat_.shader = LoadShaderFromMemory(kFarVs, kFarFs);
        focusLoc_ = GetShaderLocation(farMat_.shader, "focus");
        nearLoc_ = GetShaderLocation(farMat_.shader, "nearDist");
        static const char* names[TREE_KINDS] = {"conifer0", "conifer1", "conifer2", "oak0", "oak1", "oak2", "street0", "street1"};
        for (int i = 0; i < TREE_KINDS; ++i) {
            trees_[i].hi = read(std::string(names[i]) + "_hi");
            trees_[i].lo = read(std::string(names[i]) + "_lo");
            trees_[i].sparse = read(std::string(names[i]) + "_sp");
        }
        static const char* grass[2] = {"grass_fresh", "grass_dried"};
        for (int i = 0; i < 2; ++i) {
            grass_[i].hi = read(std::string(grass[i]) + "_hi");
            grass_[i].lo = read(std::string(grass[i]) + "_lo");
            grass_[i].sparse = read(std::string(grass[i]) + "_far");
        }
        litter_ = read("litter");
        loadImpostors();
        ready_ = true;
    }

    void shutdown() {
        if (!ready_) return;
        auto drop = [](Model3& m) { for (Part& p : m.parts) UnloadMesh(p.mesh); m.parts.clear(); };
        for (auto& t : trees_) { drop(t.hi); drop(t.lo); drop(t.sparse); }
        for (auto& g : grass_) { drop(g.hi); drop(g.lo); drop(g.sparse); }
        drop(litter_);
        for (auto& entry : mats_) {
            UnloadTexture(entry.second.maps[MATERIAL_MAP_DIFFUSE].texture);
            MemFree(entry.second.maps);
        }
        mats_.clear();
        UnloadShader(shader_);
        UnloadMaterial(shadowMat_);
        UnloadMesh(shadowQuad_);
        UnloadMaterial(farMat_);
        cells_.clear();
        ready_ = false;
    }

    // Trees of one terrain chunk, plus their merged far-away stand-ins. Positions are world space.
    ChunkVeg buildChunk(int cx, int cz, float size) const {
        ChunkVeg out;
        if (!ready_) return out;
        const float x0 = cx * size, z0 = cz * size;
        std::vector<float> v, t;
        std::vector<float> nrm;
        // cells are owned by the chunk containing their origin, so no tree appears twice
        for (int gz = (int)std::ceil(z0 / kTreeCell); gz * kTreeCell < z0 + size; ++gz) {
            for (int gx = (int)std::ceil(x0 / kTreeCell); gx * kTreeCell < x0 + size; ++gx) {
                const double x = (gx + 0.1 + 0.8 * world::hash2(gx * 3 + 1, gz)) * kTreeCell;
                const double z = (gz + 0.1 + 0.8 * world::hash2(gx, gz * 3 + 2)) * kTreeCell;
                const double density = world::smooth(-0.3, 0.25, world::fbm(x * 0.008 + 41, z * 0.008 - 13, 2));
                if (world::hash2(gx + 917, gz - 311) > 0.2 + 0.75 * density) continue;
                if (!open(x, z, 32.0)) continue;
                const world::TerrainSample ts = world::terrainSample(x, z);
                if (ts.road > 0.6 || ts.h > 310) continue;
                const double sx = world::terrainH(x + 3, z) - ts.h, sz = world::terrainH(x, z + 3) - ts.h;
                if (std::hypot(sx, sz) > 2.8) continue;       // cliffs stay bare

                // Mountains are almost all conifer; the lowlands are mixed with a few conifers.
                const double mount = world::smooth(65, 125, ts.h);
                const double pick = world::hash2(gx - 53, gz + 71), which = world::hash2(gx + 5, gz + 1009);
                int k;
                if (pick < 0.2 + 0.75 * mount) k = CONIFER0 + (int)(which * 3);
                else if (which < 0.6) k = OAK0 + (int)(which / 0.6 * 3);
                else k = STREET0 + (int)((which - 0.6) / 0.4 * 2);
                k = std::clamp(k, 0, TREE_KINDS - 1);

                const Model3& m = trees_[k].hi;
                if (m.parts.empty()) continue;
                const float s = 0.8f + 0.4f * (float)world::hash2(gx + 33, gz + 44);
                const float yaw = 2 * PI * (float)world::hash2(gx - 9, gz - 8);
                Tree tr{};
                tr.pos = {(float)x, (float)world::meshH(x, z) - 0.15f, (float)z};
                tr.variant = k;
                tr.height = m.height * s;
                tr.radius = m.radius * s;
                tr.xf = place(tr.pos, yaw, s, {0, 1, 0});
                tr.gx = (float)(sx / 3.0);                       // ground slope under the tree, for its shadow
                tr.gz = (float)(sz / 3.0);
                tr.up = Vector3Normalize({-tr.gx, 1.0f, -tr.gz});
                tr.litterRank = (float)world::hash2(gx + 61, gz - 29);
                tr.litter = k >= OAK0 && world::hash2(gx + 2, gz + 6) < 0.7;      // oak leaves under broadleaf trees
                if (tr.litter) {
                    const double lx = x + 0.7, lz = z + 0.5;
                    tr.litterXf = place({(float)lx, (float)world::meshH(lx, lz) + 0.03f, (float)lz}, yaw, 1.0f + s * 0.4f, normal(lx, lz));
                }
                out.trees.push_back(tr);
                impostor(v, t, nrm, {tr.pos.x - x0, tr.pos.y, tr.pos.z - z0}, tr.height, tr.height * aspect_[k], yaw, k);
            }
        }
        out.farMesh = upload(v, t, {}, nrm);
        return out;
    }

    static void unload(ChunkVeg& cv) {
        if (cv.farMesh.vertexCount > 0) UnloadMesh(cv.farMesh);
        cv = ChunkVeg{};
    }

    // time: seconds of game time (stops when paused). sunDir points towards the sun; shadowAlpha 0 = no shadows (night).
    void begin(Vector3 focus, const Camera3D& cam, Color tint, float time = 0.0f,
               Vector3 sunDir = {0.4f, 0.8f, 0.3f}, float shadowAlpha = 0.0f) {
        focus_ = focus;
        time_ = time;
        sun_ = sunDir;
        shadowA_ = shadowAlpha;
        cand_.clear();
        SetShaderValue(shader_, mainLocs_.time, &time_, SHADER_UNIFORM_FLOAT);
        shadowQueue_.clear();
        SetShaderValue(shadowMat_.shader, shadowTimeLoc_, &time_, SHADER_UNIFORM_FLOAT);
        SetShaderValue(shadowMat_.shader, alphaLoc_, &shadowA_, SHADER_UNIFORM_FLOAT);
        eye_ = cam.position;
        fwd_ = Vector2Normalize({cam.target.x - cam.position.x, cam.target.z - cam.position.z});
        tint_ = tint;
        for (auto& entry : mats_) entry.second.maps[MATERIAL_MAP_DIFFUSE].color = tint;
        farMat_.maps[MATERIAL_MAP_DIFFUSE].color = tint;
        rlDisableBackfaceCulling();
    }
    // Draws everything queued by drawChunk() and drawGrass().
    void end() {
        updateLeaves();
        if (shadowA_ > 0.01f) {                           // shadows first, without writing depth, so grass draws over them
            rlDisableDepthMask();
            if (!shadowQueue_.empty())
                DrawMeshInstanced(shadowQuad_, shadowMat_, shadowQueue_.data(), (int)shadowQueue_.size());
            rlEnableDepthMask();
        }
        for (int k = 0; k < TREE_KINDS; ++k) {
            const float a = treeSway(k);
            flush(trees_[k].hi, a); flush(trees_[k].lo, a); flush(trees_[k].sparse, a);
        }
        for (auto& g : grass_) { flush(g.hi, kGrassSway); flush(g.lo, kGrassSway); flush(g.sparse, kGrassSway); }
        flush(litter_, 0.0f);
        rlEnableBackfaceCulling();
    }

    void drawChunk(const ChunkVeg& cv, float x0, float z0, float size) {
        if (!ready_) return;
        const Vector3 mid{x0 + size / 2, 0, z0 + size / 2};
        if (haveImpostors_ && cv.farMesh.vertexCount > 0 && visible(mid, size)) {
            const float f[2] = {focus_.x - x0, focus_.z - z0};
            const float n = kTreeNear;
            SetShaderValue(farMat_.shader, focusLoc_, f, SHADER_UNIFORM_VEC2);
            SetShaderValue(farMat_.shader, nearLoc_, &n, SHADER_UNIFORM_FLOAT);
            DrawMesh(cv.farMesh, farMat_, MatrixTranslate(x0, 0, z0));
        }
        // nothing in this chunk is close enough for models
        const float dx = std::max({x0 - focus_.x, 0.0f, focus_.x - x0 - size});
        const float dz = std::max({z0 - focus_.z, 0.0f, focus_.z - z0 - size});
        if (dx * dx + dz * dz > kTreeNear * kTreeNear) return;
        for (const Tree& t : cv.trees) {
            const float d = std::hypot(t.pos.x - focus_.x, t.pos.z - focus_.z);
            if (d >= kTreeNear || !visible(t.pos, t.radius + 6)) continue;
            Lod& l = trees_[t.variant];
            draw(d < kTreeHi ? l.hi : (d < kTreeMid ? l.lo : l.sparse), t.xf);
            if (t.litter && t.litterRank < litterKeep(d, kTreeHi, kTreeMid)) draw(litter_, t.litterXf);
            if (shadowA_ > 0.01f && d < kShadowDist) shadowQueue_.push_back(shadowFor(t, std::clamp((kShadowDist - d) / 20.0f, 0.0f, 1.0f)));
            if (t.variant >= OAK0 && d < kLeafDist) cand_.push_back({t.pos, t.height, t.radius});
        }
    }

    void drawGrass() {
        if (!ready_) return;
        const int pcx = (int)std::floor(focus_.x / kGrassCell), pcz = (int)std::floor(focus_.z / kGrassCell);
        const int r = (int)(kGrassFar / kGrassCell) + 1;
        for (auto it = cells_.begin(); it != cells_.end();) {
            const int cx = (int)(it->first >> 32), cz = (int)(it->first & 0xffffffffu);
            if (std::abs(cx - pcx) > r + 1 || std::abs(cz - pcz) > r + 1) it = cells_.erase(it);
            else ++it;
        }
        int budget = 4;                                   // new cells per frame, so there is no hitch
        for (int dz = -r; dz <= r; ++dz) {
            for (int dx = -r; dx <= r; ++dx) {
                const int cx = pcx + dx, cz = pcz + dz;
                const uint64_t key = ((uint64_t)(uint32_t)cx << 32) | (uint32_t)cz;
                auto it = cells_.find(key);
                if (it == cells_.end()) {
                    if (budget <= 0) continue;
                    --budget;
                    it = cells_.emplace(key, buildGrass(cx, cz)).first;
                }
                for (const Blade& b : it->second) {
                    const float d = std::hypot(b.pos.x - focus_.x, b.pos.z - focus_.z);
                    if (d >= kGrassFar || !visible(b.pos, 2)) continue;
                    if (b.kind == LITTER) { if (d < kLitterFar && b.rank < litterKeep(d, kGrassHi, kGrassMid)) draw(litter_, b.xf); }
                    else {
                        Lod& l = grass_[b.kind];
                        draw(d < kGrassHi ? l.hi : (d < kGrassMid ? l.lo : l.sparse), b.xf);
                    }
                }
            }
        }
    }

private:
    struct Part { Mesh mesh; std::string tex; std::vector<Matrix> queue; };
    struct Model3 { std::vector<Part> parts; float height = 0, radius = 0; Color colour{}; };
    struct Lod { Model3 hi, lo, sparse; };
    struct Blade { Vector3 pos; Matrix xf; int kind; float rank; };      // kind: 0 fresh grass, 1 dried grass, LITTER
    static constexpr int LITTER = 2;
    static constexpr float kGrassSway = 0.12f;
    struct WindLocs { int time = -1, amp = -1, invH = -1; };
    struct Cand { Vector3 pos; float height, radius; };       // a broadleaf tree close enough to shed a leaf
    struct Leaf { Vector3 pos; float phase, spin, yaw, size, age, rest, rx, rz; bool landed; };

    // How far the tree sways at its very top, in metres: conifers are stiffer than broadleaf trees.
    static float treeSway(int k) { return k < OAK0 ? 0.35f : (k < STREET0 ? 0.55f : 0.45f); }
    // Fraction of leaf litter kept at distance d: all of it up close, thinning in two steps, like the trees.
    static float litterKeep(float d, float hi, float mid) { return d < hi ? 1.0f : (d < mid ? 0.6f : 0.3f); }
    static float rnd() { return (float)std::rand() / (float)RAND_MAX; }

    // Keep the tower yard and the Light's clearing empty, and nothing on the paving.
    static bool open(double x, double z, double yard) {
        if (std::hypot(x - world::TOWER.x, z - world::TOWER.z) < yard) return false;
        if (std::hypot(x - world::SPOT_A.x, z - world::SPOT_A.z) < 14) return false;
        double y;
        return !world::roadSurface(x, z, y);
    }
    static Vector3 normal(double x, double z) {
        const float hx = (float)(world::meshH(x + 1, z) - world::meshH(x - 1, z));
        const float hz = (float)(world::meshH(x, z + 1) - world::meshH(x, z - 1));
        return Vector3Normalize({-hx, 2.0f, -hz});
    }
    static Matrix place(Vector3 p, float yaw, float s, Vector3 up) {
        const Matrix tilt = QuaternionToMatrix(QuaternionFromVector3ToVector3({0, 1, 0}, up));
        const Matrix m = MatrixMultiply(MatrixMultiply(MatrixScale(s, s, s), MatrixRotateY(yaw)), tilt);
        return MatrixMultiply(m, MatrixTranslate(p.x, p.y, p.z));
    }

    std::vector<Blade> buildGrass(int cx, int cz) const {
        std::vector<Blade> out;
        const int n = (int)(kGrassCell / kGrassStep);
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                const int gx = cx * n + i, gz = cz * n + j;
                const double x = cx * (double)kGrassCell + (i + world::hash2(gx, gz + 5000)) * (kGrassCell / n);
                const double z = cz * (double)kGrassCell + (j + world::hash2(gx + 5000, gz)) * (kGrassCell / n);
                if (!open(x, z, 6.0)) continue;
                const double dirt = world::bare(x, z);
                const bool grassHere = world::hash2(gx - 77, gz + 13) < 0.95 * (1.0 - dirt) + 0.04;
                // fallen leaves are scattered everywhere, a bit more on bare earth
                const bool litterHere = world::hash2(gx + 131, gz - 97) < 0.07 + 0.08 * dirt;
                if (!grassHere && !litterHere) continue;
                const world::TerrainSample ts = world::terrainSample(x, z);
                if (ts.road > 0.98 || ts.h > 220) continue;
                // dried grass grows in patches and higher up, with the two mixing at the edges
                const double dry = world::fbm(x * 0.03 - 5, z * 0.03 + 9, 2) + world::smooth(70, 160, ts.h) * 0.6
                                   + (world::hash2(gx + 1, gz + 2) - 0.5) * 0.4;
                const float s = 0.95f + 0.75f * (float)world::hash2(gx + 9, gz - 4);
                const float yaw = 2 * PI * (float)world::hash2(gx - 2, gz + 3);
                const Vector3 p{(float)x, (float)world::meshH(x, z) - 0.03f, (float)z};
                if (grassHere) out.push_back({p, place(p, yaw, s, {0, 1, 0}), dry + dirt * 0.5 > 0.2 ? 1 : 0, 1.0f});
                if (litterHere) {
                    const Vector3 q{p.x, p.y + 0.06f, p.z};
                    out.push_back({q, place(q, yaw * 3, 0.5f + 0.5f * s, normal(x, z)), LITTER, (float)world::hash2(gx + 19, gz - 23)});
                }
            }
        }
        return out;
    }

    bool visible(Vector3 p, float margin) const {
        const Vector2 d{p.x - eye_.x, p.z - eye_.z};
        const float len = Vector2Length(d);
        return len < margin + 10 || Vector2DotProduct(d, fwd_) > 0.35f * len - margin;
    }
    static void draw(Model3& m, const Matrix& xf) {
        for (Part& p : m.parts) p.queue.push_back(xf);
    }
    void setWind(const Shader& sh, const WindLocs& w, const Model3& m, float amp) const {
        const float invH = m.height > 0.0f ? 1.0f / m.height : 0.0f;
        SetShaderValue(sh, w.amp, &amp, SHADER_UNIFORM_FLOAT);
        SetShaderValue(sh, w.invH, &invH, SHADER_UNIFORM_FLOAT);
    }
    void flush(Model3& m, float amp) {
        setWind(shader_, mainLocs_, m, amp);
        for (Part& p : m.parts) {
            const auto it = mats_.find(p.tex);
            if (it != mats_.end() && !p.queue.empty())
                DrawMeshInstanced(p.mesh, it->second, p.queue.data(), (int)p.queue.size());
            p.queue.clear();
        }
    }
    // The patch of shade under one tree: centred where the canopy's shadow lands (further away the lower the sun),
    // stretched along the sun's direction, and laid flat on the slope the tree stands on.
    Matrix shadowFor(const Tree& t, float fade) const {
        const float hx = -sun_.x, hz = -sun_.z, hl = std::hypot(hx, hz);
        const Vector3 dir = hl > 1e-4f ? Vector3{hx / hl, 0.0f, hz / hl} : Vector3{0.0f, 0.0f, 1.0f};
        const float len = hl / std::max(sun_.y, 0.12f);            // metres of shadow per metre of height
        const float shift = std::min(len * t.height * 0.55f, t.height * 1.6f);
        const float r = t.radius * (t.variant < OAK0 ? 0.75f : 1.0f) * 0.95f;
        const float across = r * fade, along = (r + std::min(len, 2.5f) * t.radius * 0.55f) * fade;
        Vector3 c{t.pos.x + dir.x * shift, 0.0f, t.pos.z + dir.z * shift};
        c.y = t.pos.y + 0.15f + t.gx * (c.x - t.pos.x) + t.gz * (c.z - t.pos.z) + 0.2f;
        const Matrix tilt = QuaternionToMatrix(QuaternionFromVector3ToVector3({0, 1, 0}, t.up));
        Matrix m = MatrixMultiply(MatrixMultiply(MatrixScale(across, 1.0f, along), MatrixRotateY(std::atan2(dir.x, dir.z))), tilt);
        return MatrixMultiply(m, MatrixTranslate(c.x, c.y, c.z));
    }

    // Every so often a leaf lets go of a nearby broadleaf tree, tumbles down on the wind, lies for a few seconds
    // and fades away. Leaves are drawn with the leaf-litter model, scaled down.
    void updateLeaves() {
        const float dt = std::clamp(time_ - lastTime_, 0.0f, 0.05f);
        lastTime_ = time_;
        if (dt > 0.0f) {
            spawnT_ -= dt;
            if (spawnT_ <= 0.0f && !cand_.empty() && (int)leaves_.size() < kMaxLeaves) {
                const Cand& c = cand_[(std::size_t)(rnd() * 0.999f * cand_.size())];
                const float a = rnd() * 2 * PI, r = c.radius * 0.7f * std::sqrt(rnd());
                Leaf l{};
                l.pos = {c.pos.x + std::cos(a) * r, c.pos.y + c.height * (0.45f + 0.45f * rnd()), c.pos.z + std::sin(a) * r};
                l.phase = rnd() * 2 * PI; l.spin = (rnd() - 0.5f) * 3.0f; l.yaw = rnd() * 2 * PI;
                l.size = 0.10f + 0.07f * rnd();
                leaves_.push_back(l);
                spawnT_ = 0.2f + 0.6f * rnd();
            }
            for (Leaf& l : leaves_) {
                l.age += dt;
                if (!l.landed) {
                    const float vx = 0.75f + 0.5f * std::sin(l.age * 1.7f + l.phase);
                    const float vz = 0.5f + 0.5f * std::cos(l.age * 1.3f + l.phase * 1.7f);
                    l.pos.x += vx * dt;
                    l.pos.z += vz * dt;
                    l.pos.y -= (0.6f + 0.25f * std::sin(l.age * 2.3f + l.phase)) * dt;
                    l.yaw += l.spin * dt;
                    l.rx = 0.8f * std::sin(l.age * 3.0f + l.phase);
                    l.rz = 0.8f * std::cos(l.age * 2.4f + l.phase * 1.3f);
                    const float ground = (float)world::meshH(l.pos.x, l.pos.z) + 0.05f;
                    if (l.pos.y <= ground) { l.pos.y = ground; l.landed = true; }
                } else {
                    l.rest += dt;
                    const float k = std::exp(-dt * 8.0f);
                    l.rx *= k; l.rz *= k;
                }
            }
            leaves_.erase(std::remove_if(leaves_.begin(), leaves_.end(), [&](const Leaf& l) {
                return l.rest > 6.0f || std::hypot(l.pos.x - focus_.x, l.pos.z - focus_.z) > kLeafDist + 40.0f;
            }), leaves_.end());
        }
        for (const Leaf& l : leaves_) {
            if (!visible(l.pos, 2)) continue;
            const float s = l.size * (l.rest > 5.0f ? std::max(0.0f, 6.0f - l.rest) : 1.0f);
            const Matrix m = MatrixMultiply(MatrixMultiply(MatrixScale(s, s, s), MatrixRotateXYZ({l.rx, l.yaw, l.rz})),
                                            MatrixTranslate(l.pos.x, l.pos.y, l.pos.z));
            draw(litter_, m);
        }
    }

    static Mesh upload(const std::vector<float>& v, const std::vector<float>& t, const std::vector<unsigned char>& c,
                       const std::vector<float>& n = {}) {
        Mesh m{};
        if (v.empty()) return m;
        m.vertexCount = (int)(v.size() / 3);
        m.triangleCount = m.vertexCount / 3;
        auto copy = [](const auto& src) {
            void* p = MemAlloc((unsigned)(src.size() * sizeof(src[0])));
            std::memcpy(p, src.data(), src.size() * sizeof(src[0]));
            return p;
        };
        m.vertices = static_cast<float*>(copy(v));
        m.texcoords = static_cast<float*>(copy(t));
        if (!c.empty()) m.colors = static_cast<unsigned char*>(copy(c));
        if (!n.empty()) m.normals = static_cast<float*>(copy(n));
        UploadMesh(&m, false);
        return m;
    }

    // Two crossed upright quads carrying this tree's picture from the atlas: 4 triangles.
    static void impostor(std::vector<float>& v, std::vector<float>& t, std::vector<float>& n,
                         Vector3 p, float h, float half, float yaw, int kind) {
        const float u0 = (kind % 4) * 0.25f, u1 = u0 + 0.25f, v0 = (kind / 4) * 0.5f, v1 = v0 + 0.5f;
        for (int q = 0; q < 2; ++q) {
            const float dx = std::cos(yaw + q * PI / 2) * half, dz = std::sin(yaw + q * PI / 2) * half;
            const float pos[6][3] = {{-1, 0, 0}, {1, 0, 0}, {1, 1, 0}, {-1, 0, 0}, {1, 1, 0}, {-1, 1, 0}};
            for (const auto& c : pos) {
                v.insert(v.end(), {p.x + c[0] * dx, p.y + c[1] * h, p.z + c[0] * dz});
                t.insert(t.end(), {c[0] < 0 ? u0 : u1, c[1] > 0 ? v0 : v1});
                n.insert(n.end(), {p.x, 0.0f, p.z});
            }
        }
    }

    void loadImpostors() {
        char* text = LoadFileText((dir_ + "impostors.txt").c_str());
        if (text == nullptr) return;
        const char* at = text;
        int got = 0;
        for (; got < TREE_KINDS; ++got) {
            char* end = nullptr;
            aspect_[got] = std::strtof(at, &end);
            if (end == at) break;
            at = end;
        }
        UnloadFileText(text);
        Texture2D tex = LoadTexture((dir_ + "impostors.png").c_str());
        if (tex.id == 0 || got != TREE_KINDS) return;
        GenTextureMipmaps(&tex);
        SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR);
        SetTextureWrap(tex, TEXTURE_WRAP_CLAMP);
        farMat_.maps[MATERIAL_MAP_DIFFUSE].texture = tex;       // UnloadMaterial frees it
        haveImpostors_ = true;
    }

    Model3 read(const std::string& name) {
        Model3 m;
        int size = 0;
        unsigned char* data = LoadFileData((dir_ + name + ".veg").c_str(), &size);
        if (data == nullptr) return m;
        std::size_t at = 0;
        auto take = [&](void* dst, std::size_t n) {
            if (at + n > (std::size_t)size) return false;
            std::memcpy(dst, data + at, n);
            at += n;
            return true;
        };
        char magic[4];
        uint32_t parts = 0;
        if (take(magic, 4) && std::memcmp(magic, "VEG1", 4) == 0 && take(&m.height, 4) && take(&m.radius, 4) &&
            take(&m.colour, 4) && take(&parts, 4)) {
            for (uint32_t i = 0; i < parts; ++i) {
                char tex[33] = {};
                uint32_t n = 0;
                if (!take(tex, 32) || !take(&n, 4) || n > ((std::size_t)size - at) / 24) break;
                std::vector<float> v, t;
                std::vector<unsigned char> c;
                for (uint32_t k = 0; k < n; ++k) {
                    float f[5];
                    unsigned char col[4];
                    take(f, 20);
                    take(col, 4);
                    v.insert(v.end(), {f[0], f[1], f[2]});
                    t.insert(t.end(), {f[3], f[4]});
                    c.insert(c.end(), col, col + 4);
                }
                if (n == 0 || !material(tex)) continue;
                m.parts.push_back({upload(v, t, c), tex, {}});
            }
        }
        UnloadFileData(data);
        return m;
    }

    bool material(const std::string& name) {
        if (mats_.count(name)) return true;
        Texture2D tex = LoadTexture((dir_ + name).c_str());
        if (tex.id == 0) return false;
        GenTextureMipmaps(&tex);
        SetTextureFilter(tex, TEXTURE_FILTER_TRILINEAR);
        Material mat = LoadMaterialDefault();
        mat.shader = shader_;
        mat.maps[MATERIAL_MAP_DIFFUSE].texture = tex;
        mats_[name] = mat;
        return true;
    }

    std::string dir_;
    bool ready_ = false, haveImpostors_ = false;
    float aspect_[TREE_KINDS] = {};
    Shader shader_{};
    Material shadowMat_{};
    Mesh shadowQuad_{};
    WindLocs mainLocs_;
    int shadowTimeLoc_ = -1, alphaLoc_ = -1;
    std::vector<Matrix> shadowQueue_;
    float time_ = 0, lastTime_ = 0, spawnT_ = 0, shadowA_ = 0;
    Vector3 sun_{0.4f, 0.8f, 0.3f};
    std::vector<Cand> cand_;
    std::vector<Leaf> leaves_;
    Material farMat_{};
    int focusLoc_ = -1, nearLoc_ = -1;
    Lod trees_[TREE_KINDS], grass_[2];
    Model3 litter_;
    std::unordered_map<std::string, Material> mats_;
    std::unordered_map<uint64_t, std::vector<Blade>> cells_;
    Vector3 focus_{}, eye_{};
    Vector2 fwd_{0, 1};
    Color tint_{};
};

inline Vegetation& vegetation() {
    static Vegetation v;
    return v;
}
} // namespace veg