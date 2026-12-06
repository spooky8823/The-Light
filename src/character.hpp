// James: skinned, animated GLB character loaded directly by raylib (RAII).
#pragma once
#include <raylib.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

class Character {
public:
    enum class Clip { Idle = 0, Walk, Run, Sprint, Count };

    Character() = default;
    ~Character() { unload(); }
    Character(const Character&) = delete;
    Character& operator=(const Character&) = delete;

    // modelPath: character .glb. animPath: optional animation library GLB (same rig).
    bool load(const std::string& modelPath, const std::string& animPath) {
        unload();
        if (!FileExists(modelPath.c_str())) {
            TraceLog(LOG_WARNING, "JAMES: model not found: %s", modelPath.c_str());
            return false;
        }
        model_ = LoadModel(modelPath.c_str());
        if (model_.meshCount == 0) {
            TraceLog(LOG_WARNING, "JAMES: model failed to load: %s", modelPath.c_str());
            model_ = Model{};
            return false;
        }
        loaded_ = true;

        // Fit to 1.8 m tall, center horizontally, and place feet at ground level.
        const BoundingBox bb = GetModelBoundingBox(model_);
        const float h = bb.max.y - bb.min.y;
        scale_ = (h > 1e-4f) ? 1.8f / h : 1.0f;
        modelCenter_ = {(bb.min.x + bb.max.x) * 0.5f,
                        (bb.min.y + bb.max.y) * 0.5f,
                        (bb.min.z + bb.max.z) * 0.5f};
        footOffset_ = -bb.min.y * scale_;

        const std::string& animSrc = FileExists(animPath.c_str()) ? animPath : modelPath;
        anims_ = LoadModelAnimations(animSrc.c_str(), &animCount_);
        for (int i = 0; i < animCount_; i++)
            TraceLog(LOG_INFO, "JAMES: anim[%d] = %s (%d frames, %d bones)", i, anims_[i].name, anims_[i].frameCount, anims_[i].boneCount);
        if (animCount_ > 0 && anims_[0].boneCount != model_.boneCount) {
            TraceLog(LOG_WARNING, "JAMES: rig mismatch (model %d bones, anims %d) -> animation disabled", model_.boneCount, anims_[0].boneCount);
            UnloadModelAnimations(anims_, animCount_);
            anims_ = nullptr;
            animCount_ = 0;
        }
        clip_[(int)Clip::Idle]   = find({"idle"});
        clip_[(int)Clip::Walk]   = find({"walk"});
        clip_[(int)Clip::Run]    = find({"jog", "run"});
        clip_[(int)Clip::Sprint] = find({"sprint"});
        if (animCount_ == 0) TraceLog(LOG_WARNING, "JAMES: no animations found in %s (static pose)", animSrc.c_str());
        return true;
    }

    bool loaded() const { return loaded_; }

    void update(float dt, Clip want) {
        if (!loaded_ || animCount_ == 0) return;
        int idx = clip_[(int)want];
        if (idx < 0) idx = clip_[(int)Clip::Idle];
        if (idx < 0) return;
        if (idx != current_) { current_ = idx; time_ = 0; }
        time_ += dt;
        const ModelAnimation& a = anims_[current_];
        const int frame = (int)(time_ * (1000.0f / 17.0f)) % std::max(1, a.frameCount);
        UpdateModelAnimation(model_, a, frame);
    }

    void draw(Vector3 pos, float yawRad) const {
        if (!loaded_) return;

        // Rotate the horizontal model-center offset along with the character,
        // keeping the imported mesh centered over the gameplay position.
        const float c = std::cos(yawRad), s = std::sin(yawRad);
        const float cx = (modelCenter_.x * c + modelCenter_.z * s) * scale_;
        const float cz = (-modelCenter_.x * s + modelCenter_.z * c) * scale_;
        const Vector3 origin{pos.x - cx, pos.y + footOffset_, pos.z - cz};
        DrawModelEx(model_, origin, {0, 1, 0}, yawRad * RAD2DEG,
                    {scale_, scale_, scale_}, WHITE);
    }

private:
    int find(std::initializer_list<const char*> needles) const {
        for (const char* n : needles)
            for (int i = 0; i < animCount_; i++) {
                std::string s = anims_[i].name;
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                if (s.find(n) != std::string::npos) return i;
            }
        return -1;
    }

    void unload() {
        if (anims_) UnloadModelAnimations(anims_, animCount_);
        if (loaded_) UnloadModel(model_);
        anims_ = nullptr;
        animCount_ = 0;
        loaded_ = false;
        model_ = Model{};
        current_ = -1;
    }

    Model model_{};
    ModelAnimation* anims_ = nullptr;
    int animCount_ = 0, current_ = -1;
    int clip_[(int)Clip::Count] = {-1, -1, -1, -1};
    float time_ = 0, scale_ = 1, footOffset_ = 0;
    Vector3 modelCenter_{};
    bool loaded_ = false;
};
