// The sky: a full-screen gradient that changes through the day. Blue by day, near-black at night, and at dawn and
// dusk a deep blue-violet dome with an orange glow hugging the horizon on the sun's side and a pink haze opposite.
// Drawn first each frame (before the 3D world), from the camera's viewing rays, so it needs no geometry.
#pragma once
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>

namespace sky {

inline const char* kFs = R"(#version 330
in vec2 fragTexCoord; in vec4 fragColor;
uniform vec2 uRes; uniform vec3 uFwd, uRight, uUp; uniform float uTanH, uAspect;
uniform vec3 uSun, uMoon;
uniform float uTime, uStarA;      // uStarA: how far the sky has turned since 6:00, so the stars wheel with the sun and moon
out vec4 finalColor;

float h31(vec3 p) { p = fract(p * 0.1031); p += dot(p, p.yzx + 33.33); return fract((p.x + p.y) * p.z); }
// One layer of stars: the sky is cut into cells, a few cells hold a star at a random spot.
float starLayer(vec3 dir, float scale, float chance, float radius) {
    vec3 sp = dir * scale, id = floor(sp);
    if (h31(id) > chance) return 0.0;
    vec3 at = id + 0.5 + (vec3(h31(id + 11.1), h31(id + 22.2), h31(id + 33.3)) - 0.5) * 0.7;
    float d = distance(sp, at) / radius;
    float bright = 0.35 + 0.65 * pow(h31(id + 44.4), 3.0);
    float twinkle = 0.78 + 0.22 * sin(uTime * (2.0 + 3.0 * h31(id + 55.5)) + h31(id + 66.6) * 40.0);
    return smoothstep(1.0, 0.0, d) * bright * twinkle;
}
void main() {
    vec2 ndc = gl_FragCoord.xy / uRes * 2.0 - 1.0;
    vec3 d = normalize(uFwd + uRight * (ndc.x * uTanH * uAspect) + uUp * (ndc.y * uTanH));
    float sunH = uSun.y;
    float dayAmt = smoothstep(-0.08, 0.30, sunH);
    float twi = exp(-(sunH * sunH) / 0.045);               // 1 with the sun on the horizon, fading over ~12 degrees

    vec3 zen = mix(vec3(0.012, 0.020, 0.060), vec3(0.38, 0.62, 0.92), dayAmt);
    vec3 hor = mix(vec3(0.030, 0.045, 0.110), vec3(0.62, 0.80, 0.95), dayAmt);
    zen = mix(zen, vec3(0.16, 0.20, 0.42), twi * 0.75);    // dusk dome: blue-violet
    hor = mix(hor, vec3(0.88, 0.40, 0.22), twi * 0.60);    // warm horizon
    float y = clamp(d.y, 0.0, 1.0);
    vec3 col = mix(hor, zen, pow(y, 0.45));

    vec2 hs = normalize(uSun.xz + vec2(1e-4)), hd = normalize(d.xz + vec2(1e-4));
    float side = dot(hs, hd);                               // 1 looking toward the sun, -1 away from it
    float band = pow(1.0 - y, 5.0);                         // strongest right at the horizon
    col += vec3(1.0, 0.40, 0.10) * twi * pow(max(side, 0.0), 2.5) * band * 0.75;
    col += vec3(0.35, 0.18, 0.30) * twi * pow(max(-side, 0.0), 2.0) * band * 0.6;

    float warm = 1.0 - smoothstep(0.0, 0.45, sunH);
    vec3 sunCol = mix(vec3(1.0, 0.93, 0.72), vec3(1.0, 0.50, 0.14), warm);
    float s = max(dot(d, uSun), 0.0);
    col += sunCol * (pow(s, 6.0) * 0.20 + pow(s, 40.0) * 0.35) * smoothstep(-0.12, 0.05, sunH);
    float m = max(dot(d, uMoon), 0.0);
    col += vec3(0.45, 0.55, 0.85) * pow(m, 60.0) * 0.25 * (1.0 - dayAmt) * smoothstep(-0.12, 0.05, uMoon.y);

    // Stars: only when the sun is well down, fainter near the horizon and washed out around the moon.
    float night = 1.0 - smoothstep(-0.14, 0.06, sunH);
    if (night > 0.0) {
        float ca = cos(uStarA), sa = sin(uStarA);
        vec3 sd = vec3(d.x * ca + d.y * sa, -d.x * sa + d.y * ca, d.z);        // sky direction -> fixed star coordinates
        float st = starLayer(sd, 110.0, 0.09, 0.16) + 1.5 * starLayer(sd, 55.0, 0.07, 0.22);
        vec3 tint = mix(vec3(0.70, 0.80, 1.0), vec3(1.0, 0.90, 0.75), h31(floor(sd * 55.0)));
        float fade = smoothstep(0.0, 0.25, d.y) * (1.0 - 0.85 * pow(max(dot(d, uMoon), 0.0), 10.0) * step(0.0, uMoon.y));
        col += tint * st * night * fade;
    }

    finalColor = vec4(clamp(col, 0.0, 1.0), 1.0);
}
)";

class Sky {
public:
    void init() {
        shader_ = LoadShaderFromMemory(nullptr, kFs);      // raylib's default vertex shader
        ready_ = shader_.id > 0;
        if (!ready_) { TraceLog(LOG_WARNING, "SKY: shader failed, using a flat colour"); return; }
        res_ = GetShaderLocation(shader_, "uRes");     fwd_ = GetShaderLocation(shader_, "uFwd");
        right_ = GetShaderLocation(shader_, "uRight"); up_ = GetShaderLocation(shader_, "uUp");
        tan_ = GetShaderLocation(shader_, "uTanH");    aspect_ = GetShaderLocation(shader_, "uAspect");
        sun_ = GetShaderLocation(shader_, "uSun");     moon_ = GetShaderLocation(shader_, "uMoon");
        time_ = GetShaderLocation(shader_, "uTime");   starA_ = GetShaderLocation(shader_, "uStarA");
    }
    void shutdown() { if (ready_) UnloadShader(shader_); ready_ = false; }
    bool ready() const { return ready_; }

    // Draws the sky over the whole window. Call after ClearBackground() and before BeginMode3D().
    // time: seconds (twinkle); sunAngle: the sun's angle round the sky, (hour - 6) / 24 * 2 pi (turns the stars).
    void draw(const Camera3D& cam, Vector3 sunDir, Vector3 moonDir, float time, float sunAngle) const {
        if (!ready_) return;
        const Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
        const Vector3 right = Vector3Normalize(Vector3CrossProduct(fwd, cam.up));
        const Vector3 up = Vector3CrossProduct(right, fwd);
        const float w = (float)GetRenderWidth(), h = (float)GetRenderHeight();
        const float res[2] = {w, h};
        const float tanH = std::tan(cam.fovy * DEG2RAD * 0.5f), aspect = w / h;
        SetShaderValue(shader_, res_, res, SHADER_UNIFORM_VEC2);
        SetShaderValue(shader_, fwd_, &fwd, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader_, right_, &right, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader_, up_, &up, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader_, tan_, &tanH, SHADER_UNIFORM_FLOAT);
        SetShaderValue(shader_, aspect_, &aspect, SHADER_UNIFORM_FLOAT);
        SetShaderValue(shader_, sun_, &sunDir, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader_, moon_, &moonDir, SHADER_UNIFORM_VEC3);
        SetShaderValue(shader_, time_, &time, SHADER_UNIFORM_FLOAT);
        SetShaderValue(shader_, starA_, &sunAngle, SHADER_UNIFORM_FLOAT);
        rlDisableDepthTest();                                // a 2D quad must not leave depth behind for the world
        BeginShaderMode(shader_);
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), WHITE);
        EndShaderMode();
        rlEnableDepthTest();
    }

private:
    Shader shader_{};
    bool ready_ = false;
    int res_ = -1, fwd_ = -1, right_ = -1, up_ = -1, tan_ = -1, aspect_ = -1, sun_ = -1, moon_ = -1, time_ = -1, starA_ = -1;
};

inline Sky& sky() {
    static Sky s;
    return s;
}

}  // namespace sky