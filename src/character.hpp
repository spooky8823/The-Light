// James: load and render the committed skinned GLB model with optional GLB animations.
#pragma once
#include <raylib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <string>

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

        const BoundingBox bounds = GetModelBoundingBox(model_);
        const float height = bounds.max.y - bounds.min.y;
        if (height > 0.0001f) {
            scale_ = 1.8f / height;
        } else {
            scale_ = 1.0f;
            TraceLog(LOG_WARNING, "JAMES: model has a zero-height bounding box; using scale 1");
        }

        // Center the imported mesh around the player and place its feet on the floor.
        center_ = {
            (bounds.min.x + bounds.max.x) * 0.5f,
            (bounds.min.y + bounds.max.y) * 0.5f,
            (bounds.min.z + bounds.max.z) * 0.5f
        };
        footOffset_ = -bounds.min.y * scale_;

        const std::string& animationSource =
            FileExists(animationPath.c_str()) ? animationPath : modelPath;
        anims_ = LoadModelAnimations(animationSource.c_str(), &animCount_);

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

    void update(float dt, Clip requested) {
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
        const int frame = (int)(animationTime_ * 60.0f) % frameCount;
        UpdateModelAnimation(model_, anims_[currentAnimation_], frame);
    }

    void draw(Vector3 position, float yawRadians) const {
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
        DrawModelEx(model_, modelOrigin, {0, 1, 0}, yawRadians * RAD2DEG,
                    {scale_, scale_, scale_}, WHITE);
    }

private:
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
    bool loaded_ = false;
};
