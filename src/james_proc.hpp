// Procedural James v2: smooth, rounded, lit human built from ellipsoids and tapered tubes.
// Raylib-free: build() returns a triangle list with per-vertex lighting baked in (Gouraud),
// so it looks 3D without a shader. main.cpp just submits the triangles.
// Outfit: rumpled blue denim shirt (open) over a beige tee, olive-khaki trousers, messy dark hair,
// tired eyes, a small smile.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace pj {

struct V3 { float x = 0, y = 0, z = 0; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float len(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 norm(V3 a) { const float l = len(a); return l > 1e-8f ? a * (1.0f / l) : V3{0, 1, 0}; }

struct Col { uint8_t r, g, b; };
struct Vtx { V3 p; uint8_t r, g, b; };
struct Tri { Vtx v[3]; };

struct Light {
    V3 dir{0.4f, 0.8f, 0.3f};                    // direction TOWARDS the light (world)
    float dif[3]{1.0f, 0.95f, 0.85f};
    float skyAmb[3]{0.42f, 0.50f, 0.60f};
    float groundAmb[3]{0.22f, 0.26f, 0.18f};
};

struct Xf {                                      // rotation (orthonormal) + translation
    float m[3][3]{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    V3 t;
    V3 apply(V3 p) const {
        return {m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + t.x,
                m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + t.y,
                m[2][0] * p.x + m[2][1] * p.y + m[2][2] * p.z + t.z};
    }
    V3 rot(V3 p) const { Xf r = *this; r.t = {}; return r.apply(p); }
    Xf mul(const Xf& o) const {                 // this * o
        Xf r;
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) r.m[i][j] = m[i][0] * o.m[0][j] + m[i][1] * o.m[1][j] + m[i][2] * o.m[2][j];
        r.t = apply(o.t);
        return r;
    }
    static Xf translate(V3 t) { Xf r; r.t = t; return r; }
    static Xf rotX(float deg) { Xf r; const float a = deg * 0.0174532925f, c = std::cos(a), s = std::sin(a);
        r.m[1][1] = c; r.m[1][2] = -s; r.m[2][1] = s; r.m[2][2] = c; return r; }
    static Xf rotY(float deg) { Xf r; const float a = deg * 0.0174532925f, c = std::cos(a), s = std::sin(a);
        r.m[0][0] = c; r.m[0][2] = s; r.m[2][0] = -s; r.m[2][2] = c; return r; }
    static Xf rotZ(float deg) { Xf r; const float a = deg * 0.0174532925f, c = std::cos(a), s = std::sin(a);
        r.m[0][0] = c; r.m[0][1] = -s; r.m[1][0] = s; r.m[1][1] = c; return r; }
};

class Man {
public:
    void update(float dt, float speed) {
        speed_ = speed;
        if (speed > 0.1f) phase_ += dt * (6.0f + speed * 0.7f);
        time_ += dt;
    }

    const std::vector<Tri>& build(V3 pos, float yawDeg, const Light& light) {
        tris_.clear();
        L_ = light; L_.dir = norm(light.dir);
        cur_ = Xf::translate(pos).mul(Xf::rotY(yawDeg));
        stack_.clear();

        const float amp = std::clamp(speed_ / 3.0f, 0.0f, 1.0f);
        const float run = std::clamp((speed_ - 5.0f) / 4.0f, 0.0f, 1.0f);
        const float swing = (24.0f + 22.0f * run) * amp;
        const float kneeMax = (32.0f + 38.0f * run) * amp;
        const float bob = std::fabs(std::cos(phase_)) * 0.035f * amp;
        const float lean = 2.0f + 8.0f * run * amp;
        const float breathe = std::sin(time_ * 1.8f) * 0.004f * (1.0f - amp);
        cur_ = cur_.mul(Xf::translate({0, bob, 0}));

        // ---- legs
        const float hipR = leg(+1, phase_, swing, kneeMax);
        const float hipL = leg(-1, phase_ + 3.14159265f, swing, kneeMax);

        // ---- pelvis
        ell({0, 0.93f, 0}, {0.17f, 0.11f, 0.118f}, TROUSER, 14, 8);
        ell({0, 1.00f, 0}, {0.17f, 0.03f, 0.118f}, BELT, 10, 4);

        // ---- upper body (pivot at hips)
        push();
        mv({0, 0.93f, 0});
        rx(lean);
        ry(-std::sin(phase_) * 4.0f * amp);

        ell({0, 0.06f, 0}, {0.172f, 0.10f, 0.125f}, DENIM, 14, 8);          // shirt hem over the hips
        ell({0, 0.21f, 0}, {0.168f, 0.17f, 0.118f}, DENIM, 14, 8);          // waist / belly
        ell({0, 0.39f, 0.004f}, {0.2f, 0.19f, 0.125f}, DENIM, 14, 9);       // chest
        ell({0, 0.535f, -0.008f}, {0.165f, 0.07f, 0.1f}, DENIM, 14, 6);     // shoulders / trapezius
        ell({0, 0.40f, 0.1f}, {0.075f, 0.15f, 0.04f}, TEE, 10, 8);          // beige tee visible through the open shirt
        for (int s = -1; s <= 1; s += 2) {                                   // collar points
            push(); mv({s * 0.062f, 0.50f, 0.115f}); rz(-s * 24.0f);
            ell({0, 0, 0}, {0.026f, 0.06f, 0.016f}, DENIM_D, 6, 5);          // collar point
            pop();
        }
        arm(+1, -hipR * 0.9f, amp);
        arm(-1, -hipL * 0.9f, amp);

        // neck + head
        tube({0, 0.55f, -0.005f}, {0, 0.66f + breathe, 0.01f}, 0.056f, 0.050f, SKIN);
        push();
        mv({0, 0.775f + breathe, 0.012f});
        head();
        pop();
        pop();
        return tris_;
    }

private:
    // ---- transform stack
    void push() { stack_.push_back(cur_); }
    void pop() { cur_ = stack_.back(); stack_.pop_back(); }
    void mv(V3 t) { cur_ = cur_.mul(Xf::translate(t)); }
    void rx(float d) { cur_ = cur_.mul(Xf::rotX(d)); }
    void ry(float d) { cur_ = cur_.mul(Xf::rotY(d)); }
    void rz(float d) { cur_ = cur_.mul(Xf::rotZ(d)); }

    // ---- shading
    Col lit(V3 nWorld, Col base) const {
        const float ndl = std::max(0.0f, dot(nWorld, L_.dir));
        const float h = 0.5f * (nWorld.y + 1.0f);
        const float c[3] = {(float)base.r, (float)base.g, (float)base.b};
        float o[3];
        for (int i = 0; i < 3; i++) {
            const float amb = L_.groundAmb[i] + (L_.skyAmb[i] - L_.groundAmb[i]) * h;
            o[i] = std::clamp(c[i] * (amb + L_.dif[i] * ndl), 0.0f, 255.0f);
        }
        return {(uint8_t)o[0], (uint8_t)o[1], (uint8_t)o[2]};
    }
    void emit(const V3 p[3], const V3 n[3], Col base) {
        Tri t;
        for (int i = 0; i < 3; i++) { const Col c = lit(n[i], base); t.v[i] = {p[i], c.r, c.g, c.b}; }
        tris_.push_back(t);
    }

    // ---- primitives (centre/radii in the current local frame)
    void ell(V3 c, V3 r, Col col, int seg = 10, int rings = 7) {
        std::vector<V3> P, N;
        P.reserve((rings + 1) * (seg + 1)); N.reserve(P.capacity());
        for (int i = 0; i <= rings; i++) {
            const float th = 3.14159265f * i / rings, st = std::sin(th), ct = std::cos(th);
            for (int j = 0; j <= seg; j++) {
                const float ph = 6.2831853f * j / seg;
                const V3 u{st * std::cos(ph), ct, st * std::sin(ph)};
                P.push_back(cur_.apply({c.x + u.x * r.x, c.y + u.y * r.y, c.z + u.z * r.z}));
                N.push_back(norm(cur_.rot({u.x / r.x, u.y / r.y, u.z / r.z})));
            }
        }
        for (int i = 0; i < rings; i++)
            for (int j = 0; j < seg; j++) {
                const int a = i * (seg + 1) + j, b = a + 1, c2 = a + seg + 1, d = c2 + 1;
                const V3 t1[3] = {P[a], P[c2], P[b]}, n1[3] = {N[a], N[c2], N[b]};
                const V3 t2[3] = {P[b], P[c2], P[d]}, n2[3] = {N[b], N[c2], N[d]};
                if (i > 0) emit(t1, n1, col);
                if (i < rings - 1) emit(t2, n2, col);
            }
    }
    void tube(V3 p0, V3 p1, float r0, float r1, Col col, int sides = 10) {
        const V3 axis = norm(p1 - p0);
        const V3 ref = std::fabs(axis.y) < 0.9f ? V3{0, 1, 0} : V3{1, 0, 0};
        const V3 u = norm(cross(axis, ref)), v = cross(axis, u);
        const float slope = (r0 - r1) / std::max(1e-6f, len(p1 - p0));
        std::vector<V3> A, B, N;
        for (int j = 0; j <= sides; j++) {
            const float a = 6.2831853f * j / sides;
            const V3 d = u * std::cos(a) + v * std::sin(a);
            A.push_back(cur_.apply(p0 + d * r0));
            B.push_back(cur_.apply(p1 + d * r1));
            N.push_back(norm(cur_.rot(norm(d + axis * slope))));
        }
        for (int j = 0; j < sides; j++) {
            const V3 t1[3] = {A[j], B[j], A[j + 1]}, n1[3] = {N[j], N[j], N[j + 1]};
            const V3 t2[3] = {A[j + 1], B[j], B[j + 1]}, n2[3] = {N[j + 1], N[j], N[j + 1]};
            emit(t1, n1, col); emit(t2, n2, col);
        }
    }

    // ---- body parts
    float leg(float side, float ph, float swing, float kneeMax) {
        const float hip = swing * std::sin(ph);
        const float knee = kneeMax * std::max(0.0f, -std::cos(ph));
        push();
        mv({side * 0.09f, 0.92f, 0});
        rx(hip);
        ell({0, 0, 0}, {0.104f, 0.104f, 0.106f}, TROUSER, 12, 8);              // hip
        tube({0, 0, 0}, {0, -0.43f, 0.0f}, 0.102f, 0.068f, TROUSER, 12);            // thigh
        mv({0, -0.43f, 0});
        rx(knee);
        ell({0, 0, 0}, {0.068f, 0.068f, 0.07f}, TROUSER_D, 12, 8);                 // knee
        tube({0, 0, 0}, {0, -0.40f, -0.004f}, 0.066f, 0.054f, TROUSER_D, 12);      // shin
        ell({0, -0.13f, -0.016f}, {0.062f, 0.115f, 0.066f}, TROUSER_D, 12, 8);      // calf
        ell({0, -0.40f, 0.0f}, {0.057f, 0.03f, 0.06f}, TROUSER_D, 10, 5);       // hem
        ell({0, -0.455f, 0.058f}, {0.054f, 0.045f, 0.138f}, SHOE, 12, 8);        // shoe
        ell({0, -0.489f, 0.062f}, {0.056f, 0.014f, 0.142f}, SOLE, 10, 4);         // sole
        pop();
        return hip;
    }
    void arm(float side, float deg, float amp) {
        push();
        mv({side * 0.218f, 0.49f, 0});
        rz(side * 3.0f);
        rx(deg);
        ell({0, 0, 0}, {0.058f, 0.058f, 0.058f}, DENIM);                        // shoulder
        tube({0, 0, 0}, {0, -0.28f, 0}, 0.058f, 0.05f, DENIM);                  // sleeve
        mv({0, -0.28f, 0});
        rx(-(10.0f + 38.0f * amp));                                             // elbow
        ell({0, 0, 0}, {0.05f, 0.05f, 0.05f}, DENIM);
        tube({0, 0, 0}, {0, -0.075f, 0}, 0.053f, 0.055f, DENIM_D);              // rolled cuff
        ell({0, -0.075f, 0}, {0.054f, 0.02f, 0.054f}, DENIM_D, 8, 4);
        tube({0, -0.07f, 0}, {0, -0.27f, 0}, 0.045f, 0.034f, SKIN);             // forearm
        ell({0, -0.327f, 0.004f}, {0.038f, 0.062f, 0.027f}, SKIN);              // hand
        ell({0.0f, -0.30f, 0.026f}, {0.012f, 0.03f, 0.012f}, SKIN, 6, 4);       // thumb
        pop();
    }

    static float surfZ(V3 c, V3 r, float x, float y) {                         // front z of an ellipsoid at (x,y)
        const float q = 1.0f - ((x - c.x) / r.x) * ((x - c.x) / r.x) - ((y - c.y) / r.y) * ((y - c.y) / r.y);
        return q > 0 ? c.z + r.z * std::sqrt(q) : -1e9f;
    }
    static float faceZ(float x, float y) {
        return std::max(surfZ({0, 0.01f, 0}, {0.088f, 0.106f, 0.10f}, x, y),
                        surfZ({0, -0.045f, 0.015f}, {0.078f, 0.07f, 0.082f}, x, y));
    }

    void head() {
        ell({0, 0.01f, 0}, {0.088f, 0.106f, 0.10f}, SKIN, 12, 9);              // cranium
        ell({0, -0.045f, 0.015f}, {0.078f, 0.07f, 0.082f}, SKIN, 12, 8);       // lower face
        ell({0, -0.082f, 0.045f}, {0.04f, 0.03f, 0.034f}, SKIN, 8, 5);         // chin
        for (int s = -1; s <= 1; s += 2) {
            const float ex = s * 0.037f;
            ell({s * 0.092f, -0.005f, -0.005f}, {0.013f, 0.03f, 0.02f}, SKIN, 6, 5);        // ear
            ell({ex, -0.013f, faceZ(ex, -0.013f) - 0.006f}, {0.019f, 0.008f, 0.012f}, SKIN_SHADOW, 8, 4);  // tired shadow
            ell({ex, 0.01f, faceZ(ex, 0.01f) - 0.003f}, {0.0125f, 0.0075f, 0.009f}, EYEWHITE, 8, 5);      // eye
            ell({ex, 0.01f, faceZ(ex, 0.01f) + 0.001f}, {0.0075f, 0.0075f, 0.0055f}, EYE, 8, 5);        // iris
            push();                                                                                       // brow
            mv({ex, 0.036f, faceZ(ex, 0.036f) + 0.002f});
            rz(-s * 6.0f);
            ell({0, 0, 0}, {0.021f, 0.0048f, 0.007f}, HAIR, 6, 4);
            pop();
            ell({s * 0.085f, -0.01f, 0.03f}, {0.012f, 0.04f, 0.022f}, HAIR, 6, 4);          // sideburn
        }
        ell({0, -0.012f, faceZ(0, -0.012f) - 0.002f}, {0.012f, 0.022f, 0.014f}, SKIN, 6, 5);   // nose bridge
        ell({0, -0.034f, faceZ(0, -0.034f) + 0.001f}, {0.015f, 0.011f, 0.012f}, SKIN, 6, 4);      // nose tip
        for (int i = -4; i <= 4; i++) {                                                       // small smile
            const float x = i * 0.0072f, k = x / 0.029f;
            const float y = -0.066f + 0.013f * k * k;
            ell({x, y, faceZ(x, y) + 0.0005f}, {0.0042f, 0.0034f, 0.003f}, MOUTH, 4, 3);
        }
        ell({0, -0.074f, faceZ(0, -0.074f) - 0.002f}, {0.016f, 0.005f, 0.006f}, LIP, 6, 3);   // lower lip

        // messy short hair
        ell({0, 0.045f, -0.012f}, {0.094f, 0.096f, 0.108f}, HAIR, 12, 8);
        ell({0, -0.015f, -0.07f}, {0.07f, 0.065f, 0.045f}, HAIR, 8, 6);
        const float tf[6][3] = {{-0.065f, 0.088f, 0.05f}, {-0.03f, 0.1f, 0.068f}, {0.01f, 0.104f, 0.066f},
                                {0.045f, 0.098f, 0.06f}, {0.075f, 0.082f, 0.04f}, {0.0f, 0.13f, 0.0f}};
        for (const auto& t : tf) ell({t[0], t[1], t[2]}, {0.03f, 0.022f, 0.03f}, HAIR, 6, 4);
    }

    static constexpr Col SKIN{196, 150, 120}, SKIN_SHADOW{172, 126, 104}, STUBBLE{178, 134, 110};
    static constexpr Col HAIR{58, 40, 30}, EYE{35, 25, 20}, EYEWHITE{235, 228, 220};
    static constexpr Col MOUTH{125, 62, 58}, LIP{170, 105, 95};
    static constexpr Col DENIM{88, 118, 150}, DENIM_D{68, 96, 126}, TEE{176, 156, 130};
    static constexpr Col TROUSER{116, 106, 76}, TROUSER_D{104, 95, 68};
    static constexpr Col BELT{48, 36, 28}, SHOE{58, 44, 34}, SOLE{30, 24, 20};

    Xf cur_;
    std::vector<Xf> stack_;
    std::vector<Tri> tris_;
    Light L_;
    float speed_ = 0, phase_ = 0, time_ = 0;

public:
    void setPose(float speed, float phase) { speed_ = speed; phase_ = phase; }   // for tests
};

}  // namespace pj