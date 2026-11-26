#pragma once

#include "core/PathUtils.hpp"
#include <fstream>
#include <nlohmann/json.hpp>
#include <string>

namespace mc {

struct GameConfig {
    int renderDistance = 10;       // chunks (4..20)
    float fov = 72.0f;             // degrees (50..110)
    float gamma = 0.50f;           // brightness (0.0=Moody .. 1.0=Bright)
    float mouseSensitivity = 0.14f;
    float masterVolume = 0.85f;
    float musicVolume = 0.70f;
    float sfxVolume = 0.85f;
    float ambientVolume = 0.75f;
    bool smoothLighting = true;
    bool renderClouds = true;
    bool vsync = true;
    int maxFps = 60; // 60, 120, or 0 (unlimited)
    bool showFps = false;
    std::string language = "es_es"; // "es_es" or "en_us"

    void load() {
        auto path = PathUtils::getConfigPath();
        if (!std::filesystem::is_regular_file(path)) return;
        try {
            std::ifstream in(path);
            nlohmann::json j;
            in >> j;
            if (j.contains("renderDistance")) renderDistance = std::clamp(j["renderDistance"].get<int>(), 4, 20);
            if (j.contains("fov")) fov = std::clamp(j["fov"].get<float>(), 50.0f, 110.0f);
            if (j.contains("gamma")) gamma = std::clamp(j["gamma"].get<float>(), 0.0f, 1.0f);
            if (j.contains("mouseSensitivity")) mouseSensitivity = std::clamp(j["mouseSensitivity"].get<float>(), 0.03f, 0.50f);
            if (j.contains("masterVolume")) masterVolume = std::clamp(j["masterVolume"].get<float>(), 0.0f, 1.0f);
            if (j.contains("musicVolume")) musicVolume = std::clamp(j["musicVolume"].get<float>(), 0.0f, 1.0f);
            if (j.contains("sfxVolume")) sfxVolume = std::clamp(j["sfxVolume"].get<float>(), 0.0f, 1.0f);
            if (j.contains("ambientVolume")) ambientVolume = std::clamp(j["ambientVolume"].get<float>(), 0.0f, 1.0f);
            if (j.contains("smoothLighting")) smoothLighting = j["smoothLighting"].get<bool>();
            if (j.contains("renderClouds")) renderClouds = j["renderClouds"].get<bool>();
            if (j.contains("vsync")) vsync = j["vsync"].get<bool>();
            if (j.contains("maxFps")) maxFps = j["maxFps"].get<int>();
            if (j.contains("showFps")) showFps = j["showFps"].get<bool>();
            if (j.contains("language")) language = j["language"].get<std::string>();
        } catch (...) {
        }
    }

    void save() const {
        try {
            nlohmann::json j = {
                {"renderDistance", renderDistance},
                {"fov", fov},
                {"gamma", gamma},
                {"mouseSensitivity", mouseSensitivity},
                {"masterVolume", masterVolume},
                {"musicVolume", musicVolume},
                {"sfxVolume", sfxVolume},
                {"ambientVolume", ambientVolume},
                {"smoothLighting", smoothLighting},
                {"renderClouds", renderClouds},
                {"vsync", vsync},
                {"maxFps", maxFps},
                {"showFps", showFps},
                {"language", language},
            };
            std::ofstream out(PathUtils::getConfigPath());
            out << j.dump(2);
        } catch (...) {
        }
    }
};

} // namespace mc
