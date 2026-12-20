// The truck: loads james_truck.glb, drives it over the terrain, and animates its doors, wheels and steering wheel.
#pragma once
#include <raylib.h>
#include <raymath.h>
#include <rlgl.h>
#include "cgltf.h"          // bundled with raylib (src/external); implementation is already inside libraylib

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "world.hpp"

// ---------------------------------------------------------------------------------------------
// About the asset. james_truck.glb is a Sketchfab export ("Rusty Abandoned Truck with Interior", CC-BY-4.0)
// made of 16 rigid meshes: body, hood, interior, two doors (QAPI), four wheels (TEKER), steering wheel (ROL)...
// It is Y-up, nose toward +Z, and the driver sits on the +X side (left-hand drive). The file is ~30 units long.
//
// raylib bakes each node's transform into the vertices when it loads a GLB (see character.hpp for the same
// problem with James), so every part arrives in one shared space with its own pivot lost. The pivots are
// read back from the glTF with cgltf: hinge = node origin for doors, axle = mesh centre for wheels.
//
// Parts are recognised by node name (teker = wheel, qapi = door, rol = steering wheel, as named by the
// original author), so re-exporting the model with the same part names keeps everything working.
//
// All geometry is kept in "model units" and converted to truck-local metres (origin on the ground midway
// between the axles, +Z forward, +X to the driver's left) by toLocal().
// ---------------------------------------------------------------------------------------------
class Truck {
public:
    // 0.19 m per model unit: a ~5.7 m pickup on 0.87 m tyres whose cab fits a 1.8 m tall driver.
    static constexpr float kScale = 0.19f;

    struct Controls {
        float throttle = 0.0f;      // -1 (reverse / brake) .. +1 (accelerate)
        float steer = 0.0f;         // -1 (right) .. +1 (left)
        bool handbrake = false;
    };

    // Where the driver's body goes, in truck-local metres.
    struct DriverRig {
        Vector3 hip;                // pelvis
        Vector3 footL, footR;       // ankles
        Vector3 handL, handR;       // grips on the steering wheel rim (they turn with the wheel)
    };

    Truck() = default;
    ~Truck() { unload(); }
    Truck(const Truck&) = delete;
    Truck& operator=(const Truck&) = delete;

    bool load(const std::string& path) {
        unload();
        if (!FileExists(path.c_str())) {
            TraceLog(LOG_ERROR, "TRUCK: model file does not exist: %s", path.c_str());
            return false;
        }
        model_ = LoadModel(path.c_str());
        if (model_.meshCount <= 0 || model_.meshes == nullptr) {
            TraceLog(LOG_ERROR, "TRUCK: raylib could not load a mesh from %s", path.c_str());
            model_ = Model{};
            return false;
        }
        loaded_ = true;
        TraceLog(LOG_INFO, "TRUCK: loaded %s (%d meshes, %d materials)", path.c_str(), model_.meshCount, model_.materialCount);

        trimTextures();
        if (!findParts(path)) {
            unload();
            return false;
        }
        TraceLog(LOG_INFO, "TRUCK: %zu wheels, %zu doors, wheelbase %.2f m, track %.2f m, tyre radius %.2f m, driver on the %s",
                 wheels_.size(), doors_.size(), wheelBase_, track_, wheelRadius_, driverSide_ > 0 ? "left" : "right");
        return true;
    }

    bool loaded() const { return loaded_; }

    // Free GPU resources. Must be called BEFORE CloseWindow().
    void release() { unload(); }

    // Park the truck on the terrain at (x, z) facing yaw. Snaps to the ground instead of settling.
    void place(float x, float z, float yaw) {
        if (!loaded_) return;
        pos_ = {x, 0.0f, z};
        yaw_ = yaw;
        speed_ = steer_ = steerWheelAngle_ = wheelSpin_ = 0.0f;
        bump_ = {0, 0}; spin_ = 0.0f;
        for (Door& d : doors_) d.angle = d.target = 0.0f;
        Ground g = sampleGround();
        pos_.y = g.mean;
        pitch_ = std::atan2(g.front - g.rear, wheelBase_);
        roll_ = std::atan2(g.left - g.right, track_);
    }

    // ---- simulation -------------------------------------------------------------------------------------
    void update(float dt, const Controls& c) {
        if (!loaded_ || dt <= 0.0f) return;

        // Drive. Slope is read from the terrain under the axles so the truck slows climbing and gathers speed descending.
        const Ground g = sampleGround();
        const float sinSlope = std::clamp((g.front - g.rear) / wheelBase_, -0.8f, 0.8f);

        const float h01 = health_ / 100.0f;
        const float power = health_ <= 0.0f ? 0.0f : 0.40f + 0.60f * h01;          // a battered engine pulls less
        const float topSpeed = kTopSpeed * (0.55f + 0.45f * h01);
        float a = 0.0f;
        if (c.throttle > 0.0f)
            a = (speed_ >= -0.3f) ? kEngine * power * c.throttle * (1.0f - std::clamp(speed_ / topSpeed, 0.0f, 1.0f)) : kBrake;
        else if (c.throttle < 0.0f)
            a = (speed_ <= 0.3f) ? kReverse * power * c.throttle * (1.0f - std::clamp(-speed_ / kTopReverse, 0.0f, 1.0f)) : -kBrake;
        a -= 9.81f * sinSlope;
        speed_ += a * dt;

        // Resistances can only slow the truck, never push it through zero.
        float resist = (c.throttle == 0.0f ? 2.2f : 0.5f) + 0.0012f * speed_ * speed_;
        if (c.handbrake) resist += 14.0f;
        const float decel = resist * dt;
        speed_ = (std::fabs(speed_) <= decel) ? 0.0f : speed_ - (speed_ > 0.0f ? decel : -decel);

        // Steering: less lock at speed, slower to turn in than to straighten out.
        const float maxSteer = Lerp(0.62f, 0.16f, std::clamp(std::fabs(speed_) / 22.0f, 0.0f, 1.0f));
        const float target = c.steer * maxSteer;
        const float rate = (std::fabs(target) > std::fabs(steer_) ? 2.6f : 4.0f) * dt;
        steer_ += std::clamp(target - steer_, -rate, rate);
        steerWheelAngle_ = steer_ * kSteeringWheelRatio;

        // Bicycle model, with a grip limit so the truck understeers instead of spinning at speed.
        float yawRate = speed_ * std::tan(steer_) / wheelBase_;
        const float maxYawRate = kLateralGrip / std::max(std::fabs(speed_), 1.0f);
        yawRate = std::clamp(yawRate, -maxYawRate, maxYawRate);
        yawRate += pull_ * (1.0f - h01) * std::clamp(speed_ / 15.0f, -1.0f, 1.0f);     // bent steering drags to one side
        yaw_ = wrapAngle(yaw_ + (yawRate + spin_) * dt);

        pos_.x += (std::sin(yaw_) * speed_ + bump_.x) * dt;
        pos_.z += (std::cos(yaw_) * speed_ + bump_.y) * dt;
        // after a hit the truck slides sideways for a moment and spins, then the tyres grip again
        const float grip = std::exp(-2.8f * dt);
        bump_.x *= grip; bump_.y *= grip;
        spin_ *= std::exp(-3.5f * dt);
        if (Vector2LengthSqr(bump_) < 0.0004f) bump_ = {0, 0};
        if (std::fabs(spin_) < 0.002f) spin_ = 0.0f;

        wheelSpin_ = std::fmod(wheelSpin_ + speed_ * dt / wheelRadius_, 2.0f * PI);

        // Ride the terrain: height, pitch and roll from the four tyre contacts, smoothed so bumps don't jitter.
        const Ground now = sampleGround();
        const float k = 1.0f - std::exp(-12.0f * dt);
        pos_.y += (now.mean - pos_.y) * k;
        pitch_ += (std::atan2(now.front - now.rear, wheelBase_) - pitch_) * k;
        roll_ += (std::atan2(now.left - now.right, track_) - roll_) * k;

        for (Door& d : doors_) {
            const float step = kDoorSpeed * dt;
            d.angle += std::clamp(d.target - d.angle, -step, step);
        }
    }

    // ---- state ------------------------------------------------------------------------------------------
    Vector3 position() const { return pos_; }
    float yaw() const { return yaw_; }
    float speed() const { return speed_; }
    float steerAngle() const { return steer_; }
    Vector3 centreWorld(float height = 1.2f) const { return {pos_.x, pos_.y + height, pos_.z}; }

    void setDriverDoorOpen(bool open) { if (Door* d = driverDoor()) d->target = open ? kDoorOpenAngle : 0.0f; }
    bool driverDoorOpen() const { const Door* d = driverDoor(); return d != nullptr && d->target > 0.0f; }

    // ---- frames: truck-local metres <-> world -----------------------------------------------------------
    Matrix bodyMatrix() const {
        const Matrix rot = MatrixMultiply(MatrixMultiply(MatrixRotateZ(roll_), MatrixRotateX(-pitch_)), MatrixRotateY(yaw_));
        return MatrixMultiply(rot, MatrixTranslate(pos_.x, pos_.y, pos_.z));
    }
    Vector3 localToWorld(Vector3 p) const { return Vector3Transform(p, bodyMatrix()); }
    Vector3 worldToLocal(Vector3 w) const { return Vector3Transform(w, MatrixInvert(bodyMatrix())); }

    // ---- getting in and out -----------------------------------------------------------------------------
    // Ground-level spot beside the driver's door; also where James lands when he gets out.
    Vector3 doorStand() const { return toLocal({driverSide_ * (hingeX() + 3.5f), origin_.y, kSeatHipZ}); }
    // In the doorway, stepped up onto the sill.
    Vector3 doorSill() const {
        Vector3 p = toLocal({driverSide_ * 6.4f, origin_.y, kSeatHipZ});
        p.y = 0.30f;
        return p;
    }
    float driverSide() const { return driverSide_; }       // +1: driver sits on truck-local +X

    bool nearDriverDoor(Vector3 worldPos, float radius) const {
        if (!loaded_) return false;
        const Vector3 l = worldToLocal(worldPos);
        const Vector3 s = doorStand();
        return std::hypot(l.x - s.x, l.z - s.z) <= radius;
    }

    DriverRig driverRig() const {
        DriverRig r{};
        const float sx = steerPivot_.x;                    // the driver sits behind the steering wheel
        r.hip   = toLocal({sx, kSeatHipY, kSeatHipZ});
        r.footL = toLocal({sx + kFootHalfGap, kFootY, kFootZ});     // James' left is truck +X
        r.footR = toLocal({sx - kFootHalfGap, kFootY, kFootZ});

        // Hands at ten and two on the rim. 'up' and 'right' span the wheel's disc as the driver sees it.
        const Vector3 n = steerAxis_;                      // disc normal, pointing at the driver
        const Vector3 up = Vector3Normalize(Vector3Subtract({0.0f, 1.0f, 0.0f}, Vector3Scale(n, n.y)));
        const Vector3 right = Vector3Normalize(Vector3CrossProduct(up, n));
        const float a = 60.0f * DEG2RAD;
        const Matrix turn = MatrixRotate(n, steerWheelAngle_);
        auto grip = [&](float side) {
            Vector3 d = Vector3Add(Vector3Scale(right, side * std::sin(a)), Vector3Scale(up, std::cos(a)));
            d = Vector3Transform(d, turn);
            return toLocal(Vector3Add(steerPivot_, Vector3Scale(d, kGripRadius)));
        };
        r.handR = grip(+1.0f);
        r.handL = grip(-1.0f);
        return r;
    }

    // Keep a walker (circle of `radius` metres) out of the truck. Works in the horizontal plane only.
    void pushOut(float& x, float& z, float radius) const {
        if (!loaded_) return;
        const float c = std::cos(yaw_), s = std::sin(yaw_);
        const float dx = x - pos_.x, dz = z - pos_.z;
        const float lx = dx * c - dz * s;                  // truck-local X axis is (cos, -sin) in world XZ
        const float lz = dx * s + dz * c;                  // truck-local Z axis is (sin,  cos)
        const float x0 = bodyMinL_.x - radius, x1 = bodyMaxL_.x + radius;
        const float z0 = bodyMinL_.z - radius, z1 = bodyMaxL_.z + radius;
        if (lx <= x0 || lx >= x1 || lz <= z0 || lz >= z1) return;
        const float pl = lx - x0, pr = x1 - lx, pb = lz - z0, pf = z1 - lz;
        const float m = std::min(std::min(pl, pr), std::min(pb, pf));
        float nx = lx, nz = lz;
        if (m == pl) nx = x0; else if (m == pr) nx = x1; else if (m == pb) nz = z0; else nz = z1;
        x = pos_.x + nx * c + nz * s;
        z = pos_.z - nx * s + nz * c;
    }

    // Keep the truck out of obstacles. Three circles along the body are pushed out by resolve(x, z, radius), which moves a
    // circle out of whatever it overlaps and returns true if it did. Each push becomes a collision: the truck bounces off
    // along the surface normal (less speed if it hit gently), gets spun if the hit was off-centre, loses health by how
    // hard it hit, and the body is dented where it touched.
    template <class F>
    void collide(F&& resolve) {
        if (!loaded_) return;
        const float c = std::cos(yaw_), s = std::sin(yaw_);
        const float cxl = 0.5f * (bodyMinL_.x + bodyMaxL_.x), r = 0.45f * (bodyMaxL_.x - bodyMinL_.x);
        const float zl[3] = {bodyMinL_.z + r, 0.5f * (bodyMinL_.z + bodyMaxL_.z), bodyMaxL_.z - r};
        for (float lz : zl) {
            const float cx = pos_.x + cxl * c + lz * s, cz = pos_.z - cxl * s + lz * c;
            float px = cx, pz = cz;
            if (!resolve(px, pz, r)) continue;
            const float dx = px - cx, dz = pz - cz, depth = std::sqrt(dx * dx + dz * dz);
            if (depth < 1e-5f) continue;
            const Vector2 n{dx / depth, dz / depth};                       // from the obstacle toward the truck
            const Vector2 arm{cx - pos_.x, cz - pos_.z};                   // from the truck's centre to the circle
            pos_.x += dx; pos_.z += dz;
            const float hitSpeed = impact(n, arm);
            if (hitSpeed > 1.5f) {
                // where it touched, in truck-local metres, and which way the surface pushed
                const float wx = (cx - n.x * r) - pos_.x, wz = (cz - n.y * r) - pos_.z;
                const Vector3 at{wx * c - wz * s, 0.9f, wx * s + wz * c};
                const Vector3 nl{n.x * c - n.y * s, 0.0f, n.x * s + n.y * c};
                dent(at, nl, std::min(0.75f, 0.075f * (hitSpeed - 1.0f)));
            }
        }
    }

    // ---- damage -----------------------------------------------------------------------------------------
    float health() const { return health_; }                      // 100 = fine, 0 = wrecked
    bool wrecked() const { return health_ <= 0.0f; }
    // The hardest hit since the last call (m/s into the obstacle), for camera shake and, later, crash sounds.
    float takeImpact() { const float v = impactMax_; impactMax_ = 0.0f; return v; }
    // Where smoke comes out: the front of the bonnet.
    Vector3 smokeSource() const { return localToWorld({0.0f, 1.25f, bodyMaxL_.z - 0.9f}); }
    // Fix the body, put the health back and straighten the steering.
    void repair() {
        health_ = 100.0f;
        bump_ = {0, 0};
        spin_ = 0.0f;
        for (std::size_t i = 0; i < orig_.size(); ++i) {
            if (orig_[i].empty()) continue;
            Mesh& m = model_.meshes[i];
            std::memcpy(m.vertices, orig_[i].data(), orig_[i].size() * sizeof(float));
            UpdateMeshBuffer(m, 0, m.vertices, (int)(orig_[i].size() * sizeof(float)), 0);
        }
    }

    // ---- drawing ----------------------------------------------------------------------------------------
    // tint multiplies the model's texture: use it to match the day/night colour of the world (the model is unlit).
    // depth: when given, draws every part with that material instead (used to render into the shadow map).
    void draw(Color tint, const Material* depth = nullptr) const {
        if (!loaded_) return;
        const Matrix toWorld = MatrixMultiply(
            MatrixMultiply(MatrixTranslate(-origin_.x, -origin_.y, -origin_.z), MatrixScale(kScale, kScale, kScale)),
            bodyMatrix());

        // The model has mirrored parts (the passenger door, the left-hand wheels) whose triangles wind the other
        // way, and glTF marks the material double-sided; raylib ignores both, so draw without back-face culling.
        rlDisableBackfaceCulling();
        const float charred = 1.0f - 0.40f * (1.0f - health_ / 100.0f);       // soot and scorch as the truck takes a beating
        tint = Color{(unsigned char)(tint.r * charred), (unsigned char)(tint.g * charred), (unsigned char)(tint.b * charred), tint.a};
        for (int i = 0; i < model_.meshCount; ++i) {
            Matrix part = MatrixIdentity();
            const Part& p = parts_[(size_t)i];
            if (p.kind == Kind::Wheel) {
                const Wheel& w = wheels_[(size_t)p.index];
                const Vector3 c = w.center;
                // spin about the axle (X), then steer about the vertical, both through the tyre's centre
                part = MatrixMultiply(MatrixMultiply(MatrixTranslate(-c.x, -c.y, -c.z), MatrixRotateX(wheelSpin_)),
                       MatrixMultiply(MatrixRotateY(w.front ? steer_ : 0.0f), MatrixTranslate(c.x, c.y, c.z)));
            } else if (p.kind == Kind::Door) {
                const Door& d = doors_[(size_t)p.index];
                // hinge on a vertical axis; the free edge swings outward
                part = MatrixMultiply(MatrixMultiply(MatrixTranslate(-d.hinge.x, -d.hinge.y, -d.hinge.z),
                                                     MatrixRotateY(-d.side * d.angle)),
                                      MatrixTranslate(d.hinge.x, d.hinge.y, d.hinge.z));
            } else if (p.kind == Kind::Steering) {
                const Vector3 c = steerPivot_;
                part = MatrixMultiply(MatrixMultiply(MatrixTranslate(-c.x, -c.y, -c.z), MatrixRotate(steerAxis_, steerWheelAngle_)),
                                      MatrixTranslate(c.x, c.y, c.z));
            }
            if (depth) { DrawMesh(model_.meshes[i], *depth, MatrixMultiply(part, toWorld)); continue; }
            // NOTE: Material only holds a pointer to its maps, so this edits the shared colour: put it back afterwards.
            Material& material = model_.materials[model_.meshMaterial[i]];
            const Color original = material.maps[MATERIAL_MAP_DIFFUSE].color;
            material.maps[MATERIAL_MAP_DIFFUSE].color = Color{
                (unsigned char)(((int)original.r * (int)tint.r) / 255),
                (unsigned char)(((int)original.g * (int)tint.g) / 255),
                (unsigned char)(((int)original.b * (int)tint.b) / 255),
                (unsigned char)(((int)original.a * (int)tint.a) / 255)};
            Material drawn = material;                  // same maps, but with the shadow-receiving shader
            if (receiver_) drawn.shader = *receiver_;
            DrawMesh(model_.meshes[i], drawn, MatrixMultiply(part, toWorld));
            material.maps[MATERIAL_MAP_DIFFUSE].color = original;
        }
        rlEnableBackfaceCulling();
    }

    // Shader that also receives shadows (owned by shadow::System); null keeps raylib's default.
    void setReceiver(const Shader* shader) { receiver_ = shader; }

private:
    const Shader* receiver_ = nullptr;
    // One collision with a surface whose outward normal is n (world xz), touching the truck at arm (from its centre).
    // Returns how fast the truck was driving into it (0 if it was already moving away).
    float impact(Vector2 n, Vector2 arm) {
        const Vector2 fwd{std::sin(yaw_), std::cos(yaw_)};
        Vector2 v{fwd.x * speed_ + bump_.x, fwd.y * speed_ + bump_.y};
        const float vn = v.x * n.x + v.y * n.y;
        if (vn >= -0.05f) return 0.0f;
        const float k2 = 3.4f;                                          // radius of gyration squared, m^2
        const float armCross = arm.x * n.y - arm.y * n.x;
        const float e = 0.38f * std::clamp(-vn / 4.0f, 0.15f, 1.0f);    // gentle touches barely bounce
        const float j = -(1.0f + e) * vn / (1.0f + armCross * armCross / k2);
        v.x += n.x * j; v.y += n.y * j;
        const Vector2 t{-n.y, n.x};                                     // scrape along the surface
        const float vt = v.x * t.x + v.y * t.y;
        const float f = std::min(0.30f * j, std::fabs(vt));
        v.x -= t.x * (vt > 0.0f ? f : -f); v.y -= t.y * (vt > 0.0f ? f : -f);
        spin_ = std::clamp(spin_ - j * armCross / k2, -3.0f, 3.0f);
        speed_ = v.x * fwd.x + v.y * fwd.y;                              // what lines up with the wheels stays as speed...
        bump_ = {v.x - fwd.x * speed_, v.y - fwd.y * speed_};            // ...the rest slides
        const float hit = -vn;
        if (hit > 2.0f) health_ = std::max(0.0f, health_ - 0.55f * (hit - 2.0f) * (hit - 2.0f));
        if (hit > 2.5f && pull_ == 0.0f) pull_ = (std::fmod(std::fabs(arm.x * 7.3f + arm.y * 3.1f), 1.0f) > 0.5f ? 1.0f : -1.0f) * 0.35f;
        impactMax_ = std::max(impactMax_, hit);
        return hit;
    }

    // Pushes the bodywork in around `at` (truck-local metres) against the surface normal n, crumpling it a little.
    void dent(Vector3 at, Vector3 n, float amount) {
        if (amount <= 0.0f) return;
        if (orig_.empty()) {
            orig_.resize((std::size_t)model_.meshCount);
            for (int i = 0; i < model_.meshCount; ++i) {
                const Mesh& m = model_.meshes[i];
                if (parts_[(std::size_t)i].kind == Kind::Wheel || parts_[(std::size_t)i].kind == Kind::Steering || m.vertices == nullptr) continue;
                orig_[(std::size_t)i].assign(m.vertices, m.vertices + 3 * m.vertexCount);
            }
        }
        const float reach = 1.6f, cap = 1.05f / kScale;
        for (int i = 0; i < model_.meshCount; ++i) {
            if (orig_[(std::size_t)i].empty()) continue;
            Mesh& m = model_.meshes[i];
            const std::vector<float>& o = orig_[(std::size_t)i];
            bool changed = false;
            for (int k = 0; k < m.vertexCount; ++k) {
                float* v = &m.vertices[3 * k];
                const Vector3 q = toLocal({v[0], v[1], v[2]});
                const float d = Vector3Distance(q, at);
                if (d >= reach) continue;
                float w = 1.0f - d / reach;
                w *= w;
                unsigned hsh = (unsigned)(k * 2654435761u) ^ (unsigned)(i * 40503u);
                hsh ^= hsh >> 15; hsh *= 2246822519u; hsh ^= hsh >> 13;
                const float jag = 0.6f + 0.8f * (float)(hsh & 1023) / 1023.0f;          // uneven, crumpled
                const float push = amount * w * jag / kScale;                              // in model units
                v[0] -= n.x * push; v[1] -= n.y * push; v[2] -= n.z * push;
                const float ox = v[0] - o[3 * (std::size_t)k], oy = v[1] - o[3 * (std::size_t)k + 1], oz = v[2] - o[3 * (std::size_t)k + 2];
                const float len = std::sqrt(ox * ox + oy * oy + oz * oz);
                if (len > cap) { const float f = cap / len; v[0] = o[3 * (std::size_t)k] + ox * f; v[1] = o[3 * (std::size_t)k + 1] + oy * f; v[2] = o[3 * (std::size_t)k + 2] + oz * f; }
                changed = true;
            }
            if (changed) UpdateMeshBuffer(m, 0, m.vertices, m.vertexCount * 3 * (int)sizeof(float), 0);
        }
    }

    enum class Kind { Body, Wheel, Door, Steering };
    struct Part { Kind kind = Kind::Body; int index = -1; };
    struct Wheel { Vector3 center; bool front; bool left; };                  // model units
    struct Door { Vector3 hinge; float side; float angle; float target; };    // model units; side = sign of local X
    struct Ground { float front, rear, left, right, mean; };

    // Tuning ---------------------------------------------------------------------------------------------
    static constexpr float kEngine = 6.5f;            // m/s^2 at standstill
    static constexpr float kBrake = 13.0f;
    static constexpr float kReverse = 4.5f;
    static constexpr float kTopSpeed = 26.0f;         // ~94 km/h
    static constexpr float kTopReverse = 7.0f;
    static constexpr float kLateralGrip = 11.0f;      // m/s^2
    static constexpr float kSteeringWheelRatio = 3.0f;
    static constexpr float kDoorOpenAngle = 70.0f * DEG2RAD;
    static constexpr float kDoorSpeed = 2.6f;         // rad/s

    // Seat geometry in model units, measured from the committed james_truck.glb: the bench seat's top is at
    // y ~ 5.4 and the cab floor at y ~ 3.5; the steering wheel is centred at x ~ 2.9. The pelvis sits ~0.1 m
    // above the cushion, and the feet rest on the floor ahead of the knees under the dash.
    static constexpr float kSeatHipY = 5.95f, kSeatHipZ = 3.7f;
    static constexpr float kFootY = 3.95f, kFootZ = 6.9f, kFootHalfGap = 0.85f;
    static constexpr float kGripRadius = 1.25f;       // hand position on the wheel, from its centre
    static constexpr int kMaterialMaps = 12;          // raylib MAX_MATERIAL_MAPS (not exported in raylib.h)

    static float wrapAngle(float a) {
        while (a > PI) a -= 2.0f * PI;
        while (a < -PI) a += 2.0f * PI;
        return a;
    }

    Vector3 toLocal(Vector3 u) const {
        return {(u.x - origin_.x) * kScale, (u.y - origin_.y) * kScale, (u.z - origin_.z) * kScale};
    }
    float hingeX() const { const Door* d = driverDoor(); return d != nullptr ? std::fabs(d->hinge.x) : 5.9f; }
    Door* driverDoor() {
        for (Door& d : doors_) if (d.side == driverSide_) return &d;
        return nullptr;
    }
    const Door* driverDoor() const {
        for (const Door& d : doors_) if (d.side == driverSide_) return &d;
        return nullptr;
    }

    // Ground under the four tyres at the truck's current position and heading: the paving where there is a road,
    // otherwise the terrain as drawn (see world::driveH).
    Ground sampleGround() const {
        const float c = std::cos(yaw_), s = std::sin(yaw_);
        float sum[4] = {0, 0, 0, 0};
        int cnt[4] = {0, 0, 0, 0};
        float total = 0.0f;
        for (const Wheel& w : wheels_) {
            const Vector3 l = toLocal(w.center);
            const float h = (float)world::driveH(pos_.x + l.x * c + l.z * s, pos_.z - l.x * s + l.z * c);
            sum[w.front ? 0 : 1] += h; ++cnt[w.front ? 0 : 1];
            sum[w.left ? 2 : 3] += h; ++cnt[w.left ? 2 : 3];
            total += h;
        }
        Ground g{};
        g.front = sum[0] / (float)std::max(1, cnt[0]);
        g.rear  = sum[1] / (float)std::max(1, cnt[1]);
        g.left  = sum[2] / (float)std::max(1, cnt[2]);
        g.right = sum[3] / (float)std::max(1, cnt[3]);
        g.mean  = total / (float)std::max<size_t>(1, wheels_.size());
        return g;
    }

    // raylib loads every PBR map the glTF mentions: here four 4096x4096 textures (albedo, metal/rough, normal and
    // occlusion, the middle two from one shared image). The default shader only reads albedo, so free the rest.
    // That saves ~140 MB of GPU memory. Albedo gets mipmaps so the rusty body doesn't shimmer at a distance.
    void trimTextures() {
        for (int m = 0; m < model_.materialCount; ++m) {
            Material& mat = model_.materials[m];
            for (int k = 0; k < kMaterialMaps; ++k) {
                Texture2D& t = mat.maps[k].texture;
                if (t.id == 0 || t.id == rlGetTextureIdDefault()) continue;
                if (k == MATERIAL_MAP_ALBEDO) {
                    GenTextureMipmaps(&t);
                    SetTextureFilter(t, TEXTURE_FILTER_TRILINEAR);
                    SetTextureFilter(t, TEXTURE_FILTER_ANISOTROPIC_8X);
                } else {
                    UnloadTexture(t);
                    t = Texture2D{};
                }
            }
        }
    }

    static std::string partName(const cgltf_node& node) {
        std::string name = node.name != nullptr ? node.name : "";
        // Sketchfab puts the author's name on a parent group and calls the mesh node "Object_N".
        if ((name.empty() || name.rfind("Object_", 0) == 0) && node.parent != nullptr && node.parent->name != nullptr)
            name = node.parent->name;
        for (char& ch : name) ch = (char)std::tolower((unsigned char)ch);
        return name;
    }

    bool findParts(const std::string& path) {
        cgltf_options options{};
        cgltf_data* data = nullptr;
        if (cgltf_parse_file(&options, path.c_str(), &data) != cgltf_result_success || data == nullptr) {
            TraceLog(LOG_ERROR, "TRUCK: could not parse glTF structure of %s", path.c_str());
            return false;
        }

        parts_.assign((size_t)model_.meshCount, Part{});
        Vector3 steerGltfPivot{0, 0, 0};
        bool haveSteer = false;
        int meshIndex = 0;     // raylib creates one mesh per triangle primitive, walking nodes in index order
        for (cgltf_size i = 0; i < data->nodes_count; ++i) {
            const cgltf_node& node = data->nodes[i];
            if (node.mesh == nullptr) continue;
            for (cgltf_size p = 0; p < node.mesh->primitives_count; ++p) {
                const cgltf_primitive& prim = node.mesh->primitives[p];
                if (prim.type != cgltf_primitive_type_triangles) continue;
                if (meshIndex >= model_.meshCount) break;

                const std::string name = partName(node);
                auto has = [&](const char* word) { return name.find(word) != std::string::npos; };
                float m[16];
                cgltf_node_transform_world(&node, m);                     // column-major
                const Vector3 origin{m[12], m[13], m[14]};
                const BoundingBox box = GetMeshBoundingBox(model_.meshes[meshIndex]);

                if (has("teker") || has("wheel") || has("tire") || has("tyre")) {
                    const Vector3 c = Vector3Scale(Vector3Add(box.min, box.max), 0.5f);
                    parts_[(size_t)meshIndex] = {Kind::Wheel, (int)wheels_.size()};
                    wheels_.push_back({c, false, c.x > 0.0f});
                    wheelRadius_ += 0.5f * (box.max.y - box.min.y);
                    wheelBottom_ = std::min(wheelBottom_, box.min.y);
                } else if ((has("qapi") || has("door")) && !has("baqaj") && !has("trunk") && !has("tail")) {
                    parts_[(size_t)meshIndex] = {Kind::Door, (int)doors_.size()};
                    doors_.push_back({origin, origin.x >= 0.0f ? 1.0f : -1.0f, 0.0f, 0.0f});
                } else if (name.rfind("rol", 0) == 0 || has("steer")) {
                    parts_[(size_t)meshIndex] = {Kind::Steering, 0};
                    steerGltfPivot = origin;
                    haveSteer = true;
                    // The disc's normal is its thinnest local axis, taken from the accessor bounds.
                    int thin = 1;
                    for (cgltf_size a = 0; a < prim.attributes_count; ++a) {
                        const cgltf_accessor* acc = prim.attributes[a].data;
                        if (prim.attributes[a].type != cgltf_attribute_type_position || acc == nullptr || !acc->has_min || !acc->has_max) continue;
                        float best = 1e30f;
                        for (int k = 0; k < 3; ++k) {
                            const float e = acc->max[k] - acc->min[k];
                            if (e < best) { best = e; thin = k; }
                        }
                    }
                    Vector3 axis{m[4 * thin], m[4 * thin + 1], m[4 * thin + 2]};
                    axis = Vector3Normalize(axis);
                    if (axis.z > 0.0f) axis = Vector3Negate(axis);            // face the driver
                    steerAxis_ = axis;
                }
                if (parts_[(size_t)meshIndex].kind != Kind::Door) {           // mirrors stick out; keep them out of the collision box
                    if (!haveBody_) { bodyMin_ = box.min; bodyMax_ = box.max; haveBody_ = true; }
                    bodyMin_ = Vector3Min(bodyMin_, box.min);
                    bodyMax_ = Vector3Max(bodyMax_, box.max);
                }
                ++meshIndex;
            }
        }
        cgltf_free(data);

        if (meshIndex != model_.meshCount) {
            TraceLog(LOG_ERROR, "TRUCK: glTF has %d triangle primitives but raylib loaded %d meshes", meshIndex, model_.meshCount);
            return false;
        }
        if (wheels_.size() != 4) { TraceLog(LOG_ERROR, "TRUCK: expected 4 wheels (nodes named *teker*/*wheel*), found %zu", wheels_.size()); return false; }
        if (!haveSteer) { TraceLog(LOG_ERROR, "TRUCK: no steering wheel (node named rol*/steer*) found"); return false; }
        steerPivot_ = steerGltfPivot;
        driverSide_ = steerPivot_.x >= 0.0f ? 1.0f : -1.0f;
        if (driverDoor() == nullptr) { TraceLog(LOG_ERROR, "TRUCK: no door on the driver's side (nodes named *qapi*/*door*)"); return false; }

        // Truck-local origin: on the ground (tyre bottoms), midway between the axles.
        float zMid = 0.0f;
        for (const Wheel& w : wheels_) zMid += w.center.z;
        zMid /= (float)wheels_.size();
        origin_ = {0.0f, wheelBottom_, zMid};
        wheelRadius_ = wheelRadius_ / (float)wheels_.size() * kScale;

        float fz = 0, rz = 0, lx = 0, rx = 0;
        int nf = 0, nr = 0, nl = 0, nrr = 0;
        for (Wheel& w : wheels_) {
            w.front = w.center.z > zMid;
            (w.front ? fz : rz) += w.center.z; ++(w.front ? nf : nr);
            (w.left ? lx : rx) += w.center.x;  ++(w.left ? nl : nrr);
        }
        if (nf == 0 || nr == 0 || nl == 0 || nrr == 0) { TraceLog(LOG_ERROR, "TRUCK: wheels are not arranged as two axles"); return false; }
        wheelBase_ = (fz / (float)nf - rz / (float)nr) * kScale;
        track_ = (lx / (float)nl - rx / (float)nrr) * kScale;

        bodyMinL_ = toLocal(bodyMin_);
        bodyMaxL_ = toLocal(bodyMax_);
        return true;
    }

    void unload() {
        if (loaded_) UnloadModel(model_);
        model_ = Model{};
        loaded_ = false;
        parts_.clear();
        wheels_.clear();
        doors_.clear();
        wheelRadius_ = 0.0f;
        wheelBottom_ = 1e30f;
        haveBody_ = false;
        pos_ = {};
        yaw_ = pitch_ = roll_ = speed_ = steer_ = steerWheelAngle_ = wheelSpin_ = 0.0f;
    }

    Model model_{};
    bool loaded_ = false;
    std::vector<Part> parts_;
    std::vector<Wheel> wheels_;
    std::vector<Door> doors_;
    Vector3 steerPivot_{0, 0, 0};
    Vector3 steerAxis_{0, 0.66f, -0.75f};
    Vector3 origin_{0, 0, 0};
    Vector3 bodyMin_{0, 0, 0}, bodyMax_{0, 0, 0};
    Vector3 bodyMinL_{0, 0, 0}, bodyMaxL_{0, 0, 0};
    // crash state
    Vector2 bump_{0, 0};                    // world m/s of sliding that isn't along the wheels
    float spin_ = 0.0f;                     // extra yaw rate from impacts, rad/s
    float health_ = 100.0f;
    float pull_ = 0.0f;                     // steering drag direction/strength once the front end is bent
    float impactMax_ = 0.0f;
    std::vector<std::vector<float>> orig_;  // undented vertices, saved at the first dent
    bool haveBody_ = false;
    float driverSide_ = 1.0f;
    float wheelBase_ = 3.0f, track_ = 2.0f, wheelRadius_ = 0.0f, wheelBottom_ = 1e30f;

    Vector3 pos_{};
    float yaw_ = 0.0f, pitch_ = 0.0f, roll_ = 0.0f;
    float speed_ = 0.0f, steer_ = 0.0f, steerWheelAngle_ = 0.0f, wheelSpin_ = 0.0f;
};