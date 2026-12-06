// Procedural James: a stylized low-poly man built from primitives, animated in code.
// No model files needed. Colours/outfit follow the reference: tired but determined,
// short messy dark hair, rumpled blue denim shirt over a beige tee, olive-khaki trousers,
// and a small smile. Costs ~35 primitives, trivial for integrated graphics.
#pragma once
#include <raylib.h>
#include <rlgl.h>

#include <algorithm>
#include <cmath>

class ProcJames {
public:
    void update(float dt, float speed) {
        speed_ = speed;
        if (speed > 0.1f) phase_ += dt * (6.0f + speed * 0.7f);   // ~9.5 rad/s at 5 m/s, ~12 at 9 m/s
        time_ += dt;
    }

    void draw(Vector3 pos, float yawRad) const {
        const float amp = std::clamp(speed_ / 3.0f, 0.0f, 1.0f);
        const float run = std::clamp((speed_ - 5.0f) / 4.0f, 0.0f, 1.0f);
        const float swing = (24.0f + 22.0f * run) * amp;          // degrees
        const float kneeMax = (30.0f + 35.0f * run) * amp;
        const float bob = std::fabs(std::cos(phase_)) * 0.035f * amp;
        const float lean = 3.0f + 7.0f * run * amp;
        const float breathe = std::sin(time_ * 1.8f) * 0.004f * (1.0f - amp);

        rlPushMatrix();
        rlTranslatef(pos.x, pos.y + bob, pos.z);
        rlRotatef(yawRad * RAD2DEG, 0, 1, 0);

        // legs (positive hip angle swings the foot backwards)
        auto leg = [&](float side, float ph) {
            const float hip = swing * std::sin(ph);
            const float knee = kneeMax * std::max(0.0f, -std::cos(ph));
            rlPushMatrix();
            rlTranslatef(side * 0.095f, 0.95f, 0);
            rlRotatef(hip, 1, 0, 0);
            DrawCube({0, -0.225f, 0}, 0.17f, 0.45f, 0.18f, TROUSER);
            rlTranslatef(0, -0.45f, 0);
            rlRotatef(knee, 1, 0, 0);
            DrawCube({0, -0.21f, 0}, 0.14f, 0.42f, 0.15f, TROUSER_D);
            DrawCube({0, -0.38f, 0.045f}, 0.14f, 0.09f, 0.27f, SHOE);
            rlPopMatrix();
            return hip;
        };
        const float hipR = leg(+1, phase_);
        const float hipL = leg(-1, phase_ + PI);

        // pelvis + belt
        DrawCube({0, 0.93f, 0}, 0.38f, 0.20f, 0.23f, TROUSER);
        DrawCube({0, 1.015f, 0}, 0.39f, 0.03f, 0.235f, BELT);

        // upper body, leaning from the hips
        rlPushMatrix();
        rlTranslatef(0, 0.93f, 0);
        rlRotatef(lean, 1, 0, 0);
        rlRotatef(-std::sin(phase_) * 4.0f * amp, 0, 1, 0);

        DrawCube({0, 0.27f, 0}, 0.42f, 0.60f, 0.25f, DENIM);              // denim shirt (untucked)
        DrawCube({0, 0.30f, 0.1275f}, 0.13f, 0.50f, 0.012f, TEE);          // open placket: beige tee
        DrawCube({-0.055f, 0.585f, 0.105f}, 0.075f, 0.04f, 0.05f, DENIM_D); // collar
        DrawCube({+0.055f, 0.585f, 0.105f}, 0.075f, 0.04f, 0.05f, DENIM_D);

        auto arm = [&](float side, float deg) {
            rlPushMatrix();
            rlTranslatef(side * 0.255f, 0.51f, 0);
            rlRotatef(deg, 1, 0, 0);
            DrawCube({0, -0.13f, 0}, 0.11f, 0.27f, 0.12f, DENIM);          // upper sleeve
            rlTranslatef(0, -0.27f, 0);
            rlRotatef(-(12.0f + 35.0f * amp), 1, 0, 0);                    // elbow
            DrawCube({0, -0.03f, 0}, 0.125f, 0.07f, 0.135f, DENIM_D);      // rolled cuff
            DrawCube({0, -0.16f, 0}, 0.095f, 0.20f, 0.10f, SKIN);          // forearm
            DrawSphereEx({0, -0.29f, 0}, 0.05f, 8, 8, SKIN);               // hand
            rlPopMatrix();
        };
        arm(+1, -hipR * 0.9f);    // arm swings opposite to the same-side leg
        arm(-1, -hipL * 0.9f);

        // neck + head
        rlTranslatef(0, 0.60f + breathe, 0);
        DrawCube({0, 0.03f, 0}, 0.09f, 0.08f, 0.09f, SKIN);
        rlTranslatef(0, 0.14f, 0);
        drawHead();
        rlPopMatrix();   // upper body

        rlPopMatrix();   // character
    }

private:
    static float faceZ(float x, float y) {                       // front surface of the head ellipsoid
        const float ax = 0.88f * 0.115f, ay = 1.08f * 0.115f, az = 0.95f * 0.115f;
        return az * std::sqrt(std::max(0.0f, 1.0f - (x / ax) * (x / ax) - (y / ay) * (y / ay)));
    }
    static void squashed(float x, float y, float z, float r, float sy, float sz, Color c) {
        rlPushMatrix();
        rlTranslatef(x, y, z);
        rlScalef(1.0f, sy, sz);
        DrawSphereEx({0, 0, 0}, r, 6, 6, c);
        rlPopMatrix();
    }

    void drawHead() const {
        rlPushMatrix();
        rlScalef(0.88f, 1.08f, 0.95f);
        DrawSphereEx({0, 0, 0}, 0.115f, 12, 12, SKIN);
        rlPopMatrix();

        // messy short hair: cap + fringe tufts + side/nape
        DrawSphereEx({0, 0.045f, -0.03f}, 0.122f, 10, 10, HAIR);
        const float tufts[5][3] = {{-0.07f, 0.095f, 0.06f}, {-0.03f, 0.108f, 0.075f}, {0.02f, 0.112f, 0.07f},
                                   {0.06f, 0.10f, 0.062f}, {0.085f, 0.07f, 0.03f}};
        for (const auto& t : tufts) DrawSphereEx({t[0], t[1], t[2]}, 0.03f, 6, 6, HAIR);
        for (float s : {-1.0f, 1.0f}) DrawSphereEx({s * 0.09f, 0.04f, -0.02f}, 0.035f, 6, 6, HAIR);
        DrawSphereEx({0, -0.02f, -0.08f}, 0.06f, 8, 8, HAIR);

        for (float s : {-1.0f, 1.0f}) {
            const float ex = s * 0.04f;
            DrawSphereEx({s * 0.10f, -0.005f, 0}, 0.02f, 6, 6, SKIN);                         // ear
            squashed(ex, -0.014f, faceZ(ex, -0.014f), 0.017f, 0.4f, 0.5f, SKIN_SHADOW);       // dark circle (tired)
            DrawSphereEx({ex, 0.012f, faceZ(ex, 0.012f) - 0.003f}, 0.014f, 6, 6, EYEWHITE);   // eye
            DrawSphereEx({ex, 0.012f, faceZ(ex, 0.012f) + 0.003f}, 0.0075f, 6, 6, EYE);       // pupil
            rlPushMatrix();                                                                   // brow
            rlTranslatef(ex, 0.043f, faceZ(ex, 0.043f) + 0.002f);
            rlRotatef(-s * 5.0f, 0, 0, 1);
            DrawCube({0, 0, 0}, 0.034f, 0.006f, 0.008f, HAIR);
            rlPopMatrix();
        }
        DrawSphereEx({0, -0.018f, faceZ(0, -0.018f) + 0.006f}, 0.016f, 6, 6, SKIN_SHADOW);    // nose

        // a small smile: corners slightly higher than the centre
        for (int i = -3; i <= 3; i++) {
            const float x = i * 0.0107f;
            const float y = -0.062f + 0.016f * (x / 0.032f) * (x / 0.032f);
            DrawSphereEx({x, y, faceZ(x, y) + 0.0005f}, 0.0045f, 4, 4, MOUTH);
        }
    }

    static constexpr Color SKIN{196, 150, 120, 255}, SKIN_SHADOW{160, 115, 95, 255};
    static constexpr Color HAIR{58, 40, 30, 255}, EYE{35, 25, 20, 255}, EYEWHITE{235, 228, 220, 255};
    static constexpr Color MOUTH{125, 62, 58, 255};
    static constexpr Color DENIM{88, 118, 150, 255}, DENIM_D{70, 98, 128, 255}, TEE{176, 156, 130, 255};
    static constexpr Color TROUSER{112, 102, 72, 255}, TROUSER_D{100, 91, 64, 255};
    static constexpr Color BELT{50, 38, 30, 255}, SHOE{58, 44, 34, 255};

    float speed_ = 0, phase_ = 0, time_ = 0;
};
