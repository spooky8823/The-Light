// THE LIGHT -- milestone 1: infinite chunked terrain, third-person James,
// day/night cycle, and the Light. C++20 + raylib. Memory safety via RAII; no raw new/delete.
#include <raylib.h>
#include <raymath.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>
#include <string>

#include "character.hpp"
#include "world.hpp"

namespace {

constexpr int   CHUNK_N = 33;
constexpr float CHUNK_S = 128.0f;
constexpr int   VIEW_R  = 6;
constexpr int   BUILDS_PER_FRAME = 2;

class Chunk {
public:
    Chunk(int cx, int cz) : cx_(cx), cz_(cz) { build(); }
    ~Chunk() { if (model_.meshCount > 0) UnloadModel(model_); }
    Chunk(const Chunk&) = delete;
    Chunk& operator=(const Chunk&) = delete;

    void draw(Color tint) const {
        DrawModel(model_, Vector3{cx_ * CHUNK_S, 0, cz_ * CHUNK_S}, 1.0f, tint);
    }

private:
    static float H(double x, double z) { return static_cast<float>(world::terrainH(x, z)); }

    void build() {
        const int vc = CHUNK_N * CHUNK_N, tc = (CHUNK_N - 1) * (CHUNK_N - 1) * 2;
        Mesh m{};
        m.vertexCount = vc;
        m.triangleCount = tc;
        m.vertices = static_cast<float*>(MemAlloc(vc * 3 * sizeof(float)));
        m.normals  = static_cast<float*>(MemAlloc(vc * 3 * sizeof(float)));
        m.colors   = static_cast<unsigned char*>(MemAlloc(vc * 4));
        m.indices  = static_cast<unsigned short*>(MemAlloc(tc * 3 * sizeof(unsigned short)));

        const float step = CHUNK_S / (CHUNK_N - 1);
        const double ox = cx_ * (double)CHUNK_S, oz = cz_ * (double)CHUNK_S;
        const Vector3 sun = Vector3Normalize({0.4f, 0.8f, 0.3f});
        for (int j = 0; j < CHUNK_N; j++) {
            for (int i = 0; i < CHUNK_N; i++) {
                const int k = j * CHUNK_N + i;
                const double wx = ox + i * step, wz = oz + j * step;
                const float h = H(wx, wz);
                const float hx = H(wx + 2, wz) - H(wx - 2, wz);
                const float hz = H(wx, wz + 2) - H(wx, wz - 2);
                const Vector3 n = Vector3Normalize({-hx, 4.0f, -hz});
                m.vertices[k * 3 + 0] = i * step;
                m.vertices[k * 3 + 1] = h;
                m.vertices[k * 3 + 2] = j * step;
                m.normals[k * 3 + 0] = n.x; m.normals[k * 3 + 1] = n.y; m.normals[k * 3 + 2] = n.z;

                const float slope = 1.0f - n.y;
                float r = 0.18f, g = 0.34f, b = 0.12f;
                const float rock = std::clamp(slope * 3.0f + (h - 150) / 200.0f, 0.0f, 1.0f);
                r += (0.40f - r) * rock; g += (0.38f - g) * rock; b += (0.36f - b) * rock;
                const float snow = std::clamp((h - 330) / 60.0f, 0.0f, 1.0f);
                r += (0.95f - r) * snow; g += (0.96f - g) * snow; b += (0.98f - b) * snow;
                const float lit = 0.45f + 0.55f * std::max(0.0f, Vector3DotProduct(n, sun));
                m.colors[k * 4 + 0] = (unsigned char)(255 * std::min(1.0f, r * lit));
                m.colors[k * 4 + 1] = (unsigned char)(255 * std::min(1.0f, g * lit));
                m.colors[k * 4 + 2] = (unsigned char)(255 * std::min(1.0f, b * lit));
                m.colors[k * 4 + 3] = 255;
            }
        }
        int t = 0;
        for (int j = 0; j < CHUNK_N - 1; j++) {
            for (int i = 0; i < CHUNK_N - 1; i++) {
                const unsigned short a = (unsigned short)(j * CHUNK_N + i), b = a + 1,
                                     c = (unsigned short)((j + 1) * CHUNK_N + i), d = c + 1;
                m.indices[t++] = a; m.indices[t++] = c; m.indices[t++] = b;
                m.indices[t++] = b; m.indices[t++] = c; m.indices[t++] = d;
            }
        }
        UploadMesh(&m, false);
        model_ = LoadModelFromMesh(m);
    }

    int cx_, cz_;
    Model model_{};
};

class ChunkManager {
public:
    void update(Vector3 focus) {