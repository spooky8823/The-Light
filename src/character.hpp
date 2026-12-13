// James: load and render the committed skinned GLB model with optional GLB animations.
#pragma once
#include <raylib.h>
#include <raymath.h>
#include "cgltf.h"          // bundled with raylib (src/external); implementation is already inside libraylib

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cctype>
#include <cstring>
#include <string>
#include <vector>
#include <initializer_list>
#include <string>


// ---------------------------------------------------------------------------------------------
// Armature fix. james.glb's root "Armature" node is rotX(90 deg) * scale(0.01) (centimetre
// FBX/Mixamo-style export). raylib 5.5 handles that inconsistently:
//   * it bakes the node transform into the mesh vertices  -> a 1.8 cm tall mesh lying on its back
//   * it keeps the bind pose in world metres (scale 0.01)  -> skeleton does not match the mesh
//   * it leaves animation poses in the Armature's own cm space -> skinning explodes (+-16000 m)
// The result is a model that is invisible in game. These helpers put mesh, bind pose and animation
// poses back in one consistent space (world metres, Y up). They only run when the problem is
// detected, so a model exported with applied transforms (Armature scale 1) is left untouched.
// ---------------------------------------------------------------------------------------------
inline void unbakeArmatureFromMesh(Mesh& m) {
    constexpr float S = 100.0f;                                // inverse of the 0.01 scale
    for (int i = 0; i < m.vertexCount; ++i) {
        float* v = &m.vertices[3 * i];
        const float x = v[0], y = v[1], z = v[2];
        v[0] = S * x; v[1] = S * z; v[2] = -S * y;             // inverse of rotX(90 deg)
        if (m.normals) {
            float* n = &m.normals[3 * i];
            const float nx = n[0], ny = n[1], nz = n[2];
            n[0] = nx; n[1] = nz; n[2] = -ny;
        }
    }
    const size_t bytes = (size_t)m.vertexCount * 3 * sizeof(float);
    if (m.animVertices) std::memcpy(m.animVertices, m.vertices, bytes);
    if (m.animNormals && m.normals) std::memcpy(m.animNormals, m.normals, bytes);
    UpdateMeshBuffer(m, 0, m.vertices, (int)bytes, 0);                  // positions
    if (m.normals) UpdateMeshBuffer(m, 2, m.normals, (int)bytes, 0);    // normals
}

// raylib 5.5 builds model.bindPose with MatrixDecompose(), which returns an IDENTITY rotation for most
// bones when the skeleton sits under a 0.01-scaled Armature node (59 of 69 bones here). The positions are
// right, the rotations are not, so the skinned arms/jaw/fingers twist. Rebuild the bind pose ourselves from
// the glTF node world transforms (same joint order as raylib's bones).
inline bool rebuildBindPoseFromGltf(const char* path, Model& model, bool unitScale,
                                    std::vector<bool>* hideInFirstPerson = nullptr) {
    cgltf_options options{};
    cgltf_data* data = nullptr;
    if (cgltf_parse_file(&options, path, &data) != cgltf_result_success || data == nullptr) return false;
    bool ok = data->skins_count > 0 && (int)data->skins[0].joints_count == model.boneCount && model.bindPose != nullptr;
    if (ok) {
        for (int i = 0; i < model.boneCount; ++i) {
            float m[16];
            cgltf_node_transform_world(data->skins[0].joints[i], m);     // column-major
            const float sx = std::sqrt(m[0]*m[0] + m[1]*m[1] + m[2]*m[2]);
            const float sy = std::sqrt(m[4]*m[4] + m[5]*m[5] + m[6]*m[6]);
            const float sz = std::sqrt(m[8]*m[8] + m[9]*m[9] + m[10]*m[10]);
            if (sx < 1e-9f || sy < 1e-9f || sz < 1e-9f) continue;
            float r[3][3];                                                // r[row][col]
            for (int row = 0; row < 3; ++row) { r[row][0] = m[row] / sx; r[row][1] = m[4 + row] / sy; r[row][2] = m[8 + row] / sz; }
            Quaternion q;
            const float tr = r[0][0] + r[1][1] + r[2][2];
            if (tr > 0.0f) {
                const float k = std::sqrt(tr + 1.0f) * 2.0f;
                q = {(r[2][1] - r[1][2]) / k, (r[0][2] - r[2][0]) / k, (r[1][0] - r[0][1]) / k, 0.25f * k};
            } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
                const float k = std::sqrt(1.0f + r[0][0] - r[1][1] - r[2][2]) * 2.0f;
                q = {0.25f * k, (r[0][1] + r[1][0]) / k, (r[0][2] + r[2][0]) / k, (r[2][1] - r[1][2]) / k};
            } else if (r[1][1] > r[2][2]) {
                const float k = std::sqrt(1.0f + r[1][1] - r[0][0] - r[2][2]) * 2.0f;
                q = {(r[0][1] + r[1][0]) / k, 0.25f * k, (r[1][2] + r[2][1]) / k, (r[0][2] - r[2][0]) / k};
            } else {
                const float k = std::sqrt(1.0f + r[2][2] - r[0][0] - r[1][1]) * 2.0f;
                q = {(r[0][2] + r[2][0]) / k, (r[1][2] + r[2][1]) / k, 0.25f * k, (r[1][0] - r[0][1]) / k};
            }
            Transform& t = model.bindPose[i];
            t.translation = {m[12], m[13], m[14]};
            t.rotation = QuaternionNormalize(q);
            t.scale = unitScale ? Vector3{1.0f, 1.0f, 1.0f} : Vector3{sx, sy, sz};
        }// James: load and render the committed skinned GLB model with optional GLB animations.
#pragma once
#include <raylib.h>
#include <raymath.h>
#include "cgltf.h"          // bundled with raylib (src/external); implementation is already inside libraylib

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cctype>
#include <cstring>
#include <string>
#include <vector>
#include <initializer_list>
#include <string>


// ---------------------------------------------------------------------------------------------
// Armature fix. james.glb's root "Armature" node is rotX(90 deg) * scale(0.01) (centimetre
// FBX/Mixamo-style export). raylib 5.5 handles that inconsistently:
//   * it bakes the node transform into the mesh vertices  -> a 1.8 cm tall mesh lying on its back
//   * it keeps the bind pose in world metres (scale 0.01)  -> skeleton does not match the mesh
//   * it leaves animation poses in the Armature's own cm space -> skinning explodes (+-16000 m)
// The result is a model that is invisible in game. These helpers put mesh, bind pose and animation
// poses back in one consistent space (world metres, Y up). They only run when the problem is
// detected, so a model exported with applied transforms (Armature scale 1) is left untouched.
// ---------------------------------------------------------------------------------------------
inline void unbakeArmatureFromMesh(Mesh& m) {
    constexpr float S = 100.0f;                                // inverse of the 0.01 scale
    for (int i = 0; i < m.vertexCount; ++i) {
        float* v = &m.vertices[3 * i];
        const float x = v[0], y = v[1], z = v[2];
        v[0] = S * x; v[1] = S * z; v[2] = -S * y;             // inverse of rotX(90 deg)
        if (m.normals) {
            float* n = &m.normals[3 * i];
            const float nx = n[0], ny = n[1], nz = n[2];
            n[0] = nx; n[1] = nz; n[2] = -ny;
        }
    }
    const size_t bytes = (size_t)m.vertexCount * 3 * sizeof(float);
    if (m.animVertices) std::memcpy(m.animVertices, m.vertices, bytes);
    if (m.animNormals && m.normals) std::memcpy(m.animNormals, m.normals, bytes);
    UpdateMeshBuffer(m, 0, m.vertices, (int)bytes, 0);                  // positions
    if (m.normals) UpdateMeshBuffer(m, 2, m.normals, (int)bytes, 0);    // normals
}

// raylib 5.5 builds model.bindPose with MatrixDecompose(), which returns an IDENTITY rotation for most
// bones when the skeleton sits under a 0.01-scaled Armature node (59 of 69 bones here). The positions are
// right, the rotations are not, so the skinned arms/jaw/fingers twist. Rebuild the bind pose ourselves from
// the glTF node world transforms (same joint order as raylib's bones).
inline bool rebuildBindPoseFromGltf(const char* path, Model& model, bool unitScale,
                                    std::vector<bool>* hideInFirstPerson = nullptr) {
    cgltf_options options{};
    cgltf_data* data = nullptr;
    if (cgltf_parse_file(&options, path, &data) != cgltf_result_success || data == nullptr) return false;
    bool ok = data->skins_count > 0 && (int)data->skins[0].joints_count == model.boneCount && model.bindPose != nullptr;
    if (ok) {
        for (int i = 0; i < model.boneCount; ++i) {
            float m[16];
            cgltf_node_transform_world(data->skins[0].joints[i], m);     // column-major
            const float sx = std::sqrt(m[0]*m[0] + m[1]*m[1] + m[2]*m[2]);
            const float sy = std::sqrt(m[4]*m[4] + m[5]*m[5] + m[6]*m[6]);
            const float sz = std::sqrt(m[8]*m[8] + m[9]*m[9] + m[10]*m[10]);
            if (sx < 1e-9f || sy < 1e-9f || sz < 1e-9f) continue;
            float r[3][3];                                                // r[row][col]
            for (int row = 0; row < 3; ++row) { r[row][0] = m[row] / sx; r[row][1] = m[4 + row] / sy; r[row][2] = m[8 + row] / sz; }
            Quaternion q;
            const float tr = r[0][0] + r[1][1] + r[2][2];
            if (tr > 0.0f) {
                const float k = std::sqrt(tr + 1.0f) * 2.0f;
                q = {(r[2][1] - r[1][2]) / k, (r[0][2] - r[2][0]) / k, (r[1][0] - r[0][1]) / k, 0.25f * k};
            } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
                const float k = std::sqrt(1.0f + r[0][0] - r[1][1] - r[2][2]) * 2.0f;
                q = {0.25f * k, (r[0][1] + r[1][0]) / k, (r[0][2] + r[2][0]) / k, (r[2][1] - r[1][2]) / k};
            } else if (r[1][1] > r[2][2]) {
                const float k = std::sqrt(1.0f + r[1][1] - r[0][0] - r[2][2]) * 2.0f;
                q = {(r[0][1] + r[1][0]) / k, 0.25f * k, (r[1][2] + r[2][1]) / k, (r[0][2] - r[2][0]) / k};
            } else {
                const float k = std::sqrt(1.0f + r[2][2] - r[0][0] - r[1][1]) * 2.0f;
                q = {(r[0][2] + r[2][0]) / k, (r[1][2] + r[2][1]) / k, 0.25f * k, (r[1][0] - r[0][1]) / k};
            }
            Transform& t = model.bindPose[i];
            t.translation = {m[12], m[13], m[14]};
            t.rotation = QuaternionNormalize(q);
            t.scale = unitScale ? Vector3{1.0f, 1.0f, 1.0f} : Vector3{sx, sy, sz};
        }
    }
    // Which primitives belong to the head (hair, eyes, brows, lashes, teeth, tongue, mouth)? They are hidden
    // in first person so the camera never sees the inside of James' own face. Match by material name.
    if (hideInFirstPerson != nullptr) {
        hideInFirstPerson->assign((size_t)model.meshCount, false);
        for (cgltf_size n = 0; n < data->nodes_count; ++n) {
            const cgltf_node& node = data->nodes[n];
            if (node.mesh == nullptr || node.skin == nullptr) continue;
            if ((int)node.mesh->primitives_count != model.meshCount) continue;
            for (cgltf_size i = 0; i < node.mesh->primitives_count; ++i) {
                const cgltf_material* mat = node.mesh->primitives[i].material;
                if (mat == nullptr || mat->name == nullptr) continue;
                std::string name = mat->name;
                for (char& ch : name) ch = (char)std::tolower((unsigned char)ch);
                for (const char* word : {"hair", "eye", "brow", "lash", "teeth", "tongue", "mouth"})
                    if (name.find(word) != std::string::npos) (*hideInFirstPerson)[i] = true;
            }
            break;
        }
    }

    cgltf_free(data);
    return ok;
}

class Character {
public:
    enum class Clip { Idle = 0, Walk, Run, Sprint, Count };

    Character() = default;
    ~Character() { unload(); }
    Character(const Character&) = delete;
    Character& operator=(const Character&) = delete;

    // The model is required. If animations.glb is absent, animations embedded in
    // james.glb are used. A model without animations is still drawn in its bind pose.
    bool load(const std::string& modelPath, const std::string& animationPath) {
        unload();

        if (!FileExists(modelPath.c_str())) {
            TraceLog(LOG_ERROR, "JAMES: model file does not exist: %s", modelPath.c_str());
            return false;
        }

        model_ = LoadModel(modelPath.c_str());
        if (model_.meshCount <= 0 || model_.meshes == nullptr) {
            TraceLog(LOG_ERROR, "JAMES: raylib could not load a mesh from %s", modelPath.c_str());
            model_ = Model{};
            return false;
        }
        loaded_ = true;
        TraceLog(LOG_INFO, "JAMES: loaded %s (%d meshes, %d materials, %d bones)",
                 modelPath.c_str(), model_.meshCount, model_.materialCount, model_.boneCount);

        BoundingBox bounds = GetModelBoundingBox(model_);
        bool armatureBaked = false;
        {
            const float extent = std::max({bounds.max.x - bounds.min.x,
                                           bounds.max.y - bounds.min.y,
                                           bounds.max.z - bounds.min.z});
            if (extent < 0.05f && model_.boneCount > 0) {      // a person that is < 5 cm across
                TraceLog(LOG_WARNING, "JAMES: mesh is only %.4f m across (baked cm Armature); fixing units", extent);
                for (int i = 0; i < model_.meshCount; ++i) unbakeArmatureFromMesh(model_.meshes[i]);
                bounds = GetModelBoundingBox(model_);
                armatureBaked = true;
            }
        }

        if (model_.bindPose != nullptr && model_.boneCount > 0) {
            if (!rebuildBindPoseFromGltf(modelPath.c_str(), model_, armatureBaked, &hideInFirstPerson_))
                TraceLog(LOG_WARNING, "JAMES: could not rebuild the bind pose from the glTF; skinning may look twisted");
        }

        const float height = bounds.max.y - bounds.min.y;
        if (height > 0.0001f) {
            scale_ = 1.8f / height;
        } else {
            scale_ = 1.0f;
            TraceLog(LOG_WARNING, "JAMES: model has a zero-height bounding box; using scale 1");
        }

        // The model origin is already at his feet / centre line, so only lift by the lowest point.
        // (The bind-pose box is T-pose wide and hands-forward, so centring on it would shift him sideways.)
        center_ = {0.0f, 0.0f, 0.0f};
        footOffset_ = -bounds.min.y * scale_;

        // Eye position (average of the two eye bones, bind pose, model metres) for the first-person camera.
        eyeBind_ = {0.0f, 0.93f * height, 0.08f};
        {
            Vector3 sum{0, 0, 0};
            int found = 0;
            for (int b = 0; b < model_.boneCount && model_.bindPose != nullptr; ++b) {
                const std::string name = model_.bones[b].name;
                if (name == "LeftEye" || name == "RightEye") {
                    sum = Vector3Add(sum, model_.bindPose[b].translation);
                    eyeBones_[found < 2 ? found : 1] = b;
                    ++found;
                }
            }
            if (found > 0) eyeBind_ = Vector3Scale(sum, 1.0f / (float)found);
            if (found < 2) eyeBones_[0] = eyeBones_[1] = -1;
        }

        const std::string& animationSource =
            FileExists(animationPath.c_str()) ? animationPath : modelPath;
        anims_ = LoadModelAnimations(animationSource.c_str(), &animCount_);

        if (armatureBaked && animCount_ > 0 && anims_ != nullptr) fixSkeletonUnits();

        if (animCount_ > 0 && anims_ != nullptr) {
            for (int i = 0; i < animCount_; ++i) {
                TraceLog(LOG_INFO, "JAMES: animation %d: %s (%d frames, %d bones)",
                         i, anims_[i].name, anims_[i].frameCount, anims_[i].boneCount);
                if (!IsModelAnimationValid(model_, anims_[i])) {
                    TraceLog(LOG_WARNING, "JAMES: animation %d is not compatible with this model", i);
                }
            }
        } else {
            animCount_ = 0;
            anims_ = nullptr;
            TraceLog(LOG_WARNING, "JAMES: no compatible animation data found; model will use its static pose");
        }

        clips_[(int)Clip::Idle] = find({"idle"});
        clips_[(int)Clip::Walk] = find({"walk"});
        clips_[(int)Clip::Run] = find({"run", "jog"});
        clips_[(int)Clip::Sprint] = find({"sprint", "fast run"});

        // James ships with Idle / Walk / Run only. Fall back down the chain so every state animates:
        // Sprint -> Run (played faster), Run -> Walk, Walk -> Idle.
        if (clips_[(int)Clip::Run] < 0)    clips_[(int)Clip::Run]    = clips_[(int)Clip::Walk];
        if (clips_[(int)Clip::Sprint] < 0) clips_[(int)Clip::Sprint] = clips_[(int)Clip::Run];

        // If the GLB has animations but none are named "idle", use its first
        // compatible clip as the idle fallback so the animation system still works.
        if (animCount_ > 0 && clips_[(int)Clip::Idle] < 0) {
            for (int i = 0; i < animCount_; ++i) {
                if (IsModelAnimationValid(model_, anims_[i])) {
                    clips_[(int)Clip::Idle] = i;
                    break;
                }
            }
        }
        resolveSeatBones();
        return true;
    }

    bool loaded() const { return loaded_; }

    // Eye position relative to his feet, in game metres (x is ~0; z is forward when facing +Z).
    // Follows the animated eye bones, so the camera moves with his head (bob, lean while running).
    Vector3 eyeLocal() const {
        Vector3 e = eyeBind_;
        if (eyeBones_[0] >= 0 && eyeBones_[1] >= 0 && currentAnimation_ >= 0 && anims_ != nullptr &&
            currentFrame_ >= 0 && currentFrame_ < anims_[currentAnimation_].frameCount &&
            anims_[currentAnimation_].boneCount == model_.boneCount) {
            const Transform* pose = anims_[currentAnimation_].framePoses[currentFrame_];
            e = Vector3Scale(Vector3Add(pose[eyeBones_[0]].translation, pose[eyeBones_[1]].translation), 0.5f);
        }
        return {e.x * scale_, e.y * scale_ + footOffset_, e.z * scale_};
    }

    // Free GPU resources explicitly. Must be called BEFORE CloseWindow() (the GL context is gone after it).
    void release() { unload(); }

    // ---- riding in a vehicle ------------------------------------------------------------------------------
    // While James is in or entering a vehicle he is positioned in the vehicle's own frame (truck-local metres), so
    // he tilts and bounces with it. The seated pose is built procedurally from his idle pose: pelvis on the seat,
    // feet on the floor and hands on the wheel, found with two-bone IK; it is blended with the normal animation
    // so getting in and out is continuous rather than a pop.
    struct SeatRig {
        Vector3 hip;                // pelvis
        Vector3 footL, footR;       // ankles
        Vector3 handL, handR;       // hand grips
    };

    // Character origin (his "position", between his feet when standing) in the vehicle frame when fully seated.
    Vector3 seatedOrigin(const SeatRig& rig) const {
        const Transform* idle = idlePose();
        Vector3 hip{0.0f, 0.53f / scale_, 0.0f};                        // fallback: roughly half his height
        if (idle != nullptr && seatBones_.hips >= 0) hip = idle[seatBones_.hips].translation;
        return Vector3Subtract(Vector3Subtract(rig.hip, Vector3Scale(hip, scale_)), Vector3{0.0f, footOffset_, 0.0f});
    }

    // blend: 0 = ordinary animation `requested`, 1 = fully seated. Call instead of update() while attached.
    void updateAttached(float dt, Clip requested, float blend, const SeatRig& rig) {
        if (!loaded_ || animCount_ <= 0 || anims_ == nullptr) return;

        int index = clips_[(int)requested];
        if (index < 0) index = clips_[(int)Clip::Idle];
        if (index < 0 || !IsModelAnimationValid(model_, anims_[index])) return;
        if (index != currentAnimation_) {
            currentAnimation_ = index;
            animationTime_ = 0.0f;
        }
        animationTime_ += dt;
        const int frameCount = std::max(1, anims_[currentAnimation_].frameCount);
        const int frame = (int)(animationTime_ * (1000.0f / 17.0f)) % frameCount;
        currentFrame_ = frame;

        const int n = model_.boneCount;
        const Transform* base = anims_[currentAnimation_].framePoses[frame];
        blend = std::clamp(blend, 0.0f, 1.0f);
        if ((int)blendPose_.size() != n) { blendPose_.assign((size_t)n, Transform{}); seatPose_.assign((size_t)n, Transform{}); }

        if (blend <= 0.0f || seatBones_.hips < 0) {
            for (int b = 0; b < n; ++b) blendPose_[(size_t)b] = base[b];
        } else {
            const Transform* idle = idlePose();
            for (int b = 0; b < n; ++b) seatPose_[(size_t)b] = idle[b];
            solveSeated(seatPose_.data(), rig);
            for (int b = 0; b < n; ++b) {
                Transform& o = blendPose_[(size_t)b];
                o.translation = Vector3Lerp(base[b].translation, seatPose_[(size_t)b].translation, blend);
                o.rotation = QuaternionSlerp(base[b].rotation, seatPose_[(size_t)b].rotation, blend);
                o.scale = base[b].scale;
            }
        }

        // Skin the model with this one hand-made frame.
        Transform* row = blendPose_.data();
        ModelAnimation pose{};
        pose.boneCount = n;
        pose.frameCount = 1;
        pose.bones = anims_[currentAnimation_].bones;
        pose.framePoses = &row;
        UpdateModelAnimation(model_, pose, 0);

        eyeAttached_ = eyeBind_;
        if (eyeBones_[0] >= 0 && eyeBones_[1] >= 0)
            eyeAttached_ = Vector3Scale(Vector3Add(blendPose_[(size_t)eyeBones_[0]].translation, blendPose_[(size_t)eyeBones_[1]].translation), 0.5f);
    }

    // Eye position in the vehicle frame for the pose from the last updateAttached().
    Vector3 attachedEyeLocal(Vector3 localPos, float localYaw) const {
        Vector3 e = Vector3Scale(eyeAttached_, scale_);
        e.y += footOffset_;
        return Vector3Add(localPos, Vector3RotateByAxisAngle(e, Vector3{0.0f, 1.0f, 0.0f}, localYaw));
    }

    // Draw with the origin at localPos (vehicle frame) turned localYaw about the vehicle's up axis; parent takes
    // vehicle-local metres to the world.
    void drawAttached(const Matrix& parent, Vector3 localPos, float localYaw, Color tint = WHITE, bool firstPerson = false) const {
        if (!loaded_) return;
        const Matrix local = MatrixMultiply(MatrixMultiply(MatrixScale(scale_, scale_, scale_), MatrixRotate({0.0f, 1.0f, 0.0f}, localYaw)),
                                            MatrixTranslate(localPos.x, localPos.y + footOffset_, localPos.z));
        drawMeshes(MatrixMultiply(model_.transform, MatrixMultiply(local, parent)), tint, firstPerson);
    }

    void update(float dt, Clip requested) {
        if (!loaded_ || animCount_ <= 0 || anims_ == nullptr) return;

        int index = clips_[(int)requested];
        if (index < 0) index = clips_[(int)Clip::Idle];
        if (index < 0 || !IsModelAnimationValid(model_, anims_[index])) return;

        if (index != currentAnimation_) {
            currentAnimation_ = index;
            animationTime_ = 0.0f;
        }
        // Sprint reuses the Run clip when there is no dedicated sprint clip, so play it faster.
        const bool sharedSprint = requested == Clip::Sprint && clips_[(int)Clip::Sprint] == clips_[(int)Clip::Run];
        animationTime_ += dt * (sharedSprint ? 1.45f : 1.0f);

        const int frameCount = std::max(1, anims_[currentAnimation_].frameCount);
        const int frame = (int)(animationTime_ * (1000.0f / 17.0f))   /* raylib samples glTF at 17 ms per frame */ % frameCount;
        UpdateModelAnimation(model_, anims_[currentAnimation_], frame);
        currentFrame_ = frame;
    }

    // tint multiplies the model's textures: use it to match the day/night colour of the world.
    // firstPerson hides the head parts (hair, eyes, teeth...) so you can see your own body and hands.
    void draw(Vector3 position, float yawRadians, Color tint = WHITE, bool firstPerson = false) const {
        if (!loaded_) return;

        // Rotate the horizontal center offset with James, keeping him over the
        // gameplay position even when the imported asset has an offset origin.
        const float c = std::cos(yawRadians);
        const float s = std::sin(yawRadians);
        const float offsetX = (center_.x * c + center_.z * s) * scale_;
        const float offsetZ = (-center_.x * s + center_.z * c) * scale_;
        const Vector3 modelOrigin{
            position.x - offsetX,
            position.y + footOffset_,
            position.z - offsetZ
        };
        // Same transform math as DrawModelEx, but per mesh so head parts can be skipped in first person.
        const Matrix matScale = MatrixScale(scale_, scale_, scale_);
        const Matrix matRotation = MatrixRotate({0, 1, 0}, yawRadians);
        const Matrix matTranslation = MatrixTranslate(modelOrigin.x, modelOrigin.y, modelOrigin.z);
        drawMeshes(MatrixMultiply(model_.transform, MatrixMultiply(MatrixMultiply(matScale, matRotation), matTranslation)), tint, firstPerson);
    }

private:
    void drawMeshes(const Matrix& transform, Color tint, bool firstPerson) const {
        for (int i = 0; i < model_.meshCount; ++i) {
            if (firstPerson && i < (int)hideInFirstPerson_.size() && hideInFirstPerson_[i]) continue;
            Material& material = model_.materials[model_.meshMaterial[i]];
            const Color original = material.maps[MATERIAL_MAP_DIFFUSE].color;
            material.maps[MATERIAL_MAP_DIFFUSE].color = Color{
                (unsigned char)(((int)original.r * (int)tint.r) / 255),
                (unsigned char)(((int)original.g * (int)tint.g) / 255),
                (unsigned char)(((int)original.b * (int)tint.b) / 255),
                (unsigned char)(((int)original.a * (int)tint.a) / 255)};
            DrawMesh(model_.meshes[i], material, transform);
            material.maps[MATERIAL_MAP_DIFFUSE].color = original;
        }
    }

    // Skeleton side of the Armature fix: bring bind pose + every animation frame into world metres with
    // unit scale, so skinning (animPose * inverse(bindPose)) becomes a pure rigid motion.
    void fixSkeletonUnits() {
        const Quaternion armatureRot = QuaternionFromAxisAngle({1, 0, 0}, 90.0f * DEG2RAD);
        for (int b = 0; b < model_.boneCount; ++b) model_.bindPose[b].scale = {1.0f, 1.0f, 1.0f};
        for (int a = 0; a < animCount_; ++a)
            for (int f = 0; f < anims_[a].frameCount; ++f)
                for (int b = 0; b < anims_[a].boneCount; ++b) {
                    Transform& t = anims_[a].framePoses[f][b];
                    t.translation = Vector3Scale(Vector3RotateByQuaternion(t.translation, armatureRot), 0.01f);
                    t.rotation = QuaternionMultiply(armatureRot, t.rotation);
                }
    }

    // ---- seated pose ---------------------------------------------------------------------------------------
    // Poses are global bone transforms (see BuildPoseFromParentJoints in raylib), so bending a joint means rotating
    // that bone and everything below it about the joint's position.
    const Transform* idlePose() const {
        const int idle = clips_[(int)Clip::Idle];
        if (idle >= 0 && anims_ != nullptr && anims_[idle].frameCount > 0) return anims_[idle].framePoses[0];
        return model_.bindPose;
    }

    int boneNamed(const char* name) const {
        for (int b = 0; b < model_.boneCount; ++b)
            if (std::strcmp(model_.bones[b].name, name) == 0) return b;
        return -1;
    }

    void resolveSeatBones() {
        seatBones_ = SeatBones{};
        if (model_.bones == nullptr || model_.boneCount <= 0) return;
        seatBones_.hips = boneNamed("Hips");
        seatBones_.upLeg[0] = boneNamed("LeftUpLeg");   seatBones_.leg[0] = boneNamed("LeftLeg");
        seatBones_.foot[0] = boneNamed("LeftFoot");     seatBones_.arm[0] = boneNamed("LeftArm");
        seatBones_.foreArm[0] = boneNamed("LeftForeArm"); seatBones_.hand[0] = boneNamed("LeftHand");
        seatBones_.upLeg[1] = boneNamed("RightUpLeg");  seatBones_.leg[1] = boneNamed("RightLeg");
        seatBones_.foot[1] = boneNamed("RightFoot");    seatBones_.arm[1] = boneNamed("RightArm");
        seatBones_.foreArm[1] = boneNamed("RightForeArm"); seatBones_.hand[1] = boneNamed("RightHand");
        const int all[] = {seatBones_.hips,
            seatBones_.upLeg[0], seatBones_.leg[0], seatBones_.foot[0], seatBones_.arm[0], seatBones_.foreArm[0], seatBones_.hand[0],
            seatBones_.upLeg[1], seatBones_.leg[1], seatBones_.foot[1], seatBones_.arm[1], seatBones_.foreArm[1], seatBones_.hand[1]};
        for (int b : all)
            if (b < 0) {
                TraceLog(LOG_WARNING, "JAMES: skeleton lacks the bones needed to sit (Hips/UpLeg/Leg/Foot/Arm/ForeArm/Hand); he will stay in his normal pose");
                seatBones_ = SeatBones{};
                return;
            }
    }

    bool isUnder(int bone, int root) const {
        for (int guard = 0, b = bone; b >= 0 && guard < model_.boneCount; ++guard, b = model_.bones[b].parent)
            if (b == root) return true;
        return false;
    }

    void rotateSubtree(Transform* pose, int root, Vector3 pivot, Quaternion q) const {
        for (int b = 0; b < model_.boneCount; ++b) {
            if (!isUnder(b, root)) continue;
            pose[b].translation = Vector3Add(pivot, Vector3RotateByQuaternion(Vector3Subtract(pose[b].translation, pivot), q));
            pose[b].rotation = QuaternionNormalize(QuaternionMultiply(q, pose[b].rotation));
        }
    }

    static Quaternion rotationBetween(Vector3 a, Vector3 b) {
        a = Vector3Normalize(a);
        b = Vector3Normalize(b);
        const float d = Vector3DotProduct(a, b);
        if (d > 0.99999f) return QuaternionIdentity();
        if (d < -0.99999f) {
            Vector3 axis = Vector3CrossProduct(a, Vector3{1.0f, 0.0f, 0.0f});
            if (Vector3Length(axis) < 1e-3f) axis = Vector3CrossProduct(a, Vector3{0.0f, 1.0f, 0.0f});
            return QuaternionFromAxisAngle(Vector3Normalize(axis), PI);
        }
        const Vector3 c = Vector3CrossProduct(a, b);
        return QuaternionNormalize(Quaternion{c.x, c.y, c.z, 1.0f + d});
    }

    // Two-bone IK: bend `upper`/`lower` so that the end bone's joint reaches `target`, with the middle joint pushed
    // toward `pole`. Out-of-reach targets are clamped to full extension. Returns the net rotation given to `lower`.
    Quaternion twoBoneIK(Transform* pose, int upper, int lower, int end, Vector3 target, Vector3 pole) const {
        const Vector3 H = pose[upper].translation, K = pose[lower].translation, A = pose[end].translation;
        const float l1 = Vector3Distance(H, K), l2 = Vector3Distance(K, A);
        Vector3 toTarget = Vector3Subtract(target, H);
        float d = Vector3Length(toTarget);
        if (d < 1e-5f || l1 < 1e-5f || l2 < 1e-5f) return QuaternionIdentity();
        const Vector3 dir = Vector3Scale(toTarget, 1.0f / d);
        d = std::clamp(d, std::fabs(l1 - l2) + 1e-3f, l1 + l2 - 1e-3f);

        // Law of cosines: the knee/elbow lies `a` along the line to the target and `h` off it, toward the pole.
        const float a = (l1 * l1 - l2 * l2 + d * d) / (2.0f * d);
        const float h = std::sqrt(std::max(0.0f, l1 * l1 - a * a));
        Vector3 side = Vector3Subtract(pole, Vector3Scale(dir, Vector3DotProduct(pole, dir)));
        if (Vector3Length(side) < 1e-4f) side = Vector3CrossProduct(dir, Vector3{1.0f, 0.0f, 0.0f});
        side = Vector3Normalize(side);
        const Vector3 K2 = Vector3Add(H, Vector3Add(Vector3Scale(dir, a), Vector3Scale(side, h)));
        const Vector3 reach = Vector3Add(H, Vector3Scale(dir, d));

        const Quaternion q1 = rotationBetween(Vector3Subtract(K, H), Vector3Subtract(K2, H));
        rotateSubtree(pose, upper, H, q1);
        const Quaternion q2 = rotationBetween(Vector3Subtract(pose[end].translation, K2), Vector3Subtract(reach, K2));
        rotateSubtree(pose, lower, K2, q2);
        return QuaternionMultiply(q2, q1);
    }

    // Turn the idle pose into the driving pose. rig is in vehicle metres; the IK works in model space.
    void solveSeated(Transform* pose, const SeatRig& rig) const {
        if (seatBones_.hips < 0) return;
        const Vector3 origin = seatedOrigin(rig);
        auto toModel = [&](Vector3 p) {
            return Vector3Scale(Vector3Subtract(Vector3Subtract(p, origin), Vector3{0.0f, footOffset_, 0.0f}), 1.0f / scale_);
        };
        const Vector3 feet[2] = {toModel(rig.footL), toModel(rig.footR)};
        const Vector3 hands[2] = {toModel(rig.handL), toModel(rig.handR)};
        for (int i = 0; i < 2; ++i) {
            const float side = i == 0 ? 1.0f : -1.0f;          // James' left is +X in model space
            // Legs: knees forward and slightly out; then put the foot back flat (the leg rotations tilted it).
            const Quaternion net = twoBoneIK(pose, seatBones_.upLeg[i], seatBones_.leg[i], seatBones_.foot[i], feet[i],
                                             Vector3{0.25f * side, 0.35f, 1.0f});
            rotateSubtree(pose, seatBones_.foot[i], pose[seatBones_.foot[i]].translation, QuaternionInvert(net));
            // Arms: elbows down and slightly out and back.
            twoBoneIK(pose, seatBones_.arm[i], seatBones_.foreArm[i], seatBones_.hand[i], hands[i],
                      Vector3{0.55f * side, -0.85f, -0.3f});
        }
    }

    int find(std::initializer_list<const char*> names) const {
        for (const char* needle : names) {
            for (int i = 0; i < animCount_; ++i) {
                if (!IsModelAnimationValid(model_, anims_[i])) continue;
                std::string name = anims_[i].name;
                std::transform(name.begin(), name.end(), name.begin(),
                    [](unsigned char ch) { return (char)std::tolower(ch); });
                if (name.find(needle) != std::string::npos) return i;
            }
        }
        return -1;
    }

    void unload() {
        if (anims_ != nullptr && animCount_ > 0) UnloadModelAnimations(anims_, animCount_);
        if (loaded_) UnloadModel(model_);
        anims_ = nullptr;
        animCount_ = 0;
        loaded_ = false;
        model_ = Model{};
        currentAnimation_ = -1;
        animationTime_ = 0.0f;
        scale_ = 1.0f;
        footOffset_ = 0.0f;
        center_ = {};
        for (int& clip : clips_) clip = -1;
        seatBones_ = SeatBones{};
        blendPose_.clear();
        seatPose_.clear();
    }

    Model model_{};
    ModelAnimation* anims_ = nullptr;
    int animCount_ = 0;
    int currentAnimation_ = -1;
    int clips_[(int)Clip::Count] = {-1, -1, -1, -1};
    float animationTime_ = 0.0f;
    float scale_ = 1.0f;
    float footOffset_ = 0.0f;
    Vector3 center_{};
    Vector3 eyeBind_{0.0f, 1.67f, 0.08f};
    int eyeBones_[2] = {-1, -1};
    int currentFrame_ = -1;
    std::vector<bool> hideInFirstPerson_;
    bool loaded_ = false;

    struct SeatBones {
        int hips = -1;
        int upLeg[2] = {-1, -1}, leg[2] = {-1, -1}, foot[2] = {-1, -1};         // [0] left, [1] right
        int arm[2] = {-1, -1}, foreArm[2] = {-1, -1}, hand[2] = {-1, -1};
    };
    SeatBones seatBones_;
    std::vector<Transform> blendPose_, seatPose_;      // scratch poses for updateAttached()
    Vector3 eyeAttached_{0.0f, 1.67f, 0.08f};          // model-space eye position of the last attached pose
};
    }
    // Which primitives belong to the head (hair, eyes, brows, lashes, teeth, tongue, mouth)? They are hidden
    // in first person so the camera never sees the inside of James' own face. Match by material name.
    if (hideInFirstPerson != nullptr) {
        hideInFirstPerson->assign((size_t)model.meshCount, false);
        for (cgltf_size n = 0; n < data->nodes_count; ++n) {
            const cgltf_node& node = data->nodes[n];
            if (node.mesh == nullptr || node.skin == nullptr) continue;
            if ((int)node.mesh->primitives_count != model.meshCount) continue;
            for (cgltf_size i = 0; i < node.mesh->primitives_count; ++i) {
                const cgltf_material* mat = node.mesh->primitives[i].material;
                if (mat == nullptr || mat->name == nullptr) continue;
                std::string name = mat->name;
                for (char& ch : name) ch = (char)std::tolower((unsigned char)ch);
                for (const char* word : {"hair", "eye", "brow", "lash", "teeth", "tongue", "mouth"})
                    if (name.find(word) != std::string::npos) (*hideInFirstPerson)[i] = true;
            }
            break;
        }
    }

    cgltf_free(data);
    return ok;
}

class Character {
public:
    enum class Clip { Idle = 0, Walk, Run, Sprint, Count };

    Character() = default;
    ~Character() { unload(); }
    Character(const Character&) = delete;
    Character& operator=(const Character&) = delete;

    // The model is required. If animations.glb is absent, animations embedded in
    // james.glb are used. A model without animations is still drawn in its bind pose.
    bool load(const std::string& modelPath, const std::string& animationPath) {
        unload();

        if (!FileExists(modelPath.c_str())) {
            TraceLog(LOG_ERROR, "JAMES: model file does not exist: %s", modelPath.c_str());
            return false;
        }

        model_ = LoadModel(modelPath.c_str());
        if (model_.meshCount <= 0 || model_.meshes == nullptr) {
            TraceLog(LOG_ERROR, "JAMES: raylib could not load a mesh from %s", modelPath.c_str());
            model_ = Model{};
            return false;
        }
        loaded_ = true;
        TraceLog(LOG_INFO, "JAMES: loaded %s (%d meshes, %d materials, %d bones)",
                 modelPath.c_str(), model_.meshCount, model_.materialCount, model_.boneCount);

        BoundingBox bounds = GetModelBoundingBox(model_);
        bool armatureBaked = false;
        {
            const float extent = std::max({bounds.max.x - bounds.min.x,
                                           bounds.max.y - bounds.min.y,
                                           bounds.max.z - bounds.min.z});
            if (extent < 0.05f && model_.boneCount > 0) {      // a person that is < 5 cm across
                TraceLog(LOG_WARNING, "JAMES: mesh is only %.4f m across (baked cm Armature); fixing units", extent);
                for (int i = 0; i < model_.meshCount; ++i) unbakeArmatureFromMesh(model_.meshes[i]);
                bounds = GetModelBoundingBox(model_);
                armatureBaked = true;
            }
        }

        if (model_.bindPose != nullptr && model_.boneCount > 0) {
            if (!rebuildBindPoseFromGltf(modelPath.c_str(), model_, armatureBaked, &hideInFirstPerson_))
                TraceLog(LOG_WARNING, "JAMES: could not rebuild the bind pose from the glTF; skinning may look twisted");
        }

        const float height = bounds.max.y - bounds.min.y;
        if (height > 0.0001f) {
            scale_ = 1.8f / height;
        } else {
            scale_ = 1.0f;
            TraceLog(LOG_WARNING, "JAMES: model has a zero-height bounding box; using scale 1");
        }

        // The model origin is already at his feet / centre line, so only lift by the lowest point.
        // (The bind-pose box is T-pose wide and hands-forward, so centring on it would shift him sideways.)
        center_ = {0.0f, 0.0f, 0.0f};
        footOffset_ = -bounds.min.y * scale_;

        // Eye position (average of the two eye bones, bind pose, model metres) for the first-person camera.
        eyeBind_ = {0.0f, 0.93f * height, 0.08f};
        {
            Vector3 sum{0, 0, 0};
            int found = 0;
            for (int b = 0; b < model_.boneCount && model_.bindPose != nullptr; ++b) {
                const std::string name = model_.bones[b].name;
                if (name == "LeftEye" || name == "RightEye") {
                    sum = Vector3Add(sum, model_.bindPose[b].translation);
                    eyeBones_[found < 2 ? found : 1] = b;
                    ++found;
                }
            }
            if (found > 0) eyeBind_ = Vector3Scale(sum, 1.0f / (float)found);
            if (found < 2) eyeBones_[0] = eyeBones_[1] = -1;
        }

        const std::string& animationSource =
            FileExists(animationPath.c_str()) ? animationPath : modelPath;
        anims_ = LoadModelAnimations(animationSource.c_str(), &animCount_);

        if (armatureBaked && animCount_ > 0 && anims_ != nullptr) fixSkeletonUnits();

        if (animCount_ > 0 && anims_ != nullptr) {
            for (int i = 0; i < animCount_; ++i) {
                TraceLog(LOG_INFO, "JAMES: animation %d: %s (%d frames, %d bones)",
                         i, anims_[i].name, anims_[i].frameCount, anims_[i].boneCount);
                if (!IsModelAnimationValid(model_, anims_[i])) {
                    TraceLog(LOG_WARNING, "JAMES: animation %d is not compatible with this model", i);
                }
            }
        } else {
            animCount_ = 0;
            anims_ = nullptr;
            TraceLog(LOG_WARNING, "JAMES: no compatible animation data found; model will use its static pose");
        }

        clips_[(int)Clip::Idle] = find({"idle"});
        clips_[(int)Clip::Walk] = find({"walk"});
        clips_[(int)Clip::Run] = find({"run", "jog"});
        clips_[(int)Clip::Sprint] = find({"sprint", "fast run"});

        // James ships with Idle / Walk / Run only. Fall back down the chain so every state animates:
        // Sprint -> Run (played faster), Run -> Walk, Walk -> Idle.
        if (clips_[(int)Clip::Run] < 0)    clips_[(int)Clip::Run]    = clips_[(int)Clip::Walk];
        if (clips_[(int)Clip::Sprint] < 0) clips_[(int)Clip::Sprint] = clips_[(int)Clip::Run];

        // If the GLB has animations but none are named "idle", use its first
        // compatible clip as the idle fallback so the animation system still works.
        if (animCount_ > 0 && clips_[(int)Clip::Idle] < 0) {
            for (int i = 0; i < animCount_; ++i) {
                if (IsModelAnimationValid(model_, anims_[i])) {
                    clips_[(int)Clip::Idle] = i;
                    break;
                }
            }
        }
        return true;
    }

    bool loaded() const { return loaded_; }

    // Eye position relative to his feet, in game metres (x is ~0; z is forward when facing +Z).
    // Follows the animated eye bones, so the camera moves with his head (bob, lean while running).
    Vector3 eyeLocal() const {
        Vector3 e = eyeBind_;
        if (eyeBones_[0] >= 0 && eyeBones_[1] >= 0 && currentAnimation_ >= 0 && anims_ != nullptr &&
            currentFrame_ >= 0 && currentFrame_ < anims_[currentAnimation_].frameCount &&
            anims_[currentAnimation_].boneCount == model_.boneCount) {
            const Transform* pose = anims_[currentAnimation_].framePoses[currentFrame_];
            e = Vector3Scale(Vector3Add(pose[eyeBones_[0]].translation, pose[eyeBones_[1]].translation), 0.5f);
        }
        return {e.x * scale_, e.y * scale_ + footOffset_, e.z * scale_};
    }

    // Free GPU resources explicitly. Must be called BEFORE CloseWindow() (the GL context is gone after it).
    void release() { unload(); }

    void update(float dt, Clip requested) {
        if (!loaded_ || animCount_ <= 0 || anims_ == nullptr) return;

        int index = clips_[(int)requested];
        if (index < 0) index = clips_[(int)Clip::Idle];
        if (index < 0 || !IsModelAnimationValid(model_, anims_[index])) return;

        if (index != currentAnimation_) {
            currentAnimation_ = index;
            animationTime_ = 0.0f;
        }
        // Sprint reuses the Run clip when there is no dedicated sprint clip, so play it faster.
        const bool sharedSprint = requested == Clip::Sprint && clips_[(int)Clip::Sprint] == clips_[(int)Clip::Run];
        animationTime_ += dt * (sharedSprint ? 1.45f : 1.0f);

        const int frameCount = std::max(1, anims_[currentAnimation_].frameCount);
        const int frame = (int)(animationTime_ * (1000.0f / 17.0f))   /* raylib samples glTF at 17 ms per frame */ % frameCount;
        UpdateModelAnimation(model_, anims_[currentAnimation_], frame);
        currentFrame_ = frame;
    }

    // tint multiplies the model's textures: use it to match the day/night colour of the world.
    // firstPerson hides the head parts (hair, eyes, teeth...) so you can see your own body and hands.
    void draw(Vector3 position, float yawRadians, Color tint = WHITE, bool firstPerson = false) const {
        if (!loaded_) return;

        // Rotate the horizontal center offset with James, keeping him over the
        // gameplay position even when the imported asset has an offset origin.
        const float c = std::cos(yawRadians);
        const float s = std::sin(yawRadians);
        const float offsetX = (center_.x * c + center_.z * s) * scale_;
        const float offsetZ = (-center_.x * s + center_.z * c) * scale_;
        const Vector3 modelOrigin{
            position.x - offsetX,
            position.y + footOffset_,
            position.z - offsetZ
        };
        // Same transform math as DrawModelEx, but per mesh so head parts can be skipped in first person.
        const Matrix matScale = MatrixScale(scale_, scale_, scale_);
        const Matrix matRotation = MatrixRotate({0, 1, 0}, yawRadians);
        const Matrix matTranslation = MatrixTranslate(modelOrigin.x, modelOrigin.y, modelOrigin.z);
        const Matrix transform = MatrixMultiply(model_.transform, MatrixMultiply(MatrixMultiply(matScale, matRotation), matTranslation));
        for (int i = 0; i < model_.meshCount; ++i) {
            if (firstPerson && i < (int)hideInFirstPerson_.size() && hideInFirstPerson_[i]) continue;
            Material& material = model_.materials[model_.meshMaterial[i]];
            const Color original = material.maps[MATERIAL_MAP_DIFFUSE].color;
            material.maps[MATERIAL_MAP_DIFFUSE].color = Color{
                (unsigned char)(((int)original.r * (int)tint.r) / 255),
                (unsigned char)(((int)original.g * (int)tint.g) / 255),
                (unsigned char)(((int)original.b * (int)tint.b) / 255),
                (unsigned char)(((int)original.a * (int)tint.a) / 255)};
            DrawMesh(model_.meshes[i], material, transform);
            material.maps[MATERIAL_MAP_DIFFUSE].color = original;
        }
    }

private:
    // Skeleton side of the Armature fix: bring bind pose + every animation frame into world metres with
    // unit scale, so skinning (animPose * inverse(bindPose)) becomes a pure rigid motion.
    void fixSkeletonUnits() {
        const Quaternion armatureRot = QuaternionFromAxisAngle({1, 0, 0}, 90.0f * DEG2RAD);
        for (int b = 0; b < model_.boneCount; ++b) model_.bindPose[b].scale = {1.0f, 1.0f, 1.0f};
        for (int a = 0; a < animCount_; ++a)
            for (int f = 0; f < anims_[a].frameCount; ++f)
                for (int b = 0; b < anims_[a].boneCount; ++b) {
                    Transform& t = anims_[a].framePoses[f][b];
                    t.translation = Vector3Scale(Vector3RotateByQuaternion(t.translation, armatureRot), 0.01f);
                    t.rotation = QuaternionMultiply(armatureRot, t.rotation);
                }
    }

    int find(std::initializer_list<const char*> names) const {
        for (const char* needle : names) {
            for (int i = 0; i < animCount_; ++i) {
                if (!IsModelAnimationValid(model_, anims_[i])) continue;
                std::string name = anims_[i].name;
                std::transform(name.begin(), name.end(), name.begin(),
                    [](unsigned char ch) { return (char)std::tolower(ch); });
                if (name.find(needle) != std::string::npos) return i;
            }
        }
        return -1;
    }

    void unload() {
        if (anims_ != nullptr && animCount_ > 0) UnloadModelAnimations(anims_, animCount_);
        if (loaded_) UnloadModel(model_);
        anims_ = nullptr;
        animCount_ = 0;
        loaded_ = false;
        model_ = Model{};
        currentAnimation_ = -1;
        animationTime_ = 0.0f;
        scale_ = 1.0f;
        footOffset_ = 0.0f;
        center_ = {};
        for (int& clip : clips_) clip = -1;
    }

    Model model_{};
    ModelAnimation* anims_ = nullptr;
    int animCount_ = 0;
    int currentAnimation_ = -1;
    int clips_[(int)Clip::Count] = {-1, -1, -1, -1};
    float animationTime_ = 0.0f;
    float scale_ = 1.0f;
    float footOffset_ = 0.0f;
    Vector3 center_{};
    Vector3 eyeBind_{0.0f, 1.67f, 0.08f};
    int eyeBones_[2] = {-1, -1};
    int currentFrame_ = -1;
    std::vector<bool> hideInFirstPerson_;
    bool loaded_ = false;
};