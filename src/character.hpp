// James: a skinned, animated glTF character (RAII). Falls back gracefully if files are missing,
// so the game still runs with the placeholder capsule until you drop the assets in.
#pragma once
#include <raylib.h>

#include <algorithm>
#include <cctype>
#include <string>

class Character {
public:
    enum class Clip { Idle = 0, Walk, Run, Sprint, Count };

    Character() = default;
    ~Character() { unload(); }
    Character(const Character&) = delete;
    Character& operator=(const Character&) = delete;

    // modelPath: the character .glb. animPath: the Universal Animation Library .glb (same rig).
    bool load(const std::string& modelPath, const std::string& animPath) {
        unload();
        if (!FileExists(modelPath.c_str())) {
            TraceLog(LOG_WARNING, "JAMES: model not found: %s (using placeholder)", modelPath.c_str());
            return false;
        }
        model_ = LoadModel(modelPath.c_str());
        if (model_.meshCount == 0) { TraceLog(LOG_WARNING, "JAMES: model failed to load"); model_ = Model{}; return false; }
        loaded_ = true;

        // Auto-fit: scale to 1.8 m tall and put the feet on the ground, whatever units the file uses.
        const BoundingBox bb = GetModelBoundingBox(model_);
        const float h = bb.max.y - bb.min.y;
        scale_ = (h > 1e-4f) ? 1.8f / h : 1.0f;
        footOffset_ = -bb.min.y * scale_;

        // Animations may live in their own file (Quaternius UAL) or inside the character file (Kenney).
        const std::string& animSrc = FileExists(animPath.c_str()) ? animPath : modelPath;
        {
            anims_ = LoadModelAnimations(animSrc.c_str(), &animCount_);
            for (int i = 0; i < animCount_; i++)
                TraceLog(LOG_INFO, "JAMES: anim[%d] = %s (%d frames, %d bones)", i, anims_[i].name, anims_[i].frameCount, anims_[i].boneCount);
            if (animCount_ > 0 && anims_[0].boneCount != model_.boneCount) {
                TraceLog(LOG_WARNING, "JAMES: rig mismatch (model %d bones, anims %d) -> animation disabled", model_.boneCount, anims_[0].boneCount);
                UnloadModelAnimations(anims_, animCount_);
                anims_ = nullptr; animCount_ = 0;
            }
            clip_[(int)Clip::Idle]   = find({"idle"});
            clip_[(int)Clip::Walk]   = find({"walk"});
            clip_[(int)Clip::Run]    = find({"jog", "run"});
            clip_[(int)Clip::Sprint] = find({"sprint"});
            if (animCount_ == 0) TraceLog(LOG_WARNING, "JAMES: no animations found in %s (T-pose only)", animSrc.c_str());
        }
        return true;
    }

    bool loaded() const { return loaded_; }

    void update(float dt, Clip want) {
        if (!loaded_ || animCount_ == 0) return;
        int idx = clip_[(int)want];
        if (idx < 0) idx = clip_[(int)Clip::Idle];       // missing clip -> idle
        if (idx < 0) return;
        if (idx != current_) { current_ = idx; time_ = 0; }
        time_ += dt;
        const ModelAnimation& a = anims_[current_];
        const int frame = (int)(time_ * (1000.0f / 17.0f)) % std::max(1, a.frameCount);   // raylib samples glTF at ~17 ms/frame
        UpdateModelAnimation(model_, a, frame);
    }

    void draw(Vector3 pos, float yawRad) const {
        if (!loaded_) return;
        DrawModelEx(model_, {pos.x, pos.y + footOffset_, pos.z}, {0, 1, 0}, yawRad * RAD2DEG, {scale_, scale_, scale_}, WHITE);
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
        anims_ = nullptr; animCount_ = 0; loaded_ = false; model_ = Model{};
    }

    Model model_{};
    ModelAnimation* anims_ = nullptr;
    int animCount_ = 0, current_ = -1;
    int clip_[(int)Clip::Count] = {-1, -1, -1, -1};
    float time_ = 0, scale_ = 1, footOffset_ = 0;
    bool loaded_ = false;
};
