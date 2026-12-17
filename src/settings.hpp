// Player settings, remembered between runs in settings.cfg next to the game.
#pragma once
#include <raylib.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace settings {

struct Settings {
    int shadowPercent = 20;     // 0 = shadows off, 100 = sharpest and smoothest (see shadow::sizeForPercent)
    bool wind = true;           // trees and grass sway
};

inline std::string path() { return std::string(GetApplicationDirectory()) + "settings.cfg"; }

inline Settings load() {
    Settings s;
    if (FILE* f = std::fopen(path().c_str(), "r")) {
        char line[128];
        while (std::fgets(line, sizeof line, f)) {
            int v = 0;
            if (std::sscanf(line, "shadows=%d", &v) == 1) s.shadowPercent = std::clamp(v, 0, 100);
            else if (std::sscanf(line, "wind=%d", &v) == 1) s.wind = v != 0;
        }
        std::fclose(f);
    }
    return s;
}

inline void save(const Settings& s) {
    if (FILE* f = std::fopen(path().c_str(), "w")) {
        std::fprintf(f, "shadows=%d\nwind=%d\n", s.shadowPercent, s.wind ? 1 : 0);
        std::fclose(f);
    }
}

}  // namespace settings