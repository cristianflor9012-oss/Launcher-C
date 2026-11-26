#pragma once

#include "launcher/AssetExtractor.hpp"
#include "render/GLPlatform.hpp"
#include "render/Shader.hpp"
#include "world/ExternalWorldImporter.hpp"
#include <GLFW/glfw3.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace mc {

class LauncherApp {
public:
    bool init();
    bool runSmokeTest();
    bool capturePreviewPpm(const std::filesystem::path& outDir);
    void run();
    void shutdown();

    void onKey(int key, int scancode, int action, int mods);
    void onChar(unsigned int codepoint);
    void onMouseButton(int button, int action, int mods);
    void onCursorPos(double x, double y);
    void onScroll(double xo, double yo);

private:
    enum class Tab : int {
        Play = 0,
        Worlds = 1,
        Resources = 2,
        Settings = 3,
        News = 4
    };

    struct Rect {
        float x = 0, y = 0, w = 0, h = 0;
        bool contains(float px, float py) const {
            return px >= x && px <= x + w && py >= y && py <= y + h;
        }
    };

    struct UiVert {
        float x, y;
        float r, g, b, a;
    };

    GLFWwindow* window_ = nullptr;
    int winW_ = 980;
    int winH_ = 640;
    int fbW_ = 980;
    int fbH_ = 640;

    Shader uiShader_;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    std::vector<UiVert> batch_;

    Tab activeTab_ = Tab::Play;
    double mouseX_ = 0.0;
    double mouseY_ = 0.0;
    bool leftClicked_ = false;
    int activeInput_ = 0; // 0=none, 1=username, 2=mcPath, 3=serverAddr
    float newsScroll_ = 0.0f;
    float animTime_ = 0.0f;

    // Launcher profile & synced game config
    std::string username_ = "JugadorXtra";
    int worldType_ = 0; // 0=Normal, 1=Plano, 2=Debug, 3=Antiguo
    int renderDistance_ = 10;
    bool vsync_ = true;
    std::string language_ = "es_es";
    std::string serverAddr_;

    // Resource & Minecraft discovery state
    std::filesystem::path dataDir_;
    std::filesystem::path resourcesDir_;
    std::filesystem::path mcSourceDir_;
    std::vector<std::string> detectedVersions_;
    int selectedVersionIdx_ = 0;
    ResourceSummary resSummary_{};

    std::vector<DetectedExternalWorld> detectedJavaWorlds_;
    std::vector<DetectedExternalWorld> detectedBedrockWorlds_;
    int selectedJavaWorldIdx_ = 0;
    int selectedBedrockWorldIdx_ = 0;
    int importedWorldCount_ = 0;

    // Background extraction / import worker
    std::thread extractThread_;
    std::atomic<bool> cancelExtract_{false};
    std::mutex extractMutex_;
    ExtractionProgress extractProg_{};
    bool wasExtracting_ = false;
    bool activeTaskIsWorldImport_ = false;
    WorldImportResult lastWorldImportRes_{};
    bool launchAfterExtract_ = false;

    // Game process tracking (OS-portable handle stored as int64_t / ptr)
    int64_t childPid_ = -1;
#ifdef _WIN32
    void* childWinHandle_ = nullptr;
#endif
    bool gameRunning_ = false;
    std::string statusBanner_;
    bool statusIsError_ = false;

    void loadConfig();
    void saveConfig() const;
    void refreshDiscovery();
    void startExtraction(bool autoLaunchAfter = false);
    void startImportFolder();
    void startWorldImport(ExternalEdition edition, const std::filesystem::path& srcPath);
    bool launchGame(bool smokeTest = false);
    void pollChildProcess();

    std::filesystem::path findGameBinary() const;
    std::string pickFolderNative(const std::string& prompt) const;
    std::string pickArchiveNative(const std::string& prompt, const std::string& extHint) const;
    void openFolderNative(const std::filesystem::path& p) const;

    void renderFrame();
    void pushRect(float x, float y, float w, float h, const glm::vec4& col);
    void pushOutline(float x, float y, float w, float h, float t, const glm::vec4& col);
    void pushBevelBox(float x, float y, float w, float h, const glm::vec4& fill,
                      const glm::vec4& hi, const glm::vec4& lo, float border = 2.0f);
    void pushVoxelEmblem(float x, float y, float size);
    float measureText(const std::string& s, float scale) const;
    void pushText(float x, float y, const std::string& s, float scale, const glm::vec4& col, bool shadow = true);
    void flushBatch(const glm::mat4& ortho);
    bool drawButton(const Rect& r, const std::string& label, const glm::vec4& baseCol,
                    const glm::vec4& hoverCol, bool enabled = true, float fontScale = 2.0f);
    void drawTextField(const Rect& r, const std::string& label, const std::string& value, int fieldId);
};

} // namespace mc
