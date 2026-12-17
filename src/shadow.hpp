// Real-time shadows: the sun by day and the moon by night render the scene's depth from their point of view into a
// shadow map, and every shader that receives shadows compares its own light-space depth against that map.
// The map follows the player (snapped to whole texels so edges don't shimmer) and covers kRadius metres around him.
#pragma once
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace shadow {

inline constexpr int kSize = 2048;          // shadow map resolution (texels per side); 4096 is sharper but costs fps
inline constexpr float kRadius = 90.0f;     // half-width of the shadowed area around the player, in metres
inline constexpr int kUpdateEvery = 2;      // re-render the map every Nth frame (1 = every frame); in between it is reused
inline constexpr float kSpan = 1200.0f;     // depth range the light sees, in metres (mountains toward the sun still cast)
inline constexpr int kSlot = 10;            // texture unit the shadow map is bound to

// Added to the top of every shader that receives shadows (right after its #version line). shadowMul() returns the
// colour multiplier for a world position: 1 in light, a bluish darkening in shadow.
//   n    : world normal (or the light direction for foliage, which has no meaningful normal)
//   bias : how far (metres) a surface may sit behind the stored depth and still count as lit
inline const char* kGlsl = R"(
uniform sampler2D shadowMap; uniform mat4 lightVP; uniform vec3 uLightDir;
uniform float uShadowStr; uniform vec3 uShadowTint;
float shadowDepthAt(vec2 uv) { return textureLod(shadowMap, uv, 0.0).r; }
// soft: 4 taps (smooth edges) or 1 tap (cheap, for grass and litter where overdraw is heavy)
vec3 shadowCore(vec3 wp, vec3 n, float bias, bool soft) {
    if (uShadowStr <= 0.001) return vec3(1.0);
    n = normalize(n);
    float ndl = dot(n, uLightDir);
    vec4 lp = lightVP * vec4(wp + n * 0.05, 1.0);
    vec3 c = lp.xyz / lp.w * 0.5 + 0.5;
    float edge = max(abs(c.x * 2.0 - 1.0), abs(c.y * 2.0 - 1.0));
    if (edge >= 1.0 || c.z >= 1.0 || c.z <= 0.0) return vec3(1.0);
    float b = (bias + 0.4 * (1.0 - clamp(ndl, 0.0, 1.0))) / @SPAN@;
    float z = c.z - b;
    float lit;
    if (soft) {
        float o = 0.75 / @RES@;
        lit = 0.25 * (step(z, shadowDepthAt(c.xy + vec2(-o, -o))) + step(z, shadowDepthAt(c.xy + vec2(o, -o)))
                    + step(z, shadowDepthAt(c.xy + vec2(-o, o))) + step(z, shadowDepthAt(c.xy + vec2(o, o))));
    } else {
        lit = step(z, shadowDepthAt(c.xy));
    }
    lit *= smoothstep(0.0, 0.2, ndl);                 // surfaces turned away from the light are in shade too
    lit = mix(lit, 1.0, smoothstep(0.8, 1.0, edge));  // fade out at the edge of the map
    return mix(vec3(1.0), uShadowTint, (1.0 - lit) * uShadowStr);
}
vec3 shadowMul(vec3 wp, vec3 n, float bias) { return shadowCore(wp, n, bias, true); }
vec3 shadowMulFast(vec3 wp, vec3 n, float bias) { return shadowCore(wp, n, bias, false); }
)";

// Puts the shadow GLSL after the #version line of a shader source.
inline std::string withShadow(const char* src) {
    std::string glsl = kGlsl;
    const auto sub = [&glsl](const std::string& token, const std::string& value) {
        for (std::size_t p = glsl.find(token); p != std::string::npos; p = glsl.find(token, p + value.size()))
            glsl.replace(p, token.size(), value);
    };
    sub("@SPAN@", std::to_string(kSpan));
    sub("@RES@", std::to_string((float)kSize));
    std::string out = src;
    out.insert(out.find('\n') + 1, glsl);
    return out;
}

// Depth-only shader for things that are not instanced (terrain, James, the truck).
inline const char* kDepthVs = R"(#version 330
in vec3 vertexPosition;
uniform mat4 mvp;
void main() { gl_Position = mvp * vec4(vertexPosition, 1.0); }
)";
inline const char* kDepthFs = R"(#version 330
void main() { }
)";

// The shader for terrain, James and the truck: raylib's default look (texture * colour * vertex colour) plus shadows.
inline const char* kReceiverVs = R"(#version 330
in vec3 vertexPosition; in vec2 vertexTexCoord; in vec3 vertexNormal; in vec4 vertexColor;
uniform mat4 mvp; uniform mat4 matModel;
out vec2 uv; out vec4 col; out vec3 wpos; out vec3 wnor;
void main() {
    uv = vertexTexCoord; col = vertexColor;
    wpos = (matModel * vec4(vertexPosition, 1.0)).xyz;
    wnor = mat3(matModel) * vertexNormal;
    gl_Position = mvp * vec4(vertexPosition, 1.0);
}
)";
inline const char* kReceiverFs = R"(#version 330
in vec2 uv; in vec4 col; in vec3 wpos; in vec3 wnor;
uniform sampler2D texture0; uniform vec4 colDiffuse;
out vec4 finalColor;
void main() {
    vec4 c = texture(texture0, uv) * colDiffuse * col;
    finalColor = vec4(c.rgb * shadowMul(wpos, wnor, 0.12), c.a);
}
)";

struct Locs { int map = -1, vp = -1, dir = -1, str = -1, tint = -1; };

class System {
public:
    void init() {
        if (ready_) return;
        // depth texture + framebuffer without a colour attachment
        fbo_.id = rlLoadFramebuffer();
        fbo_.texture.width = kSize;
        fbo_.texture.height = kSize;
        if (fbo_.id > 0) {
            rlEnableFramebuffer(fbo_.id);
            fbo_.depth.id = rlLoadTextureDepth(kSize, kSize, false);
            fbo_.depth.width = kSize;
            fbo_.depth.height = kSize;
            fbo_.depth.mipmaps = 1;
            rlFramebufferAttach(fbo_.id, fbo_.depth.id, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
            const bool ok = rlFramebufferComplete(fbo_.id);
            rlDisableFramebuffer();
            if (!ok) { TraceLog(LOG_WARNING, "SHADOW: framebuffer incomplete, shadows disabled"); return; }
        } else {
            TraceLog(LOG_WARNING, "SHADOW: could not create framebuffer, shadows disabled");
            return;
        }
        depthMat_ = LoadMaterialDefault();
        depthMat_.shader = LoadShaderFromMemory(kDepthVs, kDepthFs);
        recvMat_ = LoadMaterialDefault();
        recvMat_.shader = LoadShaderFromMemory(shadow::withShadow(kReceiverVs).c_str(), shadow::withShadow(kReceiverFs).c_str());
        recvLocs_ = locate(recvMat_.shader);
        ready_ = depthMat_.shader.id > 0 && recvMat_.shader.id > 0;
        if (!ready_) TraceLog(LOG_WARNING, "SHADOW: shaders failed to build, shadows disabled");
    }
    void shutdown() {
        if (fbo_.id > 0) rlUnloadFramebuffer(fbo_.id);   // also frees the attached depth texture
        fbo_ = {};
        if (depthMat_.maps) UnloadMaterial(depthMat_);
        if (recvMat_.maps) UnloadMaterial(recvMat_);
        depthMat_ = {}; recvMat_ = {};
        ready_ = false;
    }
    bool ready() const { return ready_; }

    // Material used to draw things into the shadow map (depth only).
    const Material& depthMat() const { return depthMat_; }
    // Material for terrain: raylib's default look plus shadows. Set its colour to tint before drawing.
    Material& receiverMat() { return recvMat_; }
    const Shader& receiverShader() const { return recvMat_.shader; }
    const Locs& receiverLocs() const { return recvLocs_; }

    static Locs locate(const Shader& s) {
        Locs l;
        l.map = GetShaderLocation(s, "shadowMap");
        l.vp = GetShaderLocation(s, "lightVP");
        l.dir = GetShaderLocation(s, "uLightDir");
        l.str = GetShaderLocation(s, "uShadowStr");
        l.tint = GetShaderLocation(s, "uShadowTint");
        return l;
    }
    // Hands this frame's light to a shader. Cheap; call once per frame per receiving shader.
    void upload(const Shader& s, const Locs& l) const {
        if (!ready_ || s.id == 0) return;
        const int slot = kSlot;
        if (l.map >= 0) SetShaderValue(s, l.map, &slot, SHADER_UNIFORM_INT);
        if (l.vp >= 0) SetShaderValueMatrix(s, l.vp, vp_);
        if (l.dir >= 0) SetShaderValue(s, l.dir, &dir_, SHADER_UNIFORM_VEC3);
        if (l.str >= 0) SetShaderValue(s, l.str, &strength_, SHADER_UNIFORM_FLOAT);
        if (l.tint >= 0) SetShaderValue(s, l.tint, &tint_, SHADER_UNIFORM_VEC3);
    }

    // Start of every frame: the shadow map must not be bound while it is being rendered into.
    void beginFrame() {
        rlActiveTextureSlot(kSlot);
        rlDisableTexture();
        rlActiveTextureSlot(0);
    }

    // True when the map should be re-rendered this frame (every kUpdateEvery frames, or when it holds nothing yet).
    bool due() {
        if (!valid_ || ++frame_ >= kUpdateEvery) { frame_ = 0; return true; }
        return false;
    }
    // Skipped frame: keep last frame's map and matrices (they match each other), just rebind it.
    void reuse(float strength, Vector3 tint) {
        strength_ = strength; tint_ = tint;
        rlActiveTextureSlot(kSlot);
        rlEnableTexture(fbo_.depth.id);
        rlActiveTextureSlot(0);
    }
    // Renders into the shadow map until endPass(). toLight points from the ground toward the sun or moon.
    // Draw the casters between the two calls (with depthMat() for plain meshes).
    void beginPass(Vector3 center, Vector3 toLight, float strength, Vector3 tint) {
        const Vector3 L = Vector3Normalize(toLight);
        dir_ = L; strength_ = strength; tint_ = tint;
        const Vector3 f = Vector3Negate(L);
        const Vector3 up = std::fabs(L.y) > 0.95f ? Vector3{1, 0, 0} : Vector3{0, 1, 0};
        const Vector3 r = Vector3Normalize(Vector3CrossProduct(f, up));
        const Vector3 u = Vector3CrossProduct(r, f);
        // snap the centre to whole texels in light space so the shadows don't crawl as the player moves
        const float texel = 2.0f * kRadius / (float)kSize;
        const float cx = Vector3DotProduct(center, r), cy = Vector3DotProduct(center, u);
        const float sx = std::floor(cx / texel) * texel - cx, sy = std::floor(cy / texel) * texel - cy;
        const Vector3 c{center.x + r.x * sx + u.x * sy, center.y + r.y * sx + u.y * sy, center.z + r.z * sx + u.z * sy};

        Camera3D cam{};
        cam.position = Vector3Add(c, Vector3Scale(L, kSpan * 0.5f));
        cam.target = c;
        cam.up = up;
        cam.projection = CAMERA_ORTHOGRAPHIC;
        cam.fovy = 2.0f * kRadius;
        rlSetClipPlanes(1.0, 1.0 + kSpan);
        BeginTextureMode(fbo_);
        ClearBackground(WHITE);
        BeginMode3D(cam);
        vp_ = MatrixMultiply(rlGetMatrixModelview(), rlGetMatrixProjection());
        rlDisableBackfaceCulling();
    }
    void endPass() {
        rlEnableBackfaceCulling();
        EndMode3D();
        EndTextureMode();
        valid_ = true;
        rlActiveTextureSlot(kSlot);
        rlEnableTexture(fbo_.depth.id);
        rlActiveTextureSlot(0);
    }
    // No light worth casting shadows (the sun and moon are both near the horizon): receivers skip the lookup.
    void off() { strength_ = 0.0f; valid_ = false; }

private:
    bool ready_ = false, valid_ = false;
    int frame_ = 0;
    RenderTexture2D fbo_{};
    Material depthMat_{}, recvMat_{};
    Locs recvLocs_{};
    Matrix vp_ = MatrixIdentity();
    Vector3 dir_{0, 1, 0}, tint_{0.5f, 0.56f, 0.74f};
    float strength_ = 0.0f;
};

inline System& system() {
    static System s;
    return s;
}

}  // namespace shadow