// THE LIGHT -- milestone 1: infinite chunked terrain, third-person James (placeholder capsule),
// day/night cycle, and the Light. C++20 + raylib. Memory safety via RAII; no raw new/delete.
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include <string>

#include "character.hpp"
#include "james_proc.hpp"
#include "world.hpp"

namespace {

constexpr int   CHUNK_N = 33;            // verts per side
constexpr float CHUNK_S = 128.0f;        // metres per chunk
constexpr int   VIEW_R  = 6;             // chunks of radius kept alive
constexpr int   BUILDS_PER_FRAME = 2;

// RAII wrapper: the GPU model is released exactly once, even on early exit/exception.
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

                // Vertex colour: grass -> rock on slope/height -> snow up high. Sun shading baked in.
                const float slope = 1.0f - n.y;
                float r = 0.18f, g = 0.34f, b = 0.12f;                       // grass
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
        UploadMesh(&m, false);          // mesh data now owned by the model
        model_ = LoadModelFromMesh(m);
    }

    int cx_, cz_;
    Model model_{};
};

class ChunkManager {
public:
    void update(Vector3 focus) {
        const int pcx = (int)std::floor(focus.x / CHUNK_S), pcz = (int)std::floor(focus.z / CHUNK_S);
        // unload far chunks
        for (auto it = chunks_.begin(); it != chunks_.end();) {
            const int cx = (int)(it->first >> 32), cz = (int)(it->first & 0xffffffffu);
            if (std::abs(cx - pcx) > VIEW_R + 1 || std::abs(cz - pcz) > VIEW_R + 1) it = chunks_.erase(it);
            else ++it;
        }
        // build missing ones, nearest first, a couple per frame
        std::vector<std::pair<int, std::pair<int, int>>> want;
        for (int dz = -VIEW_R; dz <= VIEW_R; dz++)
            for (int dx = -VIEW_R; dx <= VIEW_R; dx++)
                if (!chunks_.count(key(pcx + dx, pcz + dz))) want.push_back({dx * dx + dz * dz, {pcx + dx, pcz + dz}});
        std::sort(want.begin(), want.end());
        for (int i = 0; i < BUILDS_PER_FRAME && i < (int)want.size(); i++)
            chunks_[key(want[i].second.first, want[i].second.second)] =
                std::make_unique<Chunk>(want[i].second.first, want[i].second.second);
    }
    void draw(Color tint) const { for (const auto& [k, c] : chunks_) c->draw(tint); }
    size_t count() const { return chunks_.size(); }

private:
    static uint64_t key(int cx, int cz) { return ((uint64_t)(uint32_t)cx << 32) | (uint32_t)cz; }
    std::unordered_map<uint64_t, std::unique_ptr<Chunk>> chunks_;
};

Color lerpColor(Color a, Color b, float t) {
    return Color{(unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t),
                 (unsigned char)(a.b + (b.b - a.b) * t), 255};
}

// Submit pre-lit triangles (per-vertex colours baked by pj::Man) with culling off.
void drawTris(const std::vector<pj::Tri>& tris) {
    rlDisableBackfaceCulling();
    rlBegin(RL_TRIANGLES);
    for (const pj::Tri& t : tris)
        for (const pj::Vtx& v : t.v) {
            rlColor4ub(v.r, v.g, v.b, 255);
            rlVertex3f(v.p.x, v.p.y, v.p.z);
        }
    rlEnd();
    rlDrawRenderBatchActive();   // draw NOW, while culling is still off (GL state changes apply immediately, draws are batched)
    rlEnableBackfaceCulling();
}

}  // namespace

int main() {
    InitWindow(1280, 720, "The Light");
    SetTargetFPS(60);
    DisableCursor();

    Image glowImg = GenImageGradientRadial(256, 256, 0.0f, WHITE, BLANK);
    Texture2D glow = LoadTextureFromImage(glowImg);
    UnloadImage(glowImg);

    ChunkManager chunks;
    Character james;
    {
        const std::string dir = std::string(GetApplicationDirectory()) + "assets/models/";
        james.load(dir + "james.glb", dir + "animations.glb");
    }
    Character::Clip clip = Character::Clip::Idle;
    pj::Man procJames;   // used when no james.glb is present
    Vector3 pos{11, (float)world::terrainH(11, -5), -5};
    float vy = 0, yaw = 0, camYaw = 0, camPitch = 0.35f, camDist = 7.0f;
    float hour = 21.5f;                       // start at night so the Light is visible
    bool fast = false;

    while (!WindowShouldClose()) {
        const float dt = std::min(GetFrameTime(), 0.05f);

        // --- input / movement (camera-relative) ---
        const Vector2 md = GetMouseDelta();
        camYaw -= md.x * 0.003f;
        camPitch = std::clamp(camPitch + md.y * 0.003f, -0.2f, 1.3f);
        camDist = std::clamp(camDist - GetMouseWheelMove() * 0.6f, 2.5f, 20.0f);
        if (IsKeyPressed(KEY_T)) fast = !fast;                     // time fast-forward
        Vector2 mv{(float)(IsKeyDown(KEY_D) - IsKeyDown(KEY_A)), (float)(IsKeyDown(KEY_W) - IsKeyDown(KEY_S))};
        const float speed = IsKeyDown(KEY_LEFT_SHIFT) ? 9.0f : 5.0f;
        if (mv.x != 0 || mv.y != 0) {
            mv = Vector2Normalize(mv);
            const float fx = -std::sin(camYaw), fz = -std::cos(camYaw);   // forward
            const float rx = std::cos(camYaw), rz = -std::sin(camYaw);     // right (negated for handedness)
            Vector3 dir{fx * mv.y - rx * mv.x, 0, fz * mv.y - rz * mv.x};
            pos.x += dir.x * speed * dt; pos.z += dir.z * speed * dt;
            yaw = std::atan2(dir.x, dir.z);
        }
        clip = (mv.x != 0 || mv.y != 0)
                   ? (IsKeyDown(KEY_LEFT_SHIFT) ? Character::Clip::Sprint : Character::Clip::Run)
                   : Character::Clip::Idle;
        james.update(dt, clip);
        procJames.update(dt, (mv.x != 0 || mv.y != 0) ? speed : 0.0f);   // procedural walk cycle
        const float ground = (float)world::terrainH(pos.x, pos.z);
        vy -= 22.0f * dt;
        pos.y += vy * dt;
        if (pos.y <= ground) { pos.y = ground; vy = 0; if (IsKeyPressed(KEY_SPACE)) vy = 7.5f; }

        hour += dt * (fast ? 0.5f : 0.02f);   // ~50 real minutes per game day (normal)
        if (hour >= 24) hour -= 24;
        chunks.update(pos);

        // --- sky ---
        const float sunA = (hour - 6.0f) / 24.0f * 2 * PI;             // noon at 12
        const float sunH = std::sin(sunA);                               // -1..1
        const float day = std::clamp(sunH * 3.0f + 0.5f, 0.0f, 1.0f);
        const Color sky = lerpColor(Color{6, 8, 20, 255}, Color{140, 190, 235, 255}, day);

        // --- camera (3rd person orbit) ---
        const Vector3 head{pos.x, pos.y + 1.6f, pos.z};
        Camera3D cam{};
        cam.target = head;
        cam.position = {head.x + std::sin(camYaw) * std::cos(camPitch) * camDist,
                        head.y + std::sin(camPitch) * camDist,
                        head.z + std::cos(camYaw) * std::cos(camPitch) * camDist};
        cam.position.y = std::max(cam.position.y, (float)world::terrainH(cam.position.x, cam.position.z) + 0.6f);
        cam.up = {0, 1, 0};
        cam.fovy = 60;
        cam.projection = CAMERA_PERSPECTIVE;

        BeginDrawing();
        ClearBackground(sky);
        BeginMode3D(cam);
        rlSetClipPlanes(0.1, 4000.0);
        // terrain colours are baked for daylight; tint them down to a dim blue at night
        const Color tint{(unsigned char)(70 + 185 * day), (unsigned char)(85 + 170 * day), (unsigned char)(125 + 130 * day), 255};
        chunks.draw(tint);
        // placeholder James (swap for a glTF model + animations in M2)
        if (james.loaded()) {
            james.draw(pos, yaw);
        } else {
            // Light from the sky model: warm sun by day, dim blue moon at night.
            pj::Light lt;
            const pj::V3 sunV{std::cos(sunA) * 0.9f, std::max(sunH, 0.0f) + 0.15f, 0.35f};
            const pj::V3 moonV{-0.4f, 0.7f, 0.3f};
            lt.dir = {moonV.x + (sunV.x - moonV.x) * day, moonV.y + (sunV.y - moonV.y) * day, moonV.z + (sunV.z - moonV.z) * day};
            const float dd[3] = {1.0f, 0.95f, 0.85f}, dn[3] = {0.36f, 0.42f, 0.62f};
            const float sk[3] = {0.42f, 0.50f, 0.60f}, sn[3] = {0.27f, 0.32f, 0.50f};
            for (int i = 0; i < 3; i++) {
                lt.dif[i] = dn[i] + (dd[i] - dn[i]) * day;
                lt.skyAmb[i] = sn[i] + (sk[i] - sn[i]) * day;
                lt.groundAmb[i] = lt.skyAmb[i] * 0.55f;
            }
            drawTris(procJames.build({pos.x, pos.y, pos.z}, yaw * RAD2DEG, lt));
        }

        // The Light: big, bright, additive, fades out in daylight. Visible from far away.
        const Vector3 lp{(float)world::SPOT_A.x, (float)world::terrainH(world::SPOT_A.x, world::SPOT_A.z) + 2.0f,
                         (float)world::SPOT_A.z};
        const float lightOn = 1.0f - day;
        if (lightOn > 0.05f) {
            BeginBlendMode(BLEND_ADDITIVE);
            const float d = Vector3Distance(cam.position, lp);
            const float size = std::max(10.0f, d * 0.05f);               // grows with distance
            const unsigned char a = (unsigned char)(255 * lightOn);
            DrawBillboard(cam, glow, lp, size, Color{255, 230, 170, a});
            DrawBillboard(cam, glow, lp, size * 0.35f, Color{255, 255, 255, a});
            EndBlendMode();
        }
        EndMode3D();

        DrawText(TextFormat("%02d:%02d  FPS %d  chunks %zu  [WASD move, Shift run, Space jump, wheel zoom, T time x25]",
                            (int)hour, (int)((hour - (int)hour) * 60), GetFPS(), chunks.count()), 10, 10, 18, RAYWHITE);
        DrawText(TextFormat("Light bearing: %.0f m", Vector3Distance(pos, lp)), 10, 34, 18, GOLD);
        EndDrawing();
    }

    UnloadTexture(glow);
    CloseWindow();
    return 0;
}