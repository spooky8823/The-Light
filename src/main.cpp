// THE LIGHT -- C++20 + raylib 5.5
// Infinite chunked terrain, imported James GLB, third-person camera, day/night cycle.
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "character.hpp"
#include "world.hpp"

namespace {
constexpr int CHUNK_N = 33;
constexpr float CHUNK_S = 128.0f;
constexpr int VIEW_R = 6;
constexpr int BUILDS_PER_FRAME = 2;

class Chunk {
public:
    Chunk(int cx, int cz) : cx_(cx), cz_(cz) { build(); }
    ~Chunk() { if (model_.meshCount > 0) UnloadModel(model_); }
    Chunk(const Chunk&) = delete;
    Chunk& operator=(const Chunk&) = delete;

    void draw(Color tint) const {
        if (model_.meshCount > 0)
            DrawModel(model_, Vector3{cx_ * CHUNK_S, 0, cz_ * CHUNK_S}, 1.0f, tint);
    }

private:
    static float H(double x, double z) { return static_cast<float>(world::terrainH(x, z)); }

    void build() {
        const int vc = CHUNK_N * CHUNK_N;
        const int tc = (CHUNK_N - 1) * (CHUNK_N - 1) * 2;
        Mesh m{};
        m.vertexCount = vc;
        m.triangleCount = tc;
        m.vertices = static_cast<float*>(MemAlloc(vc * 3 * sizeof(float)));
        m.normals = static_cast<float*>(MemAlloc(vc * 3 * sizeof(float)));
        m.colors = static_cast<unsigned char*>(MemAlloc(vc * 4));
        m.indices = static_cast<unsigned short*>(MemAlloc(tc * 3 * sizeof(unsigned short)));

        if (!m.vertices || !m.normals || !m.colors || !m.indices) {
            if (m.vertices) MemFree(m.vertices);
            if (m.normals) MemFree(m.normals);
            if (m.colors) MemFree(m.colors);
            if (m.indices) MemFree(m.indices);
            TraceLog(LOG_ERROR, "TERRAIN: failed to allocate chunk mesh");
            return;
        }

        const float step = CHUNK_S / (CHUNK_N - 1);
        const double ox = cx_ * (double)CHUNK_S;
        const double oz = cz_ * (double)CHUNK_S;
        const Vector3 sun = Vector3Normalize({0.4f, 0.8f, 0.3f});

        for (int j = 0; j < CHUNK_N; j++) {
            for (int i = 0; i < CHUNK_N; i++) {
                const int k = j * CHUNK_N + i;
                const double wx = ox + i * step;
                const double wz = oz + j * step;
                const float h = H(wx, wz);
                const float hx = H(wx + 2, wz) - H(wx - 2, wz);
                const float hz = H(wx, wz + 2) - H(wx, wz - 2);
                const Vector3 n = Vector3Normalize({-hx, 4.0f, -hz});

                m.vertices[k * 3] = i * step;
                m.vertices[k * 3 + 1] = h;
                m.vertices[k * 3 + 2] = j * step;
                m.normals[k * 3] = n.x;
                m.normals[k * 3 + 1] = n.y;
                m.normals[k * 3 + 2] = n.z;

                const float slope = 1.0f - n.y;
                float r = 0.18f, g = 0.34f, b = 0.12f;
                const float rock = std::clamp(slope * 3.0f + (h - 150) / 200.0f, 0.0f, 1.0f);
                r += (0.40f - r) * rock;
                g += (0.38f - g) * rock;
                b += (0.36f - b) * rock;
                const float snow = std::clamp((h - 330) / 60.0f, 0.0f, 1.0f);
                r += (0.95f - r) * snow;
                g += (0.96f - g) * snow;
                b += (0.98f - b) * snow;
                const float lit = 0.45f + 0.55f * std::max(0.0f, Vector3DotProduct(n, sun));
                m.colors[k * 4] = (unsigned char)(255 * std::min(1.0f, r * lit));
                m.colors[k * 4 + 1] = (unsigned char)(255 * std::min(1.0f, g * lit));
                m.colors[k * 4 + 2] = (unsigned char)(255 * std::min(1.0f, b * lit));
                m.colors[k * 4 + 3] = 255;
            }
        }

        int t = 0;
        for (int j = 0; j < CHUNK_N - 1; j++) {
            for (int i = 0; i < CHUNK_N - 1; i++) {
                const unsigned short a = (unsigned short)(j * CHUNK_N + i);
                const unsigned short b = a + 1;
                const unsigned short c = (unsigned short)((j + 1) * CHUNK_N + i);
                const unsigned short d = c + 1;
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
        const int pcx = (int)std::floor(focus.x / CHUNK_S);
        const int pcz = (int)std::floor(focus.z / CHUNK_S);
        for (auto it = chunks_.begin(); it != chunks_.end();) {
            const int cx = (int)(it->first >> 32);
            const int cz = (int)(it->first & 0xffffffffu);
            if (std::abs(cx - pcx) > VIEW_R + 1 || std::abs(cz - pcz) > VIEW_R + 1)
                it = chunks_.erase(it);
            else
                ++it;
        }

        std::vector<std::pair<int, std::pair<int, int>>> want;
        for (int dz = -VIEW_R; dz <= VIEW_R; dz++) {
            for (int dx = -VIEW_R; dx <= VIEW_R; dx++) {
                if (!chunks_.count(key(pcx + dx, pcz + dz)))
                    want.push_back({dx * dx + dz * dz, {pcx + dx, pcz + dz}});
            }
        }
        std::sort(want.begin(), want.end());
        for (int i = 0; i < BUILDS_PER_FRAME && i < (int)want.size(); i++) {
            const int cx = want[i].second.first;
            const int cz = want[i].second.second;
            chunks_[key(cx, cz)] = std::make_unique<Chunk>(cx, cz);
        }
    }

    void draw(Color tint) const {
        for (const auto& entry : chunks_) entry.second->draw(tint);
    }
    void clear() { chunks_.clear(); }
    size_t count() const { return chunks_.size(); }

private:
    static uint64_t key(int cx, int cz) {
        return ((uint64_t)(uint32_t)cx << 32) | (uint32_t)cz;
    }
    std::unordered_map<uint64_t, std::unique_ptr<Chunk>> chunks_;
};

Color lerpColor(Color a, Color b, float t) {
    return Color{
        (unsigned char)(a.r + (b.r - a.r) * t),
        (unsigned char)(a.g + (b.g - a.g) * t),
        (unsigned char)(a.b + (b.b - a.b) * t), 255
    };
}

// ---- logging -------------------------------------------------------------------------------------
// The Windows build has no console window, so everything raylib and the game log is also written to
// thelight.log next to the executable. (Per-mesh "VAO/VBO uploaded" spam is skipped.)
FILE* g_logFile = nullptr;

void logCallback(int level, const char* text, va_list args) {
    char message[1024];
    va_list copy;
    va_copy(copy, args);
    std::vsnprintf(message, sizeof(message), text, copy);
    va_end(copy);
    if (std::strncmp(message, "VAO:", 4) == 0 || std::strncmp(message, "VBO:", 4) == 0) return;
    static const char* names[] = {"ALL", "TRACE", "DEBUG", "INFO", "WARNING", "ERROR", "FATAL", "NONE"};
    const char* name = (level >= 0 && level < 8) ? names[level] : "LOG";
    if (g_logFile != nullptr) { std::fprintf(g_logFile, "[%s] %s\n", name, message); std::fflush(g_logFile); }
    std::printf("[%s] %s\n", name, message);   // visible when launched from a terminal / Debug build
}

// ---- pause menu ----------------------------------------------------------------------------------
enum class MenuAction { None, Resume, Fullscreen, Quit };

MenuAction drawPauseMenu(int& selected) {
    constexpr int ITEMS = 3;
    static const char* labels[ITEMS] = {"Resume", "Fullscreen  (F11)", "Quit game"};
    const int sw = GetScreenWidth(), sh = GetScreenHeight();

    DrawRectangle(0, 0, sw, sh, Fade(BLACK, 0.62f));
    const char* title = "PAUSED";
    DrawText(title, (sw - MeasureText(title, 44)) / 2, sh / 2 - 150, 44, RAYWHITE);

    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) selected = (selected + 1) % ITEMS;
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) selected = (selected + ITEMS - 1) % ITEMS;

    const Vector2 mouse = GetMousePosition();
    const Vector2 mouseMove = GetMouseDelta();
    MenuAction action = MenuAction::None;
    const float bw = 320.0f, bh = 46.0f, gap = 14.0f;
    const float x = (sw - bw) / 2.0f, y0 = sh / 2.0f - 70.0f;

    for (int i = 0; i < ITEMS; ++i) {
        const Rectangle r{x, y0 + i * (bh + gap), bw, bh};
        const bool hover = CheckCollisionPointRec(mouse, r);
        if (hover && (mouseMove.x != 0.0f || mouseMove.y != 0.0f)) selected = i;
        const bool isSelected = (selected == i);
        DrawRectangleRec(r, isSelected ? Color{70, 95, 140, 255} : Color{32, 34, 44, 255});
        DrawRectangleLinesEx(r, 2.0f, isSelected ? Color{170, 200, 255, 255} : Color{70, 72, 86, 255});
        DrawText(labels[i], (int)(r.x + (bw - MeasureText(labels[i], 22)) / 2.0f), (int)(r.y + 12), 22, RAYWHITE);
        if (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
            selected = i;
            action = (MenuAction)(i + 1);
        }
    }
    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE)) action = (MenuAction)(selected + 1);

    const char* hint = "Esc: resume     W/S or mouse: choose     Enter / click: select";
    DrawText(hint, (sw - MeasureText(hint, 16)) / 2, (int)(y0 + ITEMS * (bh + gap) + 14), 16, Color{170, 170, 180, 255});
    return action;
}
} // namespace

int main() {
    g_logFile = std::fopen((std::string(GetApplicationDirectory()) + "thelight.log").c_str(), "w");
    SetTraceLogCallback(logCallback);

    SetConfigFlags(FLAG_WINDOW_RESIZABLE);          // adds the maximize button and lets the window be resized
    InitWindow(1280, 720, "The Light");
    SetWindowMinSize(640, 360);
    SetExitKey(KEY_NULL);                           // Esc opens the pause menu instead of closing the window
    SetTargetFPS(60);
    DisableCursor();

    Image glowImg = GenImageGradientRadial(256, 256, 0.0f, WHITE, BLANK);
    Texture2D glow = LoadTextureFromImage(glowImg);
    UnloadImage(glowImg);

    ChunkManager chunks;
    Character james;
    const std::string modelPath = std::string(GetApplicationDirectory()) + "assets/models/james.glb";
    const std::string animationPath = std::string(GetApplicationDirectory()) + "assets/models/animations.glb";

    if (!james.load(modelPath, animationPath)) {
        TraceLog(LOG_ERROR, "JAMES: failed to load required model: %s", modelPath.c_str());
        // No console in release builds, so tell the player in the window instead of silently exiting.
        EnableCursor();
        while (!WindowShouldClose()) {
            BeginDrawing();
            ClearBackground(Color{20, 8, 8, 255});
            DrawText("Could not load James.", 40, 40, 32, RED);
            DrawText("Expected file:", 40, 100, 20, RAYWHITE);
            DrawText(modelPath.c_str(), 40, 128, 18, GOLD);
            DrawText("See thelight.log next to the game for details. Close this window to exit.", 40, 180, 18, LIGHTGRAY);
            EndDrawing();
        }
        UnloadTexture(glow);
        CloseWindow();
        if (g_logFile != nullptr) std::fclose(g_logFile);
        return 1;
    }

    Character::Clip clip = Character::Clip::Idle;
    Vector3 pos{11, (float)world::terrainH(11, -5), -5};
    float vy = 0.0f;
    float yaw = 0.0f;
    float camYaw = 0.0f;
    float camPitch = 0.18f;     // third person: positive = camera above James
    float fpPitch = 0.0f;       // first person: positive = looking down
    float camDist = 5.0f;
    float hour = 21.5f;
    bool fast = false;
    bool firstPerson = false;
    bool paused = false;
    bool quit = false;
    int menuSelected = 0;
    int skipMouseFrames = 0;

    auto setPaused = [&](bool value) {
        paused = value;
        menuSelected = 0;
        TraceLog(LOG_INFO, "GAME: %s", paused ? "paused" : "resumed");
        if (paused) {
            EnableCursor();
        } else {
            DisableCursor();
            skipMouseFrames = 3;     // ignore the mouse jump caused by re-locking the cursor
        }
    };

    while (!quit && !WindowShouldClose()) {
        if (IsKeyPressed(KEY_ESCAPE)) setPaused(!paused);
        if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();

        const float dt = paused ? 0.0f : std::min(GetFrameTime(), 0.05f);

        if (!paused) {
            Vector2 md = GetMouseDelta();
            if (skipMouseFrames > 0) { md = {0.0f, 0.0f}; --skipMouseFrames; }
            camYaw -= md.x * 0.003f;
            if (IsKeyPressed(KEY_V)) firstPerson = !firstPerson;
            if (firstPerson) {
                fpPitch = std::clamp(fpPitch + md.y * 0.003f, -1.45f, 1.45f);
            } else {
                camPitch = std::clamp(camPitch + md.y * 0.003f, -0.2f, 1.25f);
                camDist = std::clamp(camDist - GetMouseWheelMove() * 0.6f, 2.5f, 16.0f);
            }
            if (IsKeyPressed(KEY_T)) fast = !fast;

            Vector2 mv{
                (float)(IsKeyDown(KEY_D) - IsKeyDown(KEY_A)),
                (float)(IsKeyDown(KEY_W) - IsKeyDown(KEY_S))
            };
            const float speed = IsKeyDown(KEY_LEFT_SHIFT) ? 9.0f : 5.0f;
            if (mv.x != 0.0f || mv.y != 0.0f) {
                mv = Vector2Normalize(mv);
                const float fx = -std::sin(camYaw), fz = -std::cos(camYaw);
                const float rx = std::cos(camYaw), rz = -std::sin(camYaw);
                const Vector3 dir{fx * mv.y - rx * mv.x, 0.0f, fz * mv.y - rz * mv.x};
                pos.x += dir.x * speed * dt;
                pos.z += dir.z * speed * dt;
                yaw = std::atan2(dir.x, dir.z);
            }
            if (firstPerson) yaw = camYaw + PI;     // in first person the body always faces where you look

            clip = (mv.x != 0.0f || mv.y != 0.0f)
                ? (IsKeyDown(KEY_LEFT_SHIFT) ? Character::Clip::Sprint : Character::Clip::Run)
                : Character::Clip::Idle;
            james.update(dt, clip);

            const float ground = (float)world::terrainH(pos.x, pos.z);
            vy -= 22.0f * dt;
            pos.y += vy * dt;
            if (pos.y <= ground) {
                pos.y = ground;
                vy = 0.0f;
                if (IsKeyPressed(KEY_SPACE)) vy = 7.5f;
            }

            hour += dt * (fast ? 0.5f : 0.02f);
            if (hour >= 24.0f) hour -= 24.0f;
            chunks.update(pos);
        }

        const float sunA = (hour - 6.0f) / 24.0f * 2.0f * PI;
        const float sunH = std::sin(sunA);
        const float day = std::clamp(sunH * 3.0f + 0.5f, 0.0f, 1.0f);
        const Color sky = lerpColor(Color{6, 8, 20, 255}, Color{140, 190, 235, 255}, day);

        Camera3D cam{};
        cam.up = {0, 1, 0};
        cam.projection = CAMERA_PERSPECTIVE;
        if (firstPerson) {
            // Eyes: slightly ahead of his face so his own chest and hands are in view when looking down.
            const Vector3 eye = james.eyeLocal();
            const float fx = -std::sin(camYaw), fz = -std::cos(camYaw);
            const float ahead = eye.z + 0.07f;
            cam.position = {pos.x + fx * ahead, pos.y + eye.y, pos.z + fz * ahead};
            cam.target = {
                cam.position.x + fx * std::cos(fpPitch),
                cam.position.y - std::sin(fpPitch),
                cam.position.z + fz * std::cos(fpPitch)
            };
            cam.fovy = 80;
        } else {
            // Third-person orbit camera aimed at James' torso.
            const Vector3 target{pos.x, pos.y + 0.9f, pos.z};
            cam.target = target;
            cam.position = {
                target.x + std::sin(camYaw) * std::cos(camPitch) * camDist,
                target.y + std::sin(camPitch) * camDist,
                target.z + std::cos(camYaw) * std::cos(camPitch) * camDist
            };
            cam.position.y = std::max(cam.position.y,
                (float)world::terrainH(cam.position.x, cam.position.z) + 0.6f);
            cam.fovy = 60;
        }

        BeginDrawing();
        ClearBackground(sky);
        rlSetClipPlanes(firstPerson ? 0.02 : 0.05, 3000.0);   // takes effect at BeginMode3D
        BeginMode3D(cam);

        const Color tint{
            (unsigned char)(70 + 185 * day),
            (unsigned char)(85 + 170 * day),
            (unsigned char)(125 + 130 * day), 255
        };
        chunks.draw(tint);
        // James is drawn unlit, so tint him like the terrain (a little brighter at night so he stays readable).
        const Color jamesTint{
            (unsigned char)(105 + 150 * day),
            (unsigned char)(120 + 135 * day),
            (unsigned char)(160 + 95 * day), 255
        };
        james.draw(pos, yaw, jamesTint, firstPerson);

        const Vector3 lp{
            (float)world::SPOT_A.x,
            (float)world::terrainH(world::SPOT_A.x, world::SPOT_A.z) + 2.0f,
            (float)world::SPOT_A.z
        };
        const float lightOn = 1.0f - day;
        if (lightOn > 0.05f) {
            BeginBlendMode(BLEND_ADDITIVE);
            const float d = Vector3Distance(cam.position, lp);
            const float size = std::max(10.0f, d * 0.05f);
            const unsigned char a = (unsigned char)(255 * lightOn);
            DrawBillboard(cam, glow, lp, size, Color{255, 230, 170, a});
            DrawBillboard(cam, glow, lp, size * 0.35f, Color{255, 255, 255, a});
            EndBlendMode();
        }
        EndMode3D();

        // Crosshair: a dot in the middle of the screen shows exactly where James is looking.
        const int cx = GetScreenWidth() / 2, cy = GetScreenHeight() / 2;
        DrawCircle(cx, cy, 4.0f, Fade(BLACK, 0.55f));
        DrawCircle(cx, cy, 2.5f, Fade(WHITE, 0.95f));

        DrawText(TextFormat("%02d:%02d  FPS %d  chunks %zu  [WASD move, Shift run, Space jump, V view, Esc pause, F11 fullscreen, T time x25]",
            (int)hour, (int)((hour - (int)hour) * 60), GetFPS(), chunks.count()),
            10, 10, 18, RAYWHITE);
        DrawText(TextFormat("Light bearing: %.0f m   (%s view)", Vector3Distance(pos, lp), firstPerson ? "first-person" : "third-person"),
            10, 34, 18, GOLD);

        if (paused) {
            switch (drawPauseMenu(menuSelected)) {
                case MenuAction::Resume: setPaused(false); break;
                case MenuAction::Fullscreen: ToggleBorderlessWindowed(); break;
                case MenuAction::Quit: quit = true; break;
                case MenuAction::None: break;
            }
        }
        EndDrawing();
    }

    james.release();      // free GPU resources while the GL context still exists
    chunks.clear();
    UnloadTexture(glow);
    CloseWindow();
    if (g_logFile != nullptr) std::fclose(g_logFile);
    return 0;
}