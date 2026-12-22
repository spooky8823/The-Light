// THE LIGHT -- C++20 + raylib 5.5
// Infinite chunked terrain, imported James GLB, third-person camera, day/night cycle, drivable truck.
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
#include "citymesh.hpp"
#include "citymodels.hpp"
#include "roadmesh.hpp"
#include "settings.hpp"
#include "shadow.hpp"
#include "sky.hpp"
#include "truck.hpp"
#include "vegetation.hpp"
#include "world.hpp"

namespace {
constexpr int CHUNK_N = 33;
constexpr float CHUNK_S = 128.0f;
constexpr int VIEW_R = 6;
constexpr int BUILDS_PER_FRAME = 2;
// The truck rests on world::meshH(), which must interpolate between the same vertices the chunks draw.
static_assert(CHUNK_S / (CHUNK_N - 1) == world::GRID_STEP, "world::GRID_STEP must match the terrain mesh spacing");

class Chunk {
public:
    Chunk(int cx, int cz) : cx_(cx), cz_(cz) {
        build();
        roadMesh_ = roadmesh::build(cx_, cz_, CHUNK_S);
        veg_ = veg::vegetation().buildChunk(cx_, cz_, CHUNK_S);
    }
    ~Chunk() {
        veg::Vegetation::unload(veg_);
        if (model_.meshCount > 0) UnloadModel(model_);
        if (roadMesh_.vertexCount > 0) UnloadMesh(roadMesh_);
    }
    Chunk(const Chunk&) = delete;
    Chunk& operator=(const Chunk&) = delete;

    void drawTrees() const { veg::vegetation().drawChunk(veg_, cx_ * CHUNK_S, cz_ * CHUNK_S, CHUNK_S); }
    // Pushes a circle out of the tree trunks in this chunk. Returns true if it moved.
    bool resolveTrees(double& x, double& z, double radius) const {
        const double x0 = cx_ * CHUNK_S, z0 = cz_ * CHUNK_S;
        if (x < x0 - radius - 1.5 || x > x0 + CHUNK_S + radius + 1.5 || z < z0 - radius - 1.5 || z > z0 + CHUNK_S + radius + 1.5) return false;
        bool moved = false;
        for (const veg::Tree& t : veg_.trees) {
            const double trunk = std::clamp(0.028 * t.height + 0.12, 0.25, 0.75);
            const double dx = x - t.pos.x, dz = z - t.pos.z, reach = trunk + radius;
            const double d2 = dx * dx + dz * dz;
            if (d2 >= reach * reach || d2 < 1e-9) continue;
            const double d = std::sqrt(d2), k = (reach - d) / d;
            x += dx * k; z += dz * k;
            moved = true;
        }
        return moved;
    }

    void draw(Color tint) const {
        shadow::System& sh = shadow::system();
        if (model_.meshCount > 0) {
            if (sh.ready()) {
                Material& m = sh.receiverMat();              // terrain that receives shadows
                m.maps[MATERIAL_MAP_DIFFUSE].color = tint;
                for (int i = 0; i < model_.meshCount; ++i)
                    DrawMesh(model_.meshes[i], m, MatrixTranslate(cx_ * CHUNK_S, 0, cz_ * CHUNK_S));
            } else {
                DrawModel(model_, Vector3{cx_ * CHUNK_S, 0, cz_ * CHUNK_S}, 1.0f, tint);
            }
        }
        roadmesh::renderer().draw(roadMesh_, cx_ * CHUNK_S, cz_ * CHUNK_S, tint);
    }
    // Terrain into the shadow map (mountains shade the valleys).
    void drawShadow(const Material& depth) const {
        for (int i = 0; i < model_.meshCount; ++i)
            DrawMesh(model_.meshes[i], depth, MatrixTranslate(cx_ * CHUNK_S, 0, cz_ * CHUNK_S));
    }
    float centreX() const { return (cx_ + 0.5f) * CHUNK_S; }
    float centreZ() const { return (cz_ + 0.5f) * CHUNK_S; }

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
                const world::TerrainSample ts = world::terrainSample(wx, wz);
                const float h = static_cast<float>(ts.h);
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
                const float dirt = (float)world::bare(wx, wz);
                r += (0.32f - r) * dirt;
                g += (0.23f - g) * dirt;
                b += (0.12f - b) * dirt;
                const float rock = std::clamp(slope * 3.0f + (h - 150) / 200.0f, 0.0f, 1.0f);
                r += (0.40f - r) * rock;
                g += (0.38f - g) * rock;
                b += (0.36f - b) * rock;
                const float snow = std::clamp((h - 330) / 60.0f, 0.0f, 1.0f);
                r += (0.95f - r) * snow;
                g += (0.96f - g) * snow;
                b += (0.98f - b) * snow;
                // Road bed and the cuttings / embankments around it: bare gravel, fading out with the road's influence.
                const float gravel = (float)(ts.road * ts.road * ts.road);
                r += (0.43f - r) * gravel;
                g += (0.38f - g) * gravel;
                b += (0.30f - b) * gravel;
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
    Mesh roadMesh_{};       // the paving (empty for chunks without a road)
    veg::ChunkVeg veg_;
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
    void drawTrees() const { for (const auto& entry : chunks_) entry.second->drawTrees(); }
    bool resolveTrees(double& x, double& z, double radius) const {
        bool moved = false;
        for (const auto& entry : chunks_) moved |= entry.second->resolveTrees(x, z, radius);
        return moved;
    }
    void drawShadow(const Material& depth, Vector3 centre, float maxDist) const {
        for (const auto& entry : chunks_) {
            const Chunk& c = *entry.second;
            if (std::hypot(c.centreX() - centre.x, c.centreZ() - centre.z) < maxDist + CHUNK_S) c.drawShadow(depth);
        }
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

float wrapAngle(float a) {
    while (a > PI) a -= 2.0f * PI;
    while (a < -PI) a += 2.0f * PI;
    return a;
}
float lerpAngle(float a, float b, float t) { return a + wrapAngle(b - a) * t; }
float ease(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// Where James' feet are while he climbs in or out: outside the door (s = 0) -> doorway -> seat (s = 1), in the truck's frame.
Vector3 ridePath(float s, Vector3 from, Vector3 sill, Vector3 seat) {
    constexpr float split = 0.45f;
    if (s < split) return Vector3Lerp(from, sill, ease(s / split));
    return Vector3Lerp(sill, seat, ease((s - split) / (1.0f - split)));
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
enum class MenuAction { None, Resume, Video, Fullscreen, Quit };

MenuAction drawPauseMenu(int& selected) {
    constexpr int ITEMS = 4;
    static const char* labels[ITEMS] = {"Resume", "Video settings", "Fullscreen  (F11)", "Quit game"};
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

// ---- video settings page --------------------------------------------------------------------------
struct VideoResult { bool back = false; bool changed = false; };

// Rows: 0 shadow quality slider, 1 wind switch, 2 back. Keys: W/S choose, A/D or arrows adjust, Enter toggles.
VideoResult drawVideoMenu(settings::Settings& st, int& selected) {
    constexpr int ITEMS = 3;
    static bool dragging = false;
    const int sw = GetScreenWidth(), sh = GetScreenHeight();
    VideoResult res;

    DrawRectangle(0, 0, sw, sh, Fade(BLACK, 0.62f));
    const char* title = "VIDEO SETTINGS";
    DrawText(title, (sw - MeasureText(title, 44)) / 2, sh / 2 - 190, 44, RAYWHITE);

    if (IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S)) selected = (selected + 1) % ITEMS;
    if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W)) selected = (selected + ITEMS - 1) % ITEMS;

    const Vector2 mouse = GetMousePosition();
    const Vector2 mouseMove = GetMouseDelta();
    const float bw = 520.0f, gap = 14.0f;
    const float heights[ITEMS] = {92.0f, 52.0f, 52.0f};
    const float x = (sw - bw) / 2.0f;
    float y = sh / 2.0f - 120.0f;
    const auto step = [](int key1, int key2) { return IsKeyPressed(key1) || IsKeyPressed(key2) || IsKeyPressedRepeat(key1) || IsKeyPressedRepeat(key2); };

    for (int i = 0; i < ITEMS; ++i) {
        const Rectangle r{x, y, bw, heights[i]};
        y += heights[i] + gap;
        const bool hover = CheckCollisionPointRec(mouse, r);
        if (hover && (mouseMove.x != 0.0f || mouseMove.y != 0.0f)) selected = i;
        const bool isSelected = (selected == i);
        DrawRectangleRec(r, isSelected ? Color{70, 95, 140, 255} : Color{32, 34, 44, 255});
        DrawRectangleLinesEx(r, 2.0f, isSelected ? Color{170, 200, 255, 255} : Color{70, 72, 86, 255});

        if (i == 0) {
            const int size = shadow::sizeForPercent(st.shadowPercent);
            DrawText("Shadow quality", (int)r.x + 18, (int)r.y + 12, 22, RAYWHITE);
            const char* value = st.shadowPercent == 0 ? "Off"
                : TextFormat("%d%%   %d x %d", st.shadowPercent, size, size);
            DrawText(value, (int)(r.x + bw - 18 - MeasureText(value, 22)), (int)r.y + 12, 22, Color{200, 220, 255, 255});
            const Rectangle track{r.x + 18, r.y + 52, bw - 36, 8};
            DrawRectangleRec(track, Color{20, 22, 30, 255});
            DrawRectangleRec({track.x, track.y, track.width * st.shadowPercent / 100.0f, track.height}, Color{130, 175, 255, 255});
            DrawCircle((int)(track.x + track.width * st.shadowPercent / 100.0f), (int)(track.y + 4), 11.0f, RAYWHITE);
            const char* note = st.shadowPercent == 0 ? "Shadows are off (best performance)"
                : TextFormat("Higher = sharper, smoother edges.  About %d MB of video memory", (int)((long long)size * size * 4 / (1024 * 1024)));
            DrawText(note, (int)r.x + 18, (int)r.y + 68, 14, Color{170, 170, 185, 255});

            const Rectangle grab{track.x - 12, track.y - 14, track.width + 24, track.height + 28};
            if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointRec(mouse, grab)) { dragging = true; selected = 0; }
            if (dragging) {
                if (IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
                    const int v = (int)std::lround(std::clamp((mouse.x - track.x) / track.width, 0.0f, 1.0f) * 100.0f);
                    if (v != st.shadowPercent) { st.shadowPercent = v; res.changed = true; }
                } else {
                    dragging = false;
                    res.changed = true;                       // let go: apply and save
                }
            }
            if (isSelected) {
                if (step(KEY_LEFT, KEY_A)) { st.shadowPercent = std::max(0, st.shadowPercent - 5); res.changed = true; }
                if (step(KEY_RIGHT, KEY_D)) { st.shadowPercent = std::min(100, st.shadowPercent + 5); res.changed = true; }
            }
        } else if (i == 1) {
            const char* label = "Trees and grass sway in the wind";
            DrawText(label, (int)r.x + 18, (int)r.y + 15, 22, RAYWHITE);
            const char* value = st.wind ? "ON" : "OFF";
            DrawText(value, (int)(r.x + bw - 18 - MeasureText(value, 22)), (int)r.y + 15, 22,
                     st.wind ? Color{140, 230, 150, 255} : Color{230, 140, 140, 255});
            const bool flip = (hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) ||
                              (isSelected && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_LEFT) ||
                                              IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_A) || IsKeyPressed(KEY_D)));
            if (flip) { selected = 1; st.wind = !st.wind; res.changed = true; }
        } else {
            const char* label = "Back";
            DrawText(label, (int)(r.x + (bw - MeasureText(label, 22)) / 2.0f), (int)r.y + 15, 22, RAYWHITE);
            if ((hover && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) || (isSelected && (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE))))
                res.back = true;
        }
    }
    const char* hint = "Esc: back     W/S or mouse: choose     A/D or drag: adjust     Enter / click: toggle";
    DrawText(hint, (sw - MeasureText(hint, 16)) / 2, (int)(y + 6), 16, Color{170, 170, 180, 255});
    return res;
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
    Image discImg = GenImageGradientRadial(256, 256, 0.85f, WHITE, BLANK);     // crisp disc for the sun and moon
    Texture2D disc = LoadTextureFromImage(discImg);
    UnloadImage(discImg);

    shadow::system().init();
    citymesh::town().build();                 // the town: needs the shadow shaders, so it comes after them
    citymodels::models().load(std::string(GetApplicationDirectory()) + "assets/models/");   // houses, school, factory, shops, benches
    sky::sky().init();
    roadmesh::renderer().init(std::string(GetApplicationDirectory()) + "assets/veg/");
    veg::vegetation().load(std::string(GetApplicationDirectory()) + "assets/veg/");
    settings::Settings cfg = settings::load();
    shadow::system().setPercent(cfg.shadowPercent);
    veg::vegetation().setWindEnabled(cfg.wind);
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
        UnloadTexture(disc);
        CloseWindow();
        if (g_logFile != nullptr) std::fclose(g_logFile);
        return 1;
    }

    // The truck is optional: if it fails to load the game carries on without it.
    Truck truck;
    const std::string truckPath = std::string(GetApplicationDirectory()) + "assets/models/james_truck.glb";
    const bool haveTruck = truck.load(truckPath);
    if (shadow::system().ready()) {
        james.setReceiver(&shadow::system().receiverShader());
        truck.setReceiver(&shadow::system().receiverShader());
    }
    if (haveTruck) truck.place(12.0f, -12.0f, -PI / 2.0f);   // parked near James' start, driver's door facing him
    else TraceLog(LOG_WARNING, "TRUCK: could not load %s; continuing without the truck", truckPath.c_str());

    Character::Clip clip = Character::Clip::Idle;
    Vector3 pos{11, (float)world::walkH(11, -5), -5};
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
    float animTime = 0.0f;                          // drives wind and falling leaves; frozen while paused
    bool quit = false;
    int menuSelected = 0;
    int menuPage = 0;                               // 0 = pause menu, 1 = video settings
    int skipMouseFrames = 0;

    // Getting in and out of the truck. While not OnFoot, James is positioned in the truck's own frame.
    enum class Ride { OnFoot, Entering, Driving, Exiting };
    constexpr float RIDE_SECONDS = 1.5f;
    Ride ride = Ride::OnFoot;
    float rideT = 0.0f;                 // 0 = standing outside the door, 1 = seated; Entering runs up, Exiting runs down
    Vector3 rideFrom{};                 // where he was when he pressed E (truck-local)
    float rideFromYaw = 0.0f;
    Vector3 jLocal{};                   // James' feet in truck-local metres while attached
    float jYaw = 0.0f;                  // ...and his heading relative to the truck
    float doorCloseTimer = 0.0f;
    float lastTruckYaw = truck.yaw();
    float shake = 0.0f;                 // camera shake from crashes
    int room = -1;                      // which placeholder interior James is in (-1 = outside)
    int activeDoor = -1;                // the door he went through
    int nearDoor = -1;                  // door he is standing at (-2: the exit of the room)
    int fadePhase = 0;                  // 0 none, 1 fading to black, 2 fading back
    int fadeAction = 0;                 // 1 going in, 2 coming out
    int fadeDoor = -1;
    float fade = 0.0f;
    struct Puff { Vector3 p, v; float age, life, size; };
    std::vector<Puff> smoke;            // from a damaged engine
    float smokeDebt = 0.0f;
    float camDrive = 0.0f;              // 0 = camera follows James, 1 = follows the truck
    float camDistDrive = 9.0f;
    float mouseIdle = 0.0f;

    auto setPaused = [&](bool value) {
        paused = value;
        menuSelected = 0;
        menuPage = 0;
        TraceLog(LOG_INFO, "GAME: %s", paused ? "paused" : "resumed");
        if (paused) {
            EnableCursor();
        } else {
            DisableCursor();
            skipMouseFrames = 3;     // ignore the mouse jump caused by re-locking the cursor
        }
    };

    while (!quit && !WindowShouldClose()) {
        if (IsKeyPressed(KEY_ESCAPE)) {
            if (paused && menuPage == 1) { menuPage = 0; menuSelected = 1; settings::save(cfg); }   // back out of video settings
            else setPaused(!paused);
        }
        if (IsKeyPressed(KEY_F11)) ToggleBorderlessWindowed();

        const float dt = paused ? 0.0f : std::min(GetFrameTime(), 0.05f);

        if (!paused) {
            Vector2 md = GetMouseDelta();
            if (skipMouseFrames > 0) { md = {0.0f, 0.0f}; --skipMouseFrames; }
            camYaw -= md.x * 0.003f;
            mouseIdle = (md.x != 0.0f || md.y != 0.0f) ? 0.0f : mouseIdle + dt;
            if (IsKeyPressed(KEY_V)) {
                firstPerson = !firstPerson;
                if (ride != Ride::OnFoot) {           // in the truck: look straight ahead (camYaw = heading + PI, see below)
                    camYaw = truck.yaw() + PI;
                    fpPitch = 0.0f;
                }
            }
            if (firstPerson) {
                fpPitch = std::clamp(fpPitch + md.y * 0.003f, -1.45f, 1.45f);
            } else {
                camPitch = std::clamp(camPitch + md.y * 0.003f, -0.2f, 1.25f);
                if (ride != Ride::OnFoot) camDistDrive = std::clamp(camDistDrive - GetMouseWheelMove() * 0.8f, 4.0f, 24.0f);
                else camDist = std::clamp(camDist - GetMouseWheelMove() * 0.6f, 2.5f, 16.0f);
            }
            if (IsKeyPressed(KEY_T)) fast = !fast;
            if (haveTruck && IsKeyPressed(KEY_R) && (ride != Ride::OnFoot || Vector3Distance(pos, truck.position()) < 7.0f)) truck.repair();   // free for now

            if (ride == Ride::OnFoot) {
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
                if (haveTruck) truck.pushOut(pos.x, pos.z, 0.35f);      // can't walk through the truck
                if (room < 0) { double bx = pos.x, bz = pos.z; city::resolve(bx, bz, 0.4); pos.x = (float)bx; pos.z = (float)bz; }   // or the buildings
                else citymesh::roomClamp(room, pos.x, pos.z);                                                                      // inside: only the walls
                if (firstPerson) yaw = camYaw + PI;     // in first person the body always faces where you look

                clip = (mv.x != 0.0f || mv.y != 0.0f)
                    ? (IsKeyDown(KEY_LEFT_SHIFT) ? Character::Clip::Sprint : Character::Clip::Run)
                    : Character::Clip::Idle;
                james.update(dt, clip);

                const float ground = (float)world::walkH(pos.x, pos.z);
                vy -= 22.0f * dt;
                pos.y += vy * dt;
                if (pos.y <= ground) {
                    pos.y = ground;
                    vy = 0.0f;
                    if (IsKeyPressed(KEY_SPACE)) vy = 7.5f;
                }

                // E beside the driver's door: open it and climb in.
                if (haveTruck && IsKeyPressed(KEY_E) && std::fabs(truck.speed()) < 0.5f && truck.nearDriverDoor(pos, 2.0f)) {
                    ride = Ride::Entering;
                    rideT = 0.0f;
                    rideFrom = truck.worldToLocal(pos);
                    rideFromYaw = wrapAngle(yaw - truck.yaw());
                    vy = 0.0f;
                    truck.setDriverDoorOpen(true);
                    doorCloseTimer = 0.0f;
                    TraceLog(LOG_INFO, "GAME: getting into the truck");
                }
            }

            if (haveTruck) {
                // The truck is always simulated: parked with the handbrake on unless James is actually driving it.
                Truck::Controls ctl{0.0f, 0.0f, true};
                if (ride == Ride::Driving) {
                    ctl.throttle = (float)(IsKeyDown(KEY_W) || IsKeyDown(KEY_UP)) - (float)(IsKeyDown(KEY_S) || IsKeyDown(KEY_DOWN));
                    ctl.steer = (float)(IsKeyDown(KEY_A) || IsKeyDown(KEY_LEFT)) - (float)(IsKeyDown(KEY_D) || IsKeyDown(KEY_RIGHT));
                    ctl.handbrake = IsKeyDown(KEY_SPACE);
                }
                truck.update(dt, ctl);
                truck.collide([&chunks](float& x, float& z, float r) {   // buildings and tree trunks stop the truck too
                    double bx = x, bz = z;
                    bool hit = city::resolve(bx, bz, r);
                    hit |= chunks.resolveTrees(bx, bz, r);
                    x = (float)bx; z = (float)bz;
                    return hit;
                });
                shake = std::min(0.6f, shake + truck.takeImpact() * 0.035f);
                const float turned = wrapAngle(truck.yaw() - lastTruckYaw);
                lastTruckYaw = truck.yaw();

                if (ride != Ride::OnFoot) {
                    // The camera looks along the truck's heading when camYaw = heading + PI (it looks along
                    // (-sin camYaw, -cos camYaw), and sits behind James/the truck in third person).
                    // It is carried round with the truck (keeping whatever angle the player gave it)...
                    if (ride == Ride::Driving) {
                        camYaw += turned;
                        // ...and drifts back behind it when the mouse has been still for a while.
                        if (!firstPerson && mouseIdle > 1.5f && truck.speed() > 2.0f)
                            camYaw += wrapAngle(truck.yaw() + PI - camYaw) * std::min(1.0f, dt * 1.5f);
                    } else if (ride == Ride::Entering) {
                        camYaw += wrapAngle(truck.yaw() + PI - camYaw) * std::min(1.0f, dt * 2.5f);
                    }

                    const Truck::DriverRig dr = truck.driverRig();
                    const Character::SeatRig rig{dr.hip, dr.footL, dr.footR, dr.handL, dr.handR};
                    const Vector3 seatO = james.seatedOrigin(rig);
                    const Vector3 stand = truck.doorStand();
                    const Vector3 sill = truck.doorSill();
                    const float side = truck.driverSide();

                    if (ride == Ride::Driving && IsKeyPressed(KEY_E) && std::fabs(truck.speed()) < 2.0f) {
                        ride = Ride::Exiting;
                        truck.setDriverDoorOpen(true);
                        TraceLog(LOG_INFO, "GAME: getting out of the truck");
                    }
                    if (ride == Ride::Entering) {
                        rideT += dt / RIDE_SECONDS;
                        if (rideT >= 1.0f) {
                            rideT = 1.0f;
                            ride = Ride::Driving;
                            truck.setDriverDoorOpen(false);     // pull the door shut behind him
                        }
                    } else if (ride == Ride::Exiting) {
                        rideT -= dt / RIDE_SECONDS;
                    }

                    if (ride == Ride::Exiting && rideT <= 0.0f) {
                        // Back on his feet beside the door, facing away from the truck.
                        ride = Ride::OnFoot;
                        const Vector3 out = truck.localToWorld(stand);
                        pos.x = out.x;
                        pos.z = out.z;
                        pos.y = (float)world::walkH(pos.x, pos.z);
                        yaw = wrapAngle(truck.yaw() + side * PI / 2.0f);
                        vy = 0.0f;
                        doorCloseTimer = 1.5f;
                        james.update(0.0f, Character::Clip::Idle);
                    } else {
                        const float yawIn = -side * PI / 2.0f;      // facing into the cab
                        const float yawOut = side * PI / 2.0f;      // facing away from it
                        float blend = 1.0f;
                        if (ride == Ride::Driving) {
                            jLocal = seatO;
                            jYaw = 0.0f;
                        } else {
                            jLocal = ridePath(rideT, ride == Ride::Entering ? rideFrom : stand, sill, seatO);
                            if (ride == Ride::Entering) {
                                jYaw = lerpAngle(rideFromYaw, yawIn, ease(rideT / 0.25f));
                                jYaw = lerpAngle(jYaw, 0.0f, ease((rideT - 0.55f) / 0.35f));
                            } else {
                                jYaw = lerpAngle(0.0f, yawOut, ease((1.0f - rideT) / 0.35f));
                            }
                            blend = ease((rideT - 0.4f) / 0.6f);
                        }
                        james.updateAttached(dt, ride == Ride::Driving ? Character::Clip::Idle : Character::Clip::Walk, blend, rig);
                        pos = truck.localToWorld(jLocal);      // keeps the terrain streaming around the truck
                        vy = 0.0f;
                    }
                }

                // Shut the door a moment after he has stepped away from it.
                if (doorCloseTimer > 0.0f) {
                    doorCloseTimer -= dt;
                    if (doorCloseTimer <= 0.0f) truck.setDriverDoorOpen(false);
                }
            }

            // ---- doors: walk up, press E, fade out, appear inside an empty walled plot (and the same to come back out) ----
            nearDoor = -1;
            if (ride == Ride::OnFoot && fadePhase == 0) {
                if (room < 0) {
                    const auto& doors = city::plan().doors;
                    for (std::size_t i = 0; i < doors.size(); ++i) {
                        const city::Rect& z = doors[i].zone;
                        if (pos.x > z.x0 - 0.4 && pos.x < z.x1 + 0.4 && pos.z > z.z0 - 0.4 && pos.z < z.z1 + 0.4) { nearDoor = (int)i; break; }
                    }
                } else if (citymesh::nearRoomExit(room, pos.x, pos.z)) {
                    nearDoor = -2;
                }
                if (nearDoor != -1 && IsKeyPressed(KEY_E)) {
                    fadePhase = 1;
                    fadeAction = room < 0 ? 1 : 2;
                    fadeDoor = nearDoor >= 0 ? nearDoor : activeDoor;
                }
            }
            if (fadePhase == 1) {
                fade += dt / 0.25f;
                if (fade >= 1.0f) {
                    fade = 1.0f;
                    fadePhase = 2;
                    const city::Door& dr = city::plan().doors[(std::size_t)std::max(fadeDoor, 0)];
                    if (fadeAction == 1) {                                                   // in: the room of that kind of building
                        activeDoor = fadeDoor;
                        room = city::kModels[dr.model].room;
                        world::g_inRoom = true;
                        const Vector3 sp = citymesh::roomSpawn(room);
                        pos = {sp.x, (float)world::roomFloorY, sp.z};
                        yaw = 0.0f; camYaw = PI;                                             // facing into the room
                    } else {                                                                 // out: back in front of the door
                        room = -1;
                        world::g_inRoom = false;
                        const float dx = (float)city::kDirX[dr.facing & 3], dz = (float)city::kDirZ[dr.facing & 3];
                        pos = {(float)dr.exitX, (float)world::walkH(dr.exitX, dr.exitZ), (float)dr.exitZ};
                        yaw = std::atan2(dx, dz); camYaw = std::atan2(-dx, -dz);
                    }
                    vy = 0.0f;
                }
            } else if (fadePhase == 2) {
                fade -= dt / 0.30f;
                if (fade <= 0.0f) { fade = 0.0f; fadePhase = 0; }
            }

            hour += dt * (fast ? 0.5f : 0.02f);
            if (hour >= 24.0f) hour -= 24.0f;
            if (room < 0) chunks.update(pos);                                  // no streaming while inside a placeholder room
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
            const float fx = -std::sin(camYaw), fz = -std::cos(camYaw);
            if (ride != Ride::OnFoot) {
                // Seated: the eyes ride with the truck (tilting and bouncing with it).
                const Vector3 eye = truck.localToWorld(james.attachedEyeLocal(jLocal, jYaw));
                cam.position = {eye.x + fx * 0.07f, eye.y, eye.z + fz * 0.07f};
            } else {
                const Vector3 eye = james.eyeLocal();
                const float ahead = eye.z + 0.07f;
                cam.position = {pos.x + fx * ahead, pos.y + eye.y, pos.z + fz * ahead};
            }
            cam.target = {
                cam.position.x + fx * std::cos(fpPitch),
                cam.position.y - std::sin(fpPitch),
                cam.position.z + fz * std::cos(fpPitch)
            };
            cam.fovy = 80;
        } else {
            // Third-person orbit camera aimed at James' torso.
            // On foot the camera orbits James; in the truck it orbits the truck, further back. Entering or leaving
            // glides between the two (camDrive) instead of cutting.
            const float goal = (ride == Ride::Entering || ride == Ride::Driving) ? 1.0f : 0.0f;
            if (!paused) camDrive += (goal - camDrive) * std::min(1.0f, GetFrameTime() * 3.0f);
            Vector3 target{pos.x, pos.y + 0.9f, pos.z};
            if (haveTruck && camDrive > 0.001f) target = Vector3Lerp(target, truck.centreWorld(1.3f), camDrive);
            const float dist = Lerp(camDist, camDistDrive, camDrive);
            cam.target = target;
            cam.position = {
                target.x + std::sin(camYaw) * std::cos(camPitch) * dist,
                target.y + std::sin(camPitch) * dist,
                target.z + std::cos(camYaw) * std::cos(camPitch) * dist
            };
            if (room >= 0) citymesh::roomClamp(room, cam.position.x, cam.position.z);        // the camera stays inside the walls too
            cam.position.y = std::max(cam.position.y,
                (float)world::walkH(cam.position.x, cam.position.z) + 0.6f);
            cam.fovy = 60;
        }

        if (shake > 0.004f) {                                           // crash shake
            const float t = (float)GetTime() * 60.0f;
            const Vector3 off{std::sin(t * 1.7f) * shake * 0.12f, std::sin(t * 2.3f + 1.0f) * shake * 0.10f, std::sin(t * 1.3f + 2.0f) * shake * 0.12f};
            cam.position = Vector3Add(cam.position, off);
            cam.target = Vector3Add(cam.target, off);
        }
        if (!paused) {
            shake *= std::exp(-5.0f * GetFrameTime());
            const float dts = GetFrameTime();
            if (haveTruck && truck.health() < 50.0f) {                  // a hurt engine steams; a wrecked one smokes heavily
                smokeDebt += dts * (50.0f - truck.health()) * 0.5f;
                while (smokeDebt >= 1.0f) {
                    smokeDebt -= 1.0f;
                    const auto rnd = []() { return (float)GetRandomValue(-100, 100) / 100.0f; };
                    smoke.push_back({truck.smokeSource(), {rnd() * 0.5f, 1.6f + 0.6f * rnd(), rnd() * 0.5f}, 0.0f, 2.2f + 0.8f * rnd(), 0.5f});
                }
            }
            for (Puff& q : smoke) { q.age += dts; q.p = Vector3Add(q.p, Vector3Scale(q.v, dts)); q.v.x += 0.25f * dts; q.size = 0.5f + 1.9f * q.age / q.life; }
            smoke.erase(std::remove_if(smoke.begin(), smoke.end(), [](const Puff& q) { return q.age >= q.life; }), smoke.end());
        }

        BeginDrawing();
        if (!paused) animTime += GetFrameTime();

        // The sun crosses the sky by day and the moon by night; whichever is up lights the world and casts shadows.
        // Both sit on the sky dome, opposite each other.
        const Vector3 sunDir = Vector3Normalize({std::cos(sunA), std::sin(sunA), 0.3f});
        const Vector3 moonDir = Vector3Normalize({-std::cos(sunA), -std::sin(sunA), 0.2f});
        const auto smooth = [](float a, float b, float x) {
            const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        };
        const bool sunUp = sunH >= 0.0f;
        const float lightStrength = sunUp ? 0.9f * smooth(0.03f, 0.22f, sunH) : 0.45f * smooth(0.03f, 0.22f, -sunH);
        Vector3 toLight = sunUp ? sunDir : moonDir;
        toLight.y = std::max(toLight.y, 0.2f);                     // keep shadows from stretching to infinity at dawn
        {
            shadow::System& sh = shadow::system();
            sh.beginFrame();
            if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) sh.setPercent(cfg.shadowPercent);   // not while dragging the slider
            veg::vegetation().setWindEnabled(cfg.wind);
            const Vector3 shadowTint = sunUp ? Vector3{0.56f, 0.60f, 0.72f} : Vector3{0.60f, 0.66f, 0.85f};
            if (sh.enabled() && room < 0 && lightStrength > 0.02f && !sh.due()) {
                sh.reuse(lightStrength, shadowTint);                 // between renders, keep the last shadow map
            } else if (sh.enabled() && room < 0 && lightStrength > 0.02f) {
                sh.beginPass(pos, toLight, lightStrength, shadowTint);
                chunks.drawShadow(sh.depthMat(), pos, 450.0f);
                citymesh::town().drawShadow(sh.depthMat(), pos);
                citymodels::models().drawShadow(sh.depthMat(), pos);
                veg::vegetation().beginShadow(pos, animTime);
                chunks.drawTrees();
                veg::vegetation().endShadow();
                if (haveTruck) truck.draw(WHITE, &sh.depthMat());
                rlDisableBackfaceCulling();                                  // truck.draw() turns culling back on
                if (ride != Ride::OnFoot) james.drawAttached(truck.bodyMatrix(), jLocal, jYaw, WHITE, false, &sh.depthMat());
                else james.draw(pos, yaw, WHITE, false, &sh.depthMat());
                sh.endPass();
            } else {
                sh.off();
            }
            sh.upload(sh.receiverShader(), sh.receiverLocs());
            roadmesh::renderer().updateShadow();
        }

        ClearBackground(sky);
        sky::sky().draw(cam, sunDir, moonDir, animTime, sunA);                 // dawn / day / dusk / night gradient with the sun's glow
        rlSetClipPlanes(firstPerson ? 0.02 : 0.05, 3000.0);   // takes effect at BeginMode3D
        BeginMode3D(cam);

        // Around sunrise and sunset the light turns golden: pull blue (and a little green) out of everything lit.
        const float golden = std::exp(-(sunH * sunH) / 0.045f);
        const float gG = 1.0f - 0.10f * golden, gB = 1.0f - 0.32f * golden;
        const Color tint{
            (unsigned char)(70 + 185 * day),
            (unsigned char)((85 + 170 * day) * gG),
            (unsigned char)((125 + 130 * day) * gB), 255
        };
        if (room < 0) {
            chunks.draw(tint);
            citymesh::town().draw(tint, pos);
            citymodels::models().draw(tint, pos);
        } else {
            citymesh::town().drawRoom(room, tint);
        }
        veg::vegetation().begin(pos, cam, tint, animTime);
        chunks.drawTrees();
        veg::vegetation().drawGrass();
        veg::vegetation().end();
        // James is drawn unlit, so tint him like the terrain (a little brighter at night so he stays readable).
        const Color jamesTint{
            (unsigned char)(105 + 150 * day),
            (unsigned char)((120 + 135 * day) * gG),
            (unsigned char)((160 + 95 * day) * gB), 255
        };
        if (haveTruck) truck.draw(jamesTint);      // unlit like James, so it gets the same night brightening
        if (!smoke.empty()) {
            const Vector3 sFwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
            const Vector3 sUp = Vector3CrossProduct(Vector3Normalize(Vector3CrossProduct(sFwd, cam.up)), sFwd);
            const float hurt = haveTruck ? truck.health() / 50.0f : 1.0f;      // white steam -> black smoke as health drops
            const unsigned char grey = (unsigned char)(60 + 150 * std::clamp(hurt, 0.0f, 1.0f));
            rlDisableDepthMask();
            for (const Puff& q : smoke) {
                const float life = 1.0f - q.age / q.life;
                DrawBillboardPro(cam, glow, Rectangle{0, 0, (float)glow.width, (float)glow.height}, q.p, sUp, Vector2{q.size, q.size},
                                 Vector2{q.size * 0.5f, q.size * 0.5f}, 0.0f, Color{grey, grey, grey, (unsigned char)(150 * life * std::min(1.0f, q.age * 3.0f))});
            }
            rlEnableDepthMask();
        }
        if (ride != Ride::OnFoot) james.drawAttached(truck.bodyMatrix(), jLocal, jYaw, jamesTint, firstPerson);
        else james.draw(pos, yaw, jamesTint, firstPerson);

        // The sun and the moon themselves, far out on the sky dome (additive, so they glow against the sky).
        {
            const float R = 2600.0f;
            // DrawBillboard() keeps its quad upright in the world, so it squashes when you look up at the sky.
            // These face the camera squarely, so the sun and moon stay round wherever they are on screen.
            const Vector3 bbFwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
            const Vector3 bbRight = Vector3Normalize(Vector3CrossProduct(bbFwd, cam.up));
            const Vector3 bbUp = Vector3CrossProduct(bbRight, bbFwd);
            const auto faceCamera = [&](const Texture2D& tex, Vector3 at, float size, Color color) {
                DrawBillboardPro(cam, tex, Rectangle{0, 0, (float)tex.width, (float)tex.height}, at, bbUp,
                                 Vector2{size, size}, Vector2{size * 0.5f, size * 0.5f}, 0.0f, color);
            };
            BeginBlendMode(BLEND_ADDITIVE);
            rlDisableDepthMask();                       // layers must not hide each other (that cut the sun's edge)
            if (sunDir.y > -0.08f) {
                const unsigned char a = (unsigned char)(255 * smooth(-0.08f, 0.1f, sunDir.y));
                const Vector3 sp = Vector3Add(cam.position, Vector3Scale(sunDir, R));
                const float warm = 1.0f - smooth(0.0f, 0.45f, sunDir.y);         // 1 on the horizon: yellow turns orange
                const float big = 1.0f + 0.5f * warm;                            // and the sun looks larger when low
                const Color halo = lerpColor(Color{255, 215, 140, 255}, Color{255, 105, 25, 255}, warm);
                const Color mid = lerpColor(Color{255, 236, 170, 255}, Color{255, 135, 35, 255}, warm);
                const Color core = lerpColor(Color{255, 248, 225, 255}, Color{255, 170, 55, 255}, warm);
                faceCamera(glow, sp, R * 0.34f * big, Fade(halo, 0.55f * a / 255.0f));
                faceCamera(glow, sp, R * 0.11f * big, Fade(mid, a / 255.0f));
                faceCamera(disc, sp, R * 0.038f * big, Fade(core, a / 255.0f));
            }
            if (moonDir.y > -0.08f) {
                const unsigned char a = (unsigned char)(255 * smooth(-0.08f, 0.1f, moonDir.y));
                const Vector3 mp = Vector3Add(cam.position, Vector3Scale(moonDir, R));
                faceCamera(glow, mp, R * 0.16f, Color{120, 140, 200, (unsigned char)(a * 0.45f)});
                faceCamera(disc, mp, R * 0.030f, Color{225, 232, 255, a});
            }
            EndBlendMode();
            rlEnableDepthMask();
        }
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

        DrawText(TextFormat("%02d:%02d  FPS %d  chunks %zu  [%s]",
            (int)hour, (int)((hour - (int)hour) * 60), GetFPS(), chunks.count(),
            ride == Ride::OnFoot ? "WASD move, Shift run, Space jump, E truck door, V view, Esc pause, F11 fullscreen, T time x25"
                                 : "W/S gas+brake, A/D steer, Space handbrake, E get out, V view, Esc pause"),
            10, 10, 18, RAYWHITE);
        DrawText(TextFormat("Light bearing: %.0f m   (%s view)", Vector3Distance(pos, lp), firstPerson ? "first-person" : "third-person"),
            10, 34, 18, GOLD);
        if (haveTruck && (ride != Ride::OnFoot || Vector3Distance(pos, truck.position()) < 12.0f)) {
            const float hp = truck.health();
            const Color c = hp > 60.0f ? Color{120, 230, 140, 255} : (hp > 25.0f ? GOLD : Color{240, 90, 80, 255});
            DrawText(TextFormat("Truck condition: %.0f%%%s", hp, truck.wrecked() ? "  (wrecked)" : ""), 10, 58, 18, c);
            if (hp < 99.5f) DrawText("[R] repair (free for now)", 10, 80, 16, Color{200, 200, 200, 255});
        }

        if (haveTruck && !paused) {
            const char* prompt = nullptr;
            if (ride == Ride::OnFoot && std::fabs(truck.speed()) < 0.5f && truck.nearDriverDoor(pos, 2.0f)) prompt = "[E]  Get in the truck";
            else if (ride == Ride::Driving && std::fabs(truck.speed()) < 2.0f) prompt = "[E]  Get out";
            if (prompt != nullptr) {
                const int w = MeasureText(prompt, 24);
                const int px = (GetScreenWidth() - w) / 2, py = GetScreenHeight() - 110;
                DrawRectangle(px - 14, py - 8, w + 28, 40, Fade(BLACK, 0.55f));
                DrawText(prompt, px, py, 24, RAYWHITE);
            }
            if (ride == Ride::Driving) {
                const char* kmh = TextFormat("%d km/h", (int)std::lround(std::fabs(truck.speed()) * 3.6f));
                DrawText(kmh, GetScreenWidth() - MeasureText(kmh, 34) - 24, GetScreenHeight() - 64, 34, RAYWHITE);
            }
        }

        if (!paused && fadePhase == 0 && nearDoor != -1) {
            const char* what = nearDoor >= 0 ? city::kModels[city::plan().doors[(std::size_t)nearDoor].model].enterText : "Go back outside";
            const char* text = TextFormat("[E]  %s", what);
            const int w = MeasureText(text, 24);
            const int px = (GetScreenWidth() - w) / 2, py = GetScreenHeight() - 110;
            DrawRectangle(px - 14, py - 8, w + 28, 40, Fade(BLACK, 0.55f));
            DrawText(text, px, py, 24, RAYWHITE);
        }
        if (fade > 0.0f) DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Fade(BLACK, fade));

        if (paused && menuPage == 1) {
            const VideoResult vr = drawVideoMenu(cfg, menuSelected);
            if (vr.changed && !IsMouseButtonDown(MOUSE_BUTTON_LEFT)) settings::save(cfg);
            if (vr.back) { menuPage = 0; menuSelected = 1; settings::save(cfg); }
        } else if (paused) {
            switch (drawPauseMenu(menuSelected)) {
                case MenuAction::Resume: setPaused(false); break;
                case MenuAction::Video: menuPage = 1; menuSelected = 0; break;
                case MenuAction::Fullscreen: ToggleBorderlessWindowed(); break;
                case MenuAction::Quit: quit = true; break;
                case MenuAction::None: break;
            }
        }
        EndDrawing();
    }

    settings::save(cfg);
    james.release();      // free GPU resources while the GL context still exists
    truck.release();
    chunks.clear();
    roadmesh::renderer().shutdown();
    veg::vegetation().shutdown();
    citymodels::models().release();
    citymesh::town().release();
    shadow::system().shutdown();
    sky::sky().shutdown();
    UnloadTexture(glow);
    UnloadTexture(disc);
    CloseWindow();
    if (g_logFile != nullptr) std::fclose(g_logFile);
    return 0;
}