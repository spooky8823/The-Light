// Draws the paving of the roads that world.hpp defines: one mesh per terrain chunk.
#pragma once
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "shadow.hpp"
#include "world.hpp"

namespace roadmesh {

// The paving sits kBedDepth (0.3 m) above the terrain, but a 24-bit depth buffer with a 0.05 m near plane can only
// resolve ~0.4 m at 600 m, so from far away the terrain would flicker through the road. This shader pulls the road
// toward the camera by a constant amount of *depth*, which is a tiny distance up close and a large one far away.
inline const char* kVertex = R"(#version 330
in vec3 vertexPosition;
in vec4 vertexColor;
in vec2 vertexTexCoord;
uniform mat4 mvp;
uniform mat4 matModel;
out vec4 fragColor;
out vec2 uv;
out vec3 wpos;
void main() {
    fragColor = vertexColor;
    uv = vertexTexCoord;
    wpos = (matModel * vec4(vertexPosition, 1.0)).xyz;
    vec4 p = mvp * vec4(vertexPosition, 1.0);
    p.z -= 4.0e-7 * p.w;
    gl_Position = p;
}
)";
inline const char* kFragment = R"(#version 330
in vec4 fragColor;
in vec2 uv;
in vec3 wpos;
uniform sampler2D texture0;     // valley road
uniform sampler2D texture1;     // worn mountain road
uniform vec4 colDiffuse;
out vec4 finalColor;
// uv.x: 0..1 across the valley road, 2..3 across the mountain road, negative for the plain kerb faces.
void main() {
    vec4 a = texture(texture0, uv);
    vec4 b = texture(texture1, uv - vec2(2.0, 0.0));
    vec3 surface = uv.x < -0.5 ? vec3(1.0) : (uv.x > 1.5 ? b.rgb : a.rgb);
    finalColor = vec4(surface * fragColor.rgb * shadowMul(wpos, vec3(0.0, 1.0, 0.0), 0.2), 1.0) * colDiffuse;
}
)";

// Shared by every chunk. init() after InitWindow(), shutdown() before CloseWindow().
class Renderer {
public:
    void init(const std::string& dir) {
        if (ready_) return;
        material_ = LoadMaterialDefault();
        Shader shader = LoadShaderFromMemory(shadow::withShadow(kVertex).c_str(), shadow::withShadow(kFragment).c_str());
        if (shader.id > 0 && shader.id != rlGetShaderIdDefault()) { material_.shader = shader; shLocs_ = shadow::System::locate(shader); }
        else TraceLog(LOG_WARNING, "ROADS: depth-bias shader failed to build; roads may flicker at a distance");
        const char* files[2] = {"road_main.png", "road_worn.png"};
        for (int i = 0; i < 2; ++i) {
            Texture2D tex = LoadTexture((dir + files[i]).c_str());
            if (tex.id == 0) continue;                  // keeps raylib's plain white texture
            GenTextureMipmaps(&tex);
            SetTextureFilter(tex, TEXTURE_FILTER_ANISOTROPIC_8X);
            SetTextureWrap(tex, TEXTURE_WRAP_REPEAT);
            material_.maps[i].texture = tex;            // UnloadMaterial frees these
        }
        ready_ = true;
    }
    void shutdown() {
        if (!ready_) return;
        UnloadMaterial(material_);      // also unloads the shader (it is not the default one)
        ready_ = false;
    }
    // Hands this frame's shadow map to the road shader; once per frame, before drawing.
    void updateShadow() { if (ready_) shadow::system().upload(material_.shader, shLocs_); }
    void draw(const Mesh& mesh, float x, float z, Color tint) {
        if (!ready_ || mesh.vertexCount == 0) return;
        material_.maps[MATERIAL_MAP_DIFFUSE].color = tint;
        DrawMesh(mesh, material_, MatrixTranslate(x, 0.0f, z));
    }
private:
    Material material_{};
    shadow::Locs shLocs_;
    bool ready_ = false;
};

inline Renderer& renderer() {
    static Renderer r;
    return r;
}

// Kerb colour (before baked lighting).
namespace col {
inline constexpr float kerb[3] = {0.34f, 0.33f, 0.31f};
}
inline constexpr double kTileLength = 8.4;          // metres of road covered by one copy of the texture

// Builds the paving for chunk (cx, cz) (chunk size `size` metres). A road segment belongs to the chunk that
// contains its midpoint, so nothing is drawn twice and there are no seams. Vertices are chunk-local, like the
// terrain mesh. Returns a mesh with vertexCount == 0 if the chunk has no road.
inline Mesh build(int cx, int cz, float size) {
    struct V { float x, y, z; unsigned char r, g, b; float u, v; };
    std::vector<V> verts;
    std::vector<unsigned short> idx;
    const double x0 = cx * (double)size, z0 = cz * (double)size;
    const Vector3 sun = Vector3Normalize({0.4f, 0.8f, 0.3f});
    const auto& net = world::roadNet();

    auto push = [&](double wx, double wy, double wz, const float c[3], float shade, float u = -1.0f, float v = 0.0f) {
        auto b = [&](float v) { return (unsigned char)std::clamp(v * shade * 255.0f, 0.0f, 255.0f); };
        verts.push_back({(float)(wx - x0), (float)wy, (float)(wz - z0), b(c[0]), b(c[1]), b(c[2]), u, v});
    };
    auto tri = [&](std::size_t a, std::size_t b, std::size_t c) {
        idx.push_back((unsigned short)a); idx.push_back((unsigned short)b); idx.push_back((unsigned short)c);
    };

    const auto& all = net.net.roads();
    for (int ri = 0; ri < (int)all.size(); ++ri) {
        const auto& p = all[(std::size_t)ri].p;
        for (std::size_t i = 0; i + 1 < p.size(); ++i) {
            const auto &a = p[i], &b = p[i + 1];
            const double mx = 0.5 * (a.x + b.x), mz = 0.5 * (a.z + b.z);
            if (mx < x0 || mx >= x0 + size || mz < z0 || mz >= z0 + size) continue;
            // The branch starts in the middle of the valley road; draw it only from the valley road's edge outward.
            if (ri == net.branch && b.s < world::VALLEY_HW + 0.6) continue;
            if (verts.size() + 40 > 65000) break;

            // Direction of travel at both ends (smoothed), and the road's left-hand side.
            auto dir = [&](std::size_t k, double& tx, double& tz) {
                const auto& u = p[k > 0 ? k - 1 : k];
                const auto& v = p[k + 1 < p.size() ? k + 1 : k];
                tx = v.x - u.x; tz = v.z - u.z;
                const double l = std::hypot(tx, tz);
                if (l > 1e-9) { tx /= l; tz /= l; }
            };
            double ta[2], tb[2];
            dir(i, ta[0], ta[1]);
            dir(i + 1, tb[0], tb[1]);
            auto at = [&](const roads::Sample& s, const double* t, double u, double lift, double& ox, double& oy, double& oz) {
                ox = s.x + t[1] * u;            // left = (tz, -tx)
                oz = s.z - t[0] * u;
                oy = s.y + lift;
            };

            // Baked lighting from the grade, like the terrain's.
            const double ds = std::max(1e-6, b.s - a.s), grade = (b.y - a.y) / ds;
            const Vector3 n = Vector3Normalize({(float)(-grade * ta[0]), 1.0f, (float)(-grade * ta[1])});
            const float lit = 0.45f + 0.55f * std::max(0.0f, Vector3DotProduct(n, sun));
            const double hwa = a.hw, hwb = b.hw;
            const double ea[2] = {-hwa, hwa}, eb[2] = {-hwb, hwb};
            // One textured quad across the road. v is wrapped per segment to keep float precision.
            const float u0 = ri == net.branch ? 2.0f : 0.0f;
            const float va = (float)std::fmod(a.s / kTileLength, 1.0), vb = va + (float)((b.s - a.s) / kTileLength);
            const float white[3] = {1.0f, 1.0f, 1.0f};
            {
                const std::size_t base = verts.size();
                double ox, oy, oz;
                at(a, ta, ea[0], 0.0, ox, oy, oz); push(ox, oy, oz, white, lit, u0 + 0.005f, va);   // A
                at(a, ta, ea[1], 0.0, ox, oy, oz); push(ox, oy, oz, white, lit, u0 + 0.995f, va);   // B
                at(b, tb, eb[0], 0.0, ox, oy, oz); push(ox, oy, oz, white, lit, u0 + 0.005f, vb);   // C
                at(b, tb, eb[1], 0.0, ox, oy, oz); push(ox, oy, oz, white, lit, u0 + 0.995f, vb);   // D
                tri(base, base + 2, base + 1);
                tri(base + 2, base + 3, base + 1);
            }
            // Kerb faces down each side (double sided: cheap, and never culled the wrong way).
            for (int side = 0; side < 2; ++side) {
                const double ua = ea[side], ub = eb[side];
                const std::size_t base = verts.size();
                double ox, oy, oz;
                at(a, ta, ua, 0.0, ox, oy, oz);                   push(ox, oy, oz, col::kerb, lit);        // top a
                at(b, tb, ub, 0.0, ox, oy, oz);                   push(ox, oy, oz, col::kerb, lit);        // top b
                at(a, ta, ua, -0.40, ox, oy, oz);                 push(ox, oy, oz, col::kerb, lit * 0.8f); // bottom a
                at(b, tb, ub, -0.40, ox, oy, oz);                 push(ox, oy, oz, col::kerb, lit * 0.8f); // bottom b
                tri(base, base + 1, base + 2); tri(base + 1, base + 3, base + 2);
                tri(base, base + 2, base + 1); tri(base + 1, base + 2, base + 3);
            }
        }
    }

    Mesh m{};
    if (verts.empty()) return m;
    m.vertexCount = (int)verts.size();
    m.triangleCount = (int)(idx.size() / 3);
    m.vertices = static_cast<float*>(MemAlloc((unsigned)verts.size() * 3 * sizeof(float)));
    m.normals = static_cast<float*>(MemAlloc((unsigned)verts.size() * 3 * sizeof(float)));
    m.colors = static_cast<unsigned char*>(MemAlloc((unsigned)verts.size() * 4));
    m.indices = static_cast<unsigned short*>(MemAlloc((unsigned)idx.size() * sizeof(unsigned short)));
    m.texcoords = static_cast<float*>(MemAlloc((unsigned)verts.size() * 2 * sizeof(float)));
    if (!m.vertices || !m.normals || !m.colors || !m.indices || !m.texcoords) {
        if (m.texcoords) MemFree(m.texcoords);
        if (m.vertices) MemFree(m.vertices);
        if (m.normals) MemFree(m.normals);
        if (m.colors) MemFree(m.colors);
        if (m.indices) MemFree(m.indices);
        TraceLog(LOG_ERROR, "ROADS: failed to allocate road mesh");
        return Mesh{};
    }
    for (std::size_t i = 0; i < verts.size(); ++i) {
        m.vertices[i * 3] = verts[i].x; m.vertices[i * 3 + 1] = verts[i].y; m.vertices[i * 3 + 2] = verts[i].z;
        m.texcoords[i * 2] = verts[i].u; m.texcoords[i * 2 + 1] = verts[i].v;
        m.normals[i * 3] = 0.0f; m.normals[i * 3 + 1] = 1.0f; m.normals[i * 3 + 2] = 0.0f;
        m.colors[i * 4] = verts[i].r; m.colors[i * 4 + 1] = verts[i].g; m.colors[i * 4 + 2] = verts[i].b; m.colors[i * 4 + 3] = 255;
    }
    std::memcpy(m.indices, idx.data(), idx.size() * sizeof(unsigned short));
    UploadMesh(&m, false);
    return m;
}

} // namespace roadmesh