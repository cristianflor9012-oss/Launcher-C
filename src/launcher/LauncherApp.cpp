#include "launcher/LauncherApp.hpp"
#include "core/Config.hpp"
#include "core/Logger.hpp"
#include "core/PathUtils.hpp"
#include "launcher/PixelFont.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <shellapi.h>
#include <windows.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace mc {

namespace {

LauncherApp* g_launcherInstance = nullptr;

constexpr const char* LAUNCHER_VERT = R"(#version 410 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aCol;
uniform mat4 uOrtho;
out vec4 vCol;
void main() {
    gl_Position = uOrtho * vec4(aPos, 0.0, 1.0);
    vCol = aCol;
}
)";

constexpr const char* LAUNCHER_FRAG = R"(#version 410 core
in vec4 vCol;
out vec4 FragColor;
void main() {
    FragColor = vCol;
}
)";

const char* worldTypeLabel(int wt) {
    switch (wt) {
        case 1: return "Plano";
        case 2: return "Debug (Muestra)";
        case 3: return "Antiguo";
        default: return "Normal (1.18+)";
    }
}

#ifdef _WIN32
std::wstring utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int sz = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(sz > 0 ? sz - 1 : 0, L'\0');
    if (sz > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), sz);
    return w;
}

std::string wideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int sz = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(sz > 0 ? sz - 1 : 0, '\0');
    if (sz > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, s.data(), sz, nullptr, nullptr);
    return s;
}

std::wstring quoteWinArg(const std::wstring& arg) {
    std::wstring out = L"\"";
    for (wchar_t c : arg) {
        if (c == L'"') out += L"\\\"";
        else out += c;
    }
    out += L"\"";
    return out;
}
#endif

} // namespace

bool LauncherApp::init() {
    g_launcherInstance = this;
    dataDir_ = PathUtils::defaultAppDataDir();
    resourcesDir_ = PathUtils::findResourcesDir();
    mcSourceDir_ = PathUtils::defaultMinecraftDir();

    // If launched inside portable workspace with local resources, keep portable folder cohesive
    {
        std::error_code ec;
        auto localRes = PathUtils::getExecutableDir() / "resources";
        auto parentRes = PathUtils::getExecutableDir().parent_path() / "resources";
        if (std::filesystem::is_directory(localRes / "assets" / "minecraft", ec) ||
            std::filesystem::is_directory(parentRes / "assets" / "minecraft", ec)) {
            dataDir_ = PathUtils::baseRoot();
            resourcesDir_ = PathUtils::findResourcesDir();
        } else if (std::filesystem::is_directory(resourcesDir_ / "assets" / "minecraft", ec)) {
            // Keep writable saves/config in dataDir_ unless resourcesDir_ is in portable project root
            if (resourcesDir_ == PathUtils::baseRoot() / "resources") {
                dataDir_ = PathUtils::baseRoot();
            }
        }
    }

    PathUtils::setCustomDataRoot(dataDir_);
    loadConfig();
    refreshDiscovery();

    if (!glfwInit()) {
        Logger::error("C Launcher: Failed to initialize GLFW");
        return false;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);

    window_ = glfwCreateWindow(winW_, winH_, "C Launcher — MinecraftXtra", nullptr, nullptr);
    if (!window_) {
        Logger::error("C Launcher: Failed to create GLFW window");
        glfwTerminate();
        return false;
    }
    glfwSetWindowSizeLimits(window_, 860, 560, GLFW_DONT_CARE, GLFW_DONT_CARE);

    glfwMakeContextCurrent(window_);
    if (!initGLFunctions()) {
        Logger::error("C Launcher: Failed to initialize OpenGL functions");
        glfwDestroyWindow(window_);
        window_ = nullptr;
        glfwTerminate();
        return false;
    }
    glfwSwapInterval(1);

    glfwGetWindowSize(window_, &winW_, &winH_);
    glfwGetFramebufferSize(window_, &fbW_, &fbH_);

    // Procedural crisp 64x64 grass + emerald 'C' window icon (no external files required!)
    {
        std::vector<uint8_t> iconPx(64 * 64 * 4, 0);
        for (int y = 0; y < 64; ++y) {
            for (int x = 0; x < 64; ++x) {
                size_t idx = static_cast<size_t>((y * 64 + x) * 4);
                bool edge = (x < 3 || x >= 61 || y < 3 || y >= 61);
                bool topGrass = (y < 20);
                uint8_t r = 102, g = 72, b = 48;
                if (topGrass || (y < 24 && ((x * 7 + y * 3) % 5 != 0))) {
                    r = 68; g = 178; b = 74;
                }
                if (edge) { r = 24; g = 32; b = 26; }
                // Draw bold bright white/emerald C silhouette in center
                bool inC = (x >= 16 && x <= 48 && y >= 14 && y <= 50) &&
                           !(x >= 26 && y >= 24 && y <= 40);
                if (inC) {
                    r = 236; g = 250; b = 238;
                }
                iconPx[idx + 0] = r;
                iconPx[idx + 1] = g;
                iconPx[idx + 2] = b;
                iconPx[idx + 3] = 255;
            }
        }
        GLFWimage gi{64, 64, iconPx.data()};
        glfwSetWindowIcon(window_, 1, &gi);
    }

    glfwSetKeyCallback(window_, [](GLFWwindow*, int k, int sc, int a, int m) {
        if (g_launcherInstance) g_launcherInstance->onKey(k, sc, a, m);
    });
    glfwSetCharCallback(window_, [](GLFWwindow*, unsigned int cp) {
        if (g_launcherInstance) g_launcherInstance->onChar(cp);
    });
    glfwSetMouseButtonCallback(window_, [](GLFWwindow*, int b, int a, int m) {
        if (g_launcherInstance) g_launcherInstance->onMouseButton(b, a, m);
    });
    glfwSetCursorPosCallback(window_, [](GLFWwindow*, double x, double y) {
        if (g_launcherInstance) g_launcherInstance->onCursorPos(x, y);
    });
    glfwSetScrollCallback(window_, [](GLFWwindow*, double xo, double yo) {
        if (g_launcherInstance) g_launcherInstance->onScroll(xo, yo);
    });
    glfwSetFramebufferSizeCallback(window_, [](GLFWwindow*, int w, int h) {
        if (g_launcherInstance) {
            g_launcherInstance->fbW_ = std::max(1, w);
            g_launcherInstance->fbH_ = std::max(1, h);
        }
    });
    glfwSetWindowSizeCallback(window_, [](GLFWwindow*, int w, int h) {
        if (g_launcherInstance) {
            g_launcherInstance->winW_ = std::max(1, w);
            g_launcherInstance->winH_ = std::max(1, h);
        }
    });

    if (!uiShader_.compile(LAUNCHER_VERT, LAUNCHER_FRAG, "CLauncherUI")) {
        Logger::error("C Launcher: Shader compilation failed");
        return false;
    }

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UiVert), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(UiVert), reinterpret_cast<void*>(2 * sizeof(float)));
    glBindVertexArray(0);

    return true;
}

bool LauncherApp::runSmokeTest() {
    bool extractorOk = AssetExtractor::runSelfTest();
    bool worldImportOk = ExternalWorldImporter::runSelfTest();

    std::string origUser = username_;
    int origWt = worldType_;
    username_ = "SmokeTester";
    worldType_ = 2;
    saveConfig();
    username_ = "Changed";
    worldType_ = 0;
    loadConfig();
    bool configOk = (username_ == "SmokeTester" && worldType_ == 2);
    username_ = origUser;
    worldType_ = origWt;
    saveConfig();

    renderFrame();
    glfwSwapBuffers(window_);

    bool gameBinFound = !findGameBinary().empty();
    Logger::info("C Launcher smoke checks: extractorOk=" + std::string(extractorOk ? "true" : "false") +
                 ", worldImportOk=" + std::string(worldImportOk ? "true" : "false") +
                 ", configOk=" + std::string(configOk ? "true" : "false") +
                 ", gameBinFound=" + std::string(gameBinFound ? "true" : "false") +
                 ", resValid=" + std::string(resSummary_.valid ? "true" : "false"));
    return extractorOk && worldImportOk && configOk && gameBinFound;
}

bool LauncherApp::capturePreviewPpm(const std::filesystem::path& outDir) {
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);
    auto savePpm = [&](const std::filesystem::path& p, Tab tab) -> bool {
        activeTab_ = tab;
        animTime_ = 1.5f;
        for (int i = 0; i < 2; ++i) {
            glfwGetWindowSize(window_, &winW_, &winH_);
            glfwGetFramebufferSize(window_, &fbW_, &fbH_);
            renderFrame();
            glfwSwapBuffers(window_);
            glfwPollEvents();
        }
        if (fbW_ <= 0 || fbH_ <= 0) return false;
        std::vector<uint8_t> raw(static_cast<size_t>(fbW_ * fbH_ * 3));
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, fbW_, fbH_, GL_RGB, GL_UNSIGNED_BYTE, raw.data());

        int outW = std::min(980, fbW_);
        int outH = std::min(640, fbH_);
        std::ofstream out(p, std::ios::binary);
        if (!out) return false;
        out << "P6\n" << outW << " " << outH << "\n255\n";
        float sxScale = static_cast<float>(fbW_) / static_cast<float>(outW);
        float syScale = static_cast<float>(fbH_) / static_cast<float>(outH);
        for (int y = 0; y < outH; ++y) {
            int sy = std::clamp(static_cast<int>((y + 0.5f) * syScale), 0, fbH_ - 1);
            int glY = fbH_ - 1 - sy;
            for (int x = 0; x < outW; ++x) {
                int sx = std::clamp(static_cast<int>((x + 0.5f) * sxScale), 0, fbW_ - 1);
                size_t si = static_cast<size_t>((glY * fbW_ + sx) * 3);
                out.write(reinterpret_cast<const char*>(&raw[si]), 3);
            }
        }
        return true;
    };
    return savePpm(outDir / "launcher_play.ppm", Tab::Play) &&
           savePpm(outDir / "launcher_worlds.ppm", Tab::Worlds);
}

void LauncherApp::run() {
    double lastTime = glfwGetTime();
    while (!glfwWindowShouldClose(window_)) {
        double now = glfwGetTime();
        float dt = static_cast<float>(std::clamp(now - lastTime, 0.0, 0.1));
        lastTime = now;
        animTime_ += dt;

        glfwPollEvents();
        pollChildProcess();

        // Check background extraction / world import completion
        bool triggerLaunch = false;
        {
            std::lock_guard<std::mutex> lock(extractMutex_);
            if (wasExtracting_ && extractProg_.done) {
                wasExtracting_ = false;
                if (activeTaskIsWorldImport_) {
                    activeTaskIsWorldImport_ = false;
                    launchAfterExtract_ = false;
                    if (extractProg_.success && lastWorldImportRes_.success) {
                        std::string edName = (lastWorldImportRes_.edition == ExternalEdition::Bedrock) ? "Bedrock" : "Java";
                        statusBanner_ = "Mundo " + edName + " importado: " + lastWorldImportRes_.displayName +
                                        " (items=" + std::to_string(lastWorldImportRes_.itemsImported) + ")";
                        statusIsError_ = false;
                        refreshDiscovery();
                    } else {
                        statusBanner_ = !extractProg_.error.empty() ? extractProg_.error
                                        : (!lastWorldImportRes_.error.empty() ? lastWorldImportRes_.error : "Error al importar mundo");
                        statusIsError_ = true;
                    }
                } else if (extractProg_.success) {
                    resourcesDir_ = dataDir_ / "resources";
                    PathUtils::setCustomResourcesDir(resourcesDir_);
                    refreshDiscovery();
                    statusBanner_ = "Recursos extraidos correctamente (" + resSummary_.sourceVersion + ")";
                    statusIsError_ = false;
                    if (launchAfterExtract_) {
                        launchAfterExtract_ = false;
                        triggerLaunch = true;
                    }
                } else {
                    launchAfterExtract_ = false;
                    statusBanner_ = extractProg_.error.empty() ? "Error al extraer recursos" : extractProg_.error;
                    statusIsError_ = true;
                }
            }
        }
        if (triggerLaunch) {
            launchGame(false);
        }

        renderFrame();
        leftClicked_ = false;
        glfwSwapBuffers(window_);
    }
}

void LauncherApp::shutdown() {
    cancelExtract_.store(true);
    if (extractThread_.joinable()) {
        extractThread_.join();
    }
    saveConfig();

#ifdef _WIN32
    if (childWinHandle_) {
        CloseHandle(static_cast<HANDLE>(childWinHandle_));
        childWinHandle_ = nullptr;
    }
#endif

    if (vbo_) glDeleteBuffers(1, &vbo_);
    if (vao_) glDeleteVertexArrays(1, &vao_);
    vbo_ = 0;
    vao_ = 0;
    uiShader_.destroy();

    if (window_) {
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
    glfwTerminate();
    g_launcherInstance = nullptr;
}

void LauncherApp::loadConfig() {
    std::error_code ec;
    auto cfgPath = dataDir_ / "c_launcher.json";
    if (std::filesystem::is_regular_file(cfgPath, ec)) {
        try {
            std::ifstream in(cfgPath);
            nlohmann::json j;
            in >> j;
            username_ = j.value("username", username_);
            worldType_ = std::clamp(j.value("worldType", 0), 0, 3);
            if (j.contains("mcSourceDir")) {
                std::string p = j["mcSourceDir"].get<std::string>();
                if (!p.empty()) mcSourceDir_ = std::filesystem::path(p);
            }
            if (j.contains("customResourcesDir")) {
                std::string rp = j["customResourcesDir"].get<std::string>();
                if (!rp.empty() && std::filesystem::is_directory(std::filesystem::path(rp) / "assets" / "minecraft", ec)) {
                    resourcesDir_ = std::filesystem::path(rp);
                    PathUtils::setCustomResourcesDir(resourcesDir_);
                }
            }
            serverAddr_ = j.value("serverAddr", "");
        } catch (...) {
        }
    }

    GameConfig gcfg;
    gcfg.load();
    renderDistance_ = gcfg.renderDistance;
    vsync_ = gcfg.vsync;
    language_ = gcfg.language;
}

void LauncherApp::saveConfig() const {
    std::error_code ec;
    std::filesystem::create_directories(dataDir_, ec);
    try {
        nlohmann::json j = {
            {"username", username_},
            {"worldType", worldType_},
            {"mcSourceDir", mcSourceDir_.string()},
            {"customResourcesDir", resourcesDir_.string()},
            {"serverAddr", serverAddr_},
        };
        std::ofstream out(dataDir_ / "c_launcher.json");
        out << j.dump(2);
    } catch (...) {
    }

    GameConfig gcfg;
    gcfg.load();
    gcfg.renderDistance = std::clamp(renderDistance_, 4, 20);
    gcfg.vsync = vsync_;
    gcfg.language = language_;
    gcfg.save();
}

void LauncherApp::refreshDiscovery() {
    detectedVersions_ = AssetExtractor::listMinecraftVersions(mcSourceDir_);
    if (selectedVersionIdx_ >= static_cast<int>(detectedVersions_.size())) {
        selectedVersionIdx_ = 0;
    }
    resSummary_ = AssetExtractor::inspectResources(resourcesDir_);
    if (!resSummary_.valid) {
        auto appRes = dataDir_ / "resources";
        auto cand = AssetExtractor::inspectResources(appRes);
        if (cand.valid) {
            resourcesDir_ = appRes;
            PathUtils::setCustomResourcesDir(resourcesDir_);
            resSummary_ = cand;
        }
    }

    detectedJavaWorlds_ = ExternalWorldImporter::scanJavaWorlds();
    if (selectedJavaWorldIdx_ >= static_cast<int>(detectedJavaWorlds_.size())) selectedJavaWorldIdx_ = 0;
    detectedBedrockWorlds_ = ExternalWorldImporter::scanBedrockWorlds();
    if (selectedBedrockWorldIdx_ >= static_cast<int>(detectedBedrockWorlds_.size())) selectedBedrockWorldIdx_ = 0;

    importedWorldCount_ = 0;
    std::error_code ec;
    auto savesRoot = PathUtils::getSavesDir();
    if (std::filesystem::is_directory(savesRoot, ec)) {
        for (const auto& entry : std::filesystem::directory_iterator(savesRoot, ec)) {
            if (entry.is_directory(ec)) ++importedWorldCount_;
        }
    }
}

void LauncherApp::startExtraction(bool autoLaunchAfter) {
    {
        std::lock_guard<std::mutex> lock(extractMutex_);
        if (extractProg_.running) return;
        extractProg_ = ExtractionProgress{};
        extractProg_.running = true;
        extractProg_.phase = "Iniciando extraccion...";
        wasExtracting_ = true;
        activeTaskIsWorldImport_ = false;
        launchAfterExtract_ = autoLaunchAfter;
    }
    if (extractThread_.joinable()) extractThread_.join();
    cancelExtract_.store(false);

    std::filesystem::path src = mcSourceDir_;
    std::filesystem::path dst = dataDir_ / "resources";
    std::string ver = (!detectedVersions_.empty() && selectedVersionIdx_ >= 0 &&
                       selectedVersionIdx_ < static_cast<int>(detectedVersions_.size()))
                          ? detectedVersions_[static_cast<size_t>(selectedVersionIdx_)]
                          : "";

    extractThread_ = std::thread([this, src, ver, dst]() {
        AssetExtractor::extractFromMinecraftDir(
            src, ver, dst,
            [this](const ExtractionProgress& p) {
                std::lock_guard<std::mutex> lock(extractMutex_);
                extractProg_ = p;
            },
            &cancelExtract_);
    });
}

void LauncherApp::startImportFolder() {
    std::string chosen = pickFolderNative("Selecciona carpeta resources o .minecraft");
    if (chosen.empty()) return;

    std::filesystem::path cp(chosen);
    std::error_code ec;
    if (std::filesystem::is_directory(cp / "versions", ec)) {
        mcSourceDir_ = cp;
        refreshDiscovery();
        saveConfig();
        startExtraction(false);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(extractMutex_);
        if (extractProg_.running) return;
        extractProg_ = ExtractionProgress{};
        extractProg_.running = true;
        extractProg_.phase = "Importando carpeta resources...";
        wasExtracting_ = true;
        launchAfterExtract_ = false;
    }
    if (extractThread_.joinable()) extractThread_.join();
    cancelExtract_.store(false);

    std::filesystem::path dst = dataDir_ / "resources";
    extractThread_ = std::thread([this, cp, dst]() {
        AssetExtractor::importResourcesFolder(
            cp, dst,
            [this](const ExtractionProgress& p) {
                std::lock_guard<std::mutex> lock(extractMutex_);
                extractProg_ = p;
            },
            &cancelExtract_);
    });
}

void LauncherApp::startWorldImport(ExternalEdition edition, const std::filesystem::path& srcPath) {
    if (srcPath.empty()) return;
    {
        std::lock_guard<std::mutex> lock(extractMutex_);
        if (extractProg_.running) return;
        extractProg_ = ExtractionProgress{};
        extractProg_.running = true;
        extractProg_.phase = (edition == ExternalEdition::Bedrock) ? "Importando mundo Bedrock..." : "Importando mundo Java...";
        wasExtracting_ = true;
        activeTaskIsWorldImport_ = true;
        lastWorldImportRes_ = WorldImportResult{};
        launchAfterExtract_ = false;
    }
    if (extractThread_.joinable()) extractThread_.join();
    cancelExtract_.store(false);

    std::filesystem::path dstSaves = PathUtils::getSavesDir();
    extractThread_ = std::thread([this, edition, srcPath, dstSaves]() {
        auto onProg = [this](const WorldImportProgress& wp) {
            std::lock_guard<std::mutex> lock(extractMutex_);
            extractProg_.running = wp.running;
            extractProg_.done = wp.done;
            extractProg_.success = wp.success;
            extractProg_.completedItems = wp.completed;
            extractProg_.totalItems = wp.total;
            extractProg_.phase = wp.phase;
            extractProg_.detail = wp.detail;
            extractProg_.error = wp.error;
        };

        WorldImportResult r = (edition == ExternalEdition::Bedrock)
            ? ExternalWorldImporter::importBedrockWorld(srcPath, dstSaves, onProg, &cancelExtract_)
            : ExternalWorldImporter::importJavaWorld(srcPath, dstSaves, onProg, &cancelExtract_);

        std::lock_guard<std::mutex> lock(extractMutex_);
        lastWorldImportRes_ = r;
        extractProg_.running = false;
        extractProg_.done = true;
        extractProg_.success = r.success;
        extractProg_.error = r.error;
    });
}

std::filesystem::path LauncherApp::findGameBinary() const {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path exeDir = PathUtils::getExecutableDir();
#ifdef _WIN32
    const char* name = "MinecraftXtra.exe";
#else
    const char* name = "MinecraftXtra";
#endif
    const fs::path candidates[] = {
        exeDir / name,
        exeDir.parent_path() / name,
        fs::current_path(ec) / "build" / name,
        fs::current_path(ec) / name,
    };
    for (const auto& c : candidates) {
        if (fs::is_regular_file(c, ec)) return fs::weakly_canonical(c, ec);
    }
    return {};
}

bool LauncherApp::launchGame(bool smokeTest) {
    if (gameRunning_) return false;
    if (!smokeTest && !resSummary_.valid) {
        refreshDiscovery();
        if (!resSummary_.valid) {
            if (!detectedVersions_.empty()) {
                startExtraction(true);
                return true;
            }
            activeTab_ = Tab::Resources;
            statusBanner_ = "Selecciona tu carpeta .minecraft o resources para poder jugar";
            statusIsError_ = true;
            return false;
        }
    }

    std::filesystem::path gameExe = findGameBinary();
    if (gameExe.empty()) {
        statusBanner_ = "No se encontro el ejecutable MinecraftXtra junto a C Launcher";
        statusIsError_ = true;
        return false;
    }

    saveConfig();
    std::vector<std::string> args;
    args.push_back(gameExe.string());
    args.push_back("--data-dir");
    args.push_back(dataDir_.string());
    args.push_back("--resources-dir");
    args.push_back(resourcesDir_.string());
    if (!username_.empty()) {
        args.push_back("--username");
        args.push_back(username_);
    }
    args.push_back("--world-type");
    args.push_back(std::to_string(worldType_));
    if (!smokeTest && !serverAddr_.empty()) {
        args.push_back("--server");
        args.push_back(serverAddr_);
    }
    if (smokeTest) {
        args.push_back("--test");
    }

#ifdef _WIN32
    std::wstring cmdLine;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i > 0) cmdLine += L" ";
        cmdLine += quoteWinArg(utf8ToWide(args[i]));
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring exeW = gameExe.wstring();
    std::wstring workW = dataDir_.wstring();
    if (!CreateProcessW(exeW.c_str(), cmdLine.data(), nullptr, nullptr, FALSE, 0, nullptr, workW.c_str(), &si, &pi)) {
        statusBanner_ = "No se pudo iniciar MinecraftXtra.exe";
        statusIsError_ = true;
        return false;
    }
    CloseHandle(pi.hThread);
    childWinHandle_ = pi.hProcess;
    gameRunning_ = true;
#else
    std::vector<char*> cArgs;
    cArgs.reserve(args.size() + 1);
    for (auto& a : args) cArgs.push_back(a.data());
    cArgs.push_back(nullptr);

    pid_t pid = -1;
    int rc = posix_spawn(&pid, gameExe.c_str(), nullptr, nullptr, cArgs.data(), environ);
    if (rc != 0 || pid <= 0) {
        statusBanner_ = "No se pudo iniciar MinecraftXtra";
        statusIsError_ = true;
        return false;
    }
    childPid_ = static_cast<int64_t>(pid);
    gameRunning_ = true;
#endif

    statusBanner_ = smokeTest ? "Ejecutando prueba automatica (--test)..." : "MinecraftXtra en ejecucion...";
    statusIsError_ = false;
    return true;
}

void LauncherApp::pollChildProcess() {
    if (!gameRunning_) return;
#ifdef _WIN32
    if (!childWinHandle_) {
        gameRunning_ = false;
        return;
    }
    DWORD w = WaitForSingleObject(static_cast<HANDLE>(childWinHandle_), 0);
    if (w == WAIT_OBJECT_0) {
        DWORD code = 0;
        GetExitCodeProcess(static_cast<HANDLE>(childWinHandle_), &code);
        CloseHandle(static_cast<HANDLE>(childWinHandle_));
        childWinHandle_ = nullptr;
        gameRunning_ = false;
        statusIsError_ = (code != 0);
        statusBanner_ = (code == 0)
            ? "Sesion finalizada correctamente"
            : "El juego finalizo con codigo " + std::to_string(code);
    }
#else
    if (childPid_ <= 0) {
        gameRunning_ = false;
        return;
    }
    int status = 0;
    pid_t res = waitpid(static_cast<pid_t>(childPid_), &status, WNOHANG);
    if (res == static_cast<pid_t>(childPid_)) {
        childPid_ = -1;
        gameRunning_ = false;
        int code = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        statusIsError_ = (code != 0);
        statusBanner_ = (code == 0)
            ? "Sesion finalizada correctamente"
            : "El juego finalizo con codigo " + std::to_string(code);
    }
#endif
}

std::string LauncherApp::pickFolderNative(const std::string& prompt) const {
#ifdef __APPLE__
    std::string safePrompt = prompt;
    for (char& c : safePrompt) if (c == '"' || c == '\'') c = ' ';
    std::string cmd = "osascript -e 'POSIX path of (choose folder with prompt \"" + safePrompt + "\")' 2>/dev/null";
    FILE* fp = popen(cmd.c_str(), "r");
    if (!fp) return {};
    char buf[2048]{};
    std::string res;
    while (fgets(buf, sizeof(buf), fp)) res += buf;
    pclose(fp);
    while (!res.empty() && (res.back() == '\n' || res.back() == '\r')) res.pop_back();
    return res;
#elif defined(_WIN32)
    (void)prompt;
    std::wstring psCmd =
        L"powershell -NoProfile -STA -Command \""
        L"Add-Type -AssemblyName System.Windows.Forms; "
        L"$f = New-Object System.Windows.Forms.FolderBrowserDialog; "
        L"if ($f.ShowDialog() -eq 'OK') { [Console]::OutputEncoding = [System.Text.Encoding]::UTF8; Write-Output $f.SelectedPath }\"";
    FILE* fp = _wpopen(psCmd.c_str(), L"r");
    if (!fp) return {};
    char buf[2048]{};
    std::string res;
    while (fgets(buf, sizeof(buf), fp)) res += buf;
    _pclose(fp);
    while (!res.empty() && (res.back() == '\n' || res.back() == '\r')) res.pop_back();
    return res;
#else
    (void)prompt;
    FILE* fp = popen("zenity --file-selection --directory 2>/dev/null", "r");
    if (!fp) return {};
    char buf[2048]{};
    std::string res;
    while (fgets(buf, sizeof(buf), fp)) res += buf;
    pclose(fp);
    while (!res.empty() && (res.back() == '\n' || res.back() == '\r')) res.pop_back();
    return res;
#endif
}

std::string LauncherApp::pickArchiveNative(const std::string& prompt, const std::string& extHint) const {
#ifdef __APPLE__
    std::string safePrompt = prompt;
    for (char& c : safePrompt) if (c == '"' || c == '\'') c = ' ';
    std::string cmd = "osascript -e 'POSIX path of (choose file of type {\"" + extHint + "\", \"zip\"} with prompt \"" + safePrompt + "\")' 2>/dev/null";
    FILE* fp = popen(cmd.c_str(), "r");
    if (!fp) return {};
    char buf[2048]{};
    std::string res;
    while (fgets(buf, sizeof(buf), fp)) res += buf;
    pclose(fp);
    while (!res.empty() && (res.back() == '\n' || res.back() == '\r')) res.pop_back();
    return res;
#elif defined(_WIN32)
    (void)prompt;
    std::wstring psCmd =
        L"powershell -NoProfile -STA -Command \""
        L"Add-Type -AssemblyName System.Windows.Forms; "
        L"$f = New-Object System.Windows.Forms.OpenFileDialog; "
        L"$f.Filter = 'Minecraft World (*.mcworld;*.zip)|*.mcworld;*.zip|All files (*.*)|*.*'; "
        L"if ($f.ShowDialog() -eq 'OK') { [Console]::OutputEncoding = [System.Text.Encoding]::UTF8; Write-Output $f.FileName }\"";
    FILE* fp = _wpopen(psCmd.c_str(), L"r");
    if (!fp) return {};
    char buf[2048]{};
    std::string res;
    while (fgets(buf, sizeof(buf), fp)) res += buf;
    _pclose(fp);
    while (!res.empty() && (res.back() == '\n' || res.back() == '\r')) res.pop_back();
    return res;
#else
    (void)prompt;
    (void)extHint;
    FILE* fp = popen("zenity --file-selection --file-filter='*.mcworld *.zip' 2>/dev/null", "r");
    if (!fp) return {};
    char buf[2048]{};
    std::string res;
    while (fgets(buf, sizeof(buf), fp)) res += buf;
    pclose(fp);
    while (!res.empty() && (res.back() == '\n' || res.back() == '\r')) res.pop_back();
    return res;
#endif
}

void LauncherApp::openFolderNative(const std::filesystem::path& p) const {
    std::error_code ec;
    std::filesystem::create_directories(p, ec);
#ifdef _WIN32
    ShellExecuteW(nullptr, L"open", p.wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#elif defined(__APPLE__)
    std::string s = p.string();
    std::string cmdName = "/usr/bin/open";
    char* const argv[] = {cmdName.data(), s.data(), nullptr};
    pid_t pid = -1;
    posix_spawn(&pid, cmdName.c_str(), nullptr, nullptr, argv, environ);
#else
    std::string s = p.string();
    std::string cmdName = "xdg-open";
    char* const argv[] = {cmdName.data(), s.data(), nullptr};
    pid_t pid = -1;
    posix_spawnp(&pid, cmdName.c_str(), nullptr, nullptr, argv, environ);
#endif
}

void LauncherApp::onKey(int key, int /*scancode*/, int action, int mods) {
    if (action != GLFW_PRESS && action != GLFW_REPEAT) return;
    if (key == GLFW_KEY_ESCAPE) {
        activeInput_ = 0;
        return;
    }

    auto targetStr = [&]() -> std::string* {
        if (activeInput_ == 1) return &username_;
        if (activeInput_ == 3) return &serverAddr_;
        return nullptr;
    };

    std::string* dst = targetStr();
    if (dst) {
        if (key == GLFW_KEY_BACKSPACE && !dst->empty()) {
            // Pop UTF-8 character safely
            while (!dst->empty() && (static_cast<uint8_t>(dst->back()) & 0xC0) == 0x80) dst->pop_back();
            if (!dst->empty()) dst->pop_back();
            return;
        }
        bool pasteMod = (mods & (GLFW_MOD_CONTROL | GLFW_MOD_SUPER)) != 0;
        if (key == GLFW_KEY_V && pasteMod) {
            if (const char* clip = glfwGetClipboardString(window_)) {
                std::string cp(clip);
                for (char c : cp) {
                    if (c >= 32 && dst->size() < 48) dst->push_back(c);
                }
            }
            return;
        }
        if (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) {
            activeInput_ = 0;
            saveConfig();
            return;
        }
    }

    if (activeInput_ == 0 && (key == GLFW_KEY_ENTER || key == GLFW_KEY_KP_ENTER) && activeTab_ == Tab::Play) {
        launchGame(false);
    }
}

void LauncherApp::onChar(unsigned int codepoint) {
    if (codepoint < 32 || codepoint > 126) return;
    if (activeInput_ == 1 && username_.size() < 16) {
        char ch = static_cast<char>(codepoint);
        if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '_') {
            username_.push_back(ch);
        }
    } else if (activeInput_ == 3 && serverAddr_.size() < 48) {
        serverAddr_.push_back(static_cast<char>(codepoint));
    }
}

void LauncherApp::onMouseButton(int button, int action, int /*mods*/) {
    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS) {
        leftClicked_ = true;
    }
}

void LauncherApp::onCursorPos(double x, double y) {
    mouseX_ = x;
    mouseY_ = y;
}

void LauncherApp::onScroll(double /*xo*/, double yo) {
    if (activeTab_ == Tab::News) {
        newsScroll_ = std::clamp(newsScroll_ - static_cast<float>(yo) * 28.0f, 0.0f, 260.0f);
    }
}

void LauncherApp::pushRect(float x, float y, float w, float h, const glm::vec4& col) {
    UiVert v0{x, y, col.r, col.g, col.b, col.a};
    UiVert v1{x + w, y, col.r, col.g, col.b, col.a};
    UiVert v2{x + w, y + h, col.r, col.g, col.b, col.a};
    UiVert v3{x, y + h, col.r, col.g, col.b, col.a};
    batch_.push_back(v0); batch_.push_back(v1); batch_.push_back(v2);
    batch_.push_back(v0); batch_.push_back(v2); batch_.push_back(v3);
}

void LauncherApp::pushOutline(float x, float y, float w, float h, float t, const glm::vec4& col) {
    pushRect(x, y, w, t, col);
    pushRect(x, y + h - t, w, t, col);
    pushRect(x, y + t, t, h - 2.0f * t, col);
    pushRect(x + w - t, y + t, t, h - 2.0f * t, col);
}

void LauncherApp::pushBevelBox(float x, float y, float w, float h, const glm::vec4& fill,
                                const glm::vec4& hi, const glm::vec4& lo, float border) {
    pushRect(x, y, w, h, fill);
    pushRect(x, y, w, border, hi);
    pushRect(x, y, border, h, hi);
    pushRect(x, y + h - border, w, border, lo);
    pushRect(x + w - border, y, border, h, lo);
}

void LauncherApp::pushVoxelEmblem(float x, float y, float size) {
    float p = size / 8.0f;
    // Soil base
    pushRect(x, y, size, size, {0.38f, 0.25f, 0.16f, 1.0f});
    // Grass top band
    pushRect(x, y, size, p * 2.5f, {0.26f, 0.72f, 0.29f, 1.0f});
    pushRect(x, y, size, p * 0.7f, {0.42f, 0.86f, 0.44f, 1.0f});
    // Bold 'C' voxel badge
    glm::vec4 white(0.95f, 0.99f, 0.95f, 1.0f);
    pushRect(x + p * 2.0f, y + p * 2.0f, p * 4.0f, p * 1.0f, white);
    pushRect(x + p * 2.0f, y + p * 2.0f, p * 1.1f, p * 4.0f, white);
    pushRect(x + p * 2.0f, y + p * 5.0f, p * 4.0f, p * 1.0f, white);
    pushOutline(x, y, size, size, 2.0f, {0.06f, 0.08f, 0.07f, 1.0f});
}

float LauncherApp::measureText(const std::string& s, float scale) const {
    int count = 0;
    size_t i = 0;
    while (i < s.size()) {
        launcher::decodeUtf8(s, i);
        ++count;
    }
    return count > 0 ? static_cast<float>(count) * 6.0f * scale - scale : 0.0f;
}

void LauncherApp::pushText(float x, float y, const std::string& s, float scale, const glm::vec4& col, bool shadow) {
    float curX = x;
    size_t i = 0;
    while (i < s.size()) {
        uint32_t cp = launcher::decodeUtf8(s, i);
        auto rows = launcher::getGlyph5x7(cp);
        if (shadow) {
            glm::vec4 sh(col.r * 0.18f, col.g * 0.18f, col.b * 0.18f, col.a * 0.85f);
            for (int r = 0; r < 7; ++r) {
                for (int c = 0; c < 5; ++c) {
                    if (rows[static_cast<size_t>(r)] & (1u << (4 - c))) {
                        pushRect(curX + (c + 0.8f) * scale, y + (r + 0.8f) * scale, scale, scale, sh);
                    }
                }
            }
        }
        for (int r = 0; r < 7; ++r) {
            for (int c = 0; c < 5; ++c) {
                if (rows[static_cast<size_t>(r)] & (1u << (4 - c))) {
                    pushRect(curX + c * scale, y + r * scale, scale, scale, col);
                }
            }
        }
        curX += 6.0f * scale;
    }
}

void LauncherApp::flushBatch(const glm::mat4& ortho) {
    if (batch_.empty()) return;
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    uiShader_.use();
    uiShader_.setMat4("uOrtho", ortho);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(batch_.size() * sizeof(UiVert)), batch_.data(), GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(batch_.size()));
    glBindVertexArray(0);
    batch_.clear();
}

bool LauncherApp::drawButton(const Rect& r, const std::string& label, const glm::vec4& baseCol,
                             const glm::vec4& hoverCol, bool enabled, float fontScale) {
    bool hov = enabled && r.contains(static_cast<float>(mouseX_), static_cast<float>(mouseY_));
    glm::vec4 fill = !enabled ? glm::vec4(0.24f, 0.25f, 0.27f, 1.0f) : (hov ? hoverCol : baseCol);
    glm::vec4 hi = glm::vec4(std::min(1.0f, fill.r + 0.16f), std::min(1.0f, fill.g + 0.16f), std::min(1.0f, fill.b + 0.16f), 1.0f);
    glm::vec4 lo = glm::vec4(fill.r * 0.55f, fill.g * 0.55f, fill.b * 0.55f, 1.0f);
    pushBevelBox(r.x, r.y, r.w, r.h, fill, hi, lo, 2.0f);
    pushOutline(r.x - 1.0f, r.y - 1.0f, r.w + 2.0f, r.h + 2.0f, 1.0f, {0.06f, 0.07f, 0.08f, 1.0f});

    float tw = measureText(label, fontScale);
    float th = 7.0f * fontScale;
    glm::vec4 txtCol = enabled ? glm::vec4(0.97f, 0.99f, 0.97f, 1.0f) : glm::vec4(0.55f, 0.57f, 0.60f, 1.0f);
    pushText(r.x + (r.w - tw) * 0.5f, r.y + (r.h - th) * 0.5f, label, fontScale, txtCol, true);
    return hov && leftClicked_;
}

void LauncherApp::drawTextField(const Rect& r, const std::string& label, const std::string& value, int fieldId) {
    pushText(r.x, r.y - 18.0f, label, 1.8f, {0.74f, 0.78f, 0.84f, 1.0f}, true);
    bool active = (activeInput_ == fieldId);
    bool hov = r.contains(static_cast<float>(mouseX_), static_cast<float>(mouseY_));
    if (leftClicked_ && hov) activeInput_ = fieldId;
    else if (leftClicked_ && !hov && active) activeInput_ = 0;

    pushRect(r.x, r.y, r.w, r.h, {0.09f, 0.10f, 0.12f, 1.0f});
    pushOutline(r.x, r.y, r.w, r.h, 2.0f, active ? glm::vec4(0.24f, 0.78f, 0.36f, 1.0f) : glm::vec4(0.25f, 0.27f, 0.31f, 1.0f));
    std::string shown = value;
    if (active && static_cast<int>(animTime_ * 2.2f) % 2 == 0) shown.push_back('_');
    pushText(r.x + 10.0f, r.y + (r.h - 14.0f) * 0.5f, shown, 2.0f, {0.93f, 0.96f, 0.98f, 1.0f}, false);
}

void LauncherApp::renderFrame() {
    glViewport(0, 0, fbW_, fbH_);
    glClearColor(0.11f, 0.12f, 0.14f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    batch_.clear();

    const float W = static_cast<float>(winW_);
    const float H = static_cast<float>(winH_);
    const float sideW = 224.0f;

    // 1. Sidebar navigation rail
    pushRect(0.0f, 0.0f, sideW, H, {0.14f, 0.15f, 0.18f, 1.0f});
    pushRect(sideW - 2.0f, 0.0f, 2.0f, H, {0.07f, 0.08f, 0.09f, 1.0f});

    pushVoxelEmblem(20.0f, 22.0f, 44.0f);
    pushText(76.0f, 26.0f, "C LAUNCHER", 2.1f, {0.96f, 0.98f, 0.96f, 1.0f}, true);
    pushText(76.0f, 48.0f, "MinecraftXtra", 1.45f, {0.46f, 0.86f, 0.50f, 1.0f}, true);

    static const char* kTabLabels[5] = {"Jugar", "Mundos", "Recursos", "Ajustes", "Novedades"};
    for (int i = 0; i < 5; ++i) {
        Rect tr{14.0f, 94.0f + static_cast<float>(i) * 50.0f, sideW - 28.0f, 42.0f};
        bool sel = (static_cast<int>(activeTab_) == i);
        bool hov = tr.contains(static_cast<float>(mouseX_), static_cast<float>(mouseY_));
        glm::vec4 bg = sel ? glm::vec4(0.22f, 0.36f, 0.24f, 1.0f) : (hov ? glm::vec4(0.20f, 0.22f, 0.26f, 1.0f) : glm::vec4(0.16f, 0.17f, 0.20f, 1.0f));
        pushRect(tr.x, tr.y, tr.w, tr.h, bg);
        if (sel) pushRect(tr.x, tr.y, 4.0f, tr.h, {0.28f, 0.85f, 0.38f, 1.0f});
        pushText(tr.x + 18.0f, tr.y + 13.0f, kTabLabels[i], 2.0f,
                 sel ? glm::vec4(1.0f) : glm::vec4(0.78f, 0.81f, 0.86f, 1.0f), true);
        if (hov && leftClicked_) {
            activeTab_ = static_cast<Tab>(i);
            activeInput_ = 0;
        }
    }

    // Sidebar status card + Quick Folder
    pushRect(14.0f, H - 118.0f, sideW - 28.0f, 48.0f, {0.10f, 0.11f, 0.13f, 1.0f});
    pushText(24.0f, H - 108.0f, "Estado de Recursos:", 1.4f, {0.65f, 0.68f, 0.74f, 1.0f}, false);
    pushText(24.0f, H - 90.0f, resSummary_.valid ? "LISTOS PARA JUGAR" : "SIN EXTRAER", 1.5f,
             resSummary_.valid ? glm::vec4(0.35f, 0.88f, 0.42f, 1.0f) : glm::vec4(0.95f, 0.72f, 0.26f, 1.0f), false);

    if (drawButton({14.0f, H - 58.0f, sideW - 28.0f, 38.0f}, "Abrir Datos",
                   {0.22f, 0.24f, 0.28f, 1.0f}, {0.29f, 0.32f, 0.37f, 1.0f}, true, 1.8f)) {
        openFolderNative(dataDir_);
    }

    // 2. Main content canvas
    const float mx = sideW;
    const float mw = W - sideW;

    // Animated Voxel Hero Banner at top
    const float bannerH = 196.0f;
    pushRect(mx, 0.0f, mw, bannerH, {0.10f, 0.18f, 0.30f, 1.0f});
    pushRect(mx, 44.0f, mw, 76.0f, {0.16f, 0.28f, 0.44f, 0.8f});
    pushRect(mx, 108.0f, mw, 52.0f, {0.24f, 0.41f, 0.56f, 0.65f});
    // Twinkling stars in top sky
    for (int s = 0; s < 18; ++s) {
        float sx = mx + 28.0f + std::fmod(static_cast<float>(s * 137 + 41), mw - 56.0f);
        float sy = 14.0f + static_cast<float>((s * 53) % 72);
        float tw = 0.5f + 0.5f * std::sin(animTime_ * 2.4f + static_cast<float>(s));
        pushRect(sx, sy, 3.0f, 3.0f, {0.92f, 0.96f, 1.0f, tw * 0.85f});
    }
    // Procedural voxel hills + grass ridge along bottom of banner
    const int cols = static_cast<int>(mw / 20.0f) + 2;
    for (int i = 0; i < cols; ++i) {
        float bx = mx + static_cast<float>(i) * 20.0f;
        float h = 28.0f + 18.0f * std::sin(static_cast<float>(i) * 0.38f + animTime_ * 0.15f);
        float by = bannerH - h;
        pushRect(bx, by + 6.0f, 20.0f, h - 6.0f, {0.36f, 0.25f, 0.16f, 1.0f});
        pushRect(bx, by, 20.0f, 7.0f, {0.25f, 0.68f, 0.28f, 1.0f});
    }
    pushRect(mx, bannerH - 2.0f, mw, 2.0f, {0.06f, 0.08f, 0.09f, 1.0f});

    pushText(mx + 32.0f, 34.0f, "MINECRAFT XTRA", 4.0f, {0.98f, 0.99f, 0.96f, 1.0f}, true);
    pushText(mx + 34.0f, 74.0f, "Motor Voxel C++20 / OpenGL 4.1", 2.0f, {0.72f, 0.92f, 0.76f, 1.0f}, true);
    pushText(mx + 34.0f, 98.0f, "Lanzador independiente: C Launcher v1.0", 1.7f, {0.82f, 0.86f, 0.92f, 1.0f}, true);

    // Extraction state snapshot
    ExtractionProgress progSnap;
    {
        std::lock_guard<std::mutex> lock(extractMutex_);
        progSnap = extractProg_;
    }

    const float cy = bannerH + 26.0f;

    if (activeTab_ == Tab::Play) {
        // Profile / Quick launch panel
        pushBevelBox(mx + 28.0f, cy, mw - 56.0f, 186.0f,
                     {0.15f, 0.17f, 0.20f, 1.0f}, {0.22f, 0.24f, 0.28f, 1.0f}, {0.09f, 0.10f, 0.12f, 1.0f}, 2.0f);
        pushText(mx + 48.0f, cy + 16.0f, "Perfil de Lanzamiento", 2.2f, {0.95f, 0.97f, 0.98f, 1.0f}, true);

        drawTextField({mx + 48.0f, cy + 68.0f, 230.0f, 36.0f}, "Jugador:", username_, 1);

        pushText(mx + 306.0f, cy + 50.0f, "Tipo de Mundo Inicial:", 1.8f, {0.74f, 0.78f, 0.84f, 1.0f}, true);
        if (drawButton({mx + 306.0f, cy + 68.0f, 240.0f, 36.0f}, worldTypeLabel(worldType_),
                       {0.21f, 0.23f, 0.28f, 1.0f}, {0.28f, 0.31f, 0.37f, 1.0f}, true, 1.8f)) {
            worldType_ = (worldType_ + 1) % 4;
            saveConfig();
        }

        std::string infoLine = resSummary_.valid
            ? ("Recursos listos (" + (resSummary_.sourceVersion.empty() ? "locales" : resSummary_.sourceVersion) +
               " • " + std::to_string(resSummary_.textureFiles) + " texturas, " +
               std::to_string(resSummary_.recipeFiles) + " recetas)")
            : (!detectedVersions_.empty()
                   ? ("Minecraft detectado en tu equipo (" + detectedVersions_.front() + ") - Listo para extraer")
                   : "No se detectaron recursos aun (ve a la pestana Recursos)");
        pushText(mx + 48.0f, cy + 124.0f, infoLine, 1.65f,
                 resSummary_.valid ? glm::vec4(0.55f, 0.92f, 0.60f, 1.0f) : glm::vec4(0.95f, 0.76f, 0.32f, 1.0f), false);

        std::string pathInfo = "Carpeta datos: " + dataDir_.string();
        if (pathInfo.size() > 64) pathInfo = "Carpeta datos: ..." + pathInfo.substr(pathInfo.size() - 48);
        pushText(mx + 48.0f, cy + 150.0f, pathInfo, 1.45f, {0.62f, 0.66f, 0.72f, 1.0f}, false);

        // Quick World Import Strip on Home Screen ("Importa tu mundo Java" & "Importa tu mundo Bedrock")
        const float iy = cy + 196.0f;
        pushBevelBox(mx + 28.0f, iy, mw - 56.0f, 84.0f,
                     {0.14f, 0.16f, 0.20f, 1.0f}, {0.22f, 0.25f, 0.30f, 1.0f}, {0.09f, 0.10f, 0.12f, 1.0f}, 2.0f);
        pushText(mx + 48.0f, iy + 12.0f,
                 "Importa tu mundo (saves: " + std::to_string(importedWorldCount_) +
                 " • Java: " + std::to_string(detectedJavaWorlds_.size()) +
                 " • Bedrock: " + std::to_string(detectedBedrockWorlds_.size()) + ")",
                 1.55f, {0.74f, 0.86f, 0.96f, 1.0f}, true);

        if (drawButton({mx + 48.0f, iy + 36.0f, 222.0f, 38.0f}, "Importa tu mundo Java",
                       {0.18f, 0.42f, 0.62f, 1.0f}, {0.24f, 0.54f, 0.78f, 1.0f}, !progSnap.running, 1.52f)) {
            if (!detectedJavaWorlds_.empty()) {
                activeTab_ = Tab::Worlds;
            } else {
                std::string chosen = pickFolderNative("Selecciona carpeta de mundo Minecraft Java (contiene level.dat)");
                if (!chosen.empty()) startWorldImport(ExternalEdition::Java, chosen);
            }
        }
        if (drawButton({mx + 280.0f, iy + 36.0f, 246.0f, 38.0f}, "Importa tu mundo Bedrock",
                       {0.19f, 0.50f, 0.36f, 1.0f}, {0.25f, 0.64f, 0.46f, 1.0f}, !progSnap.running, 1.50f)) {
            if (!detectedBedrockWorlds_.empty()) {
                activeTab_ = Tab::Worlds;
            } else {
                std::string chosen = pickArchiveNative("Selecciona archivo .mcworld de Bedrock", "mcworld");
                if (chosen.empty()) chosen = pickFolderNative("O selecciona carpeta de mundo Bedrock (db/ + level.dat)");
                if (!chosen.empty()) startWorldImport(ExternalEdition::Bedrock, chosen);
            }
        }
        if (drawButton({mx + 536.0f, iy + 36.0f, 152.0f, 38.0f}, "Ver Mundos",
                       {0.23f, 0.25f, 0.30f, 1.0f}, {0.31f, 0.34f, 0.40f, 1.0f}, true, 1.55f)) {
            activeTab_ = Tab::Worlds;
        }
    } else if (activeTab_ == Tab::Worlds) {
        const float colW = (mw - 70.0f) * 0.5f;
        const float rightX = mx + 28.0f + colW + 14.0f;

        // Left Card: Importa tu Mundo Java
        pushBevelBox(mx + 28.0f, cy, colW, 278.0f,
                     {0.15f, 0.17f, 0.21f, 1.0f}, {0.23f, 0.27f, 0.34f, 1.0f}, {0.09f, 0.10f, 0.12f, 1.0f}, 2.0f);
        pushText(mx + 46.0f, cy + 16.0f, "Importa tu mundo Java", 2.05f, {0.56f, 0.86f, 1.0f, 1.0f}, true);

        std::string jTitle = detectedJavaWorlds_.empty()
            ? "Sin mundos en .minecraft/saves"
            : detectedJavaWorlds_[static_cast<size_t>(selectedJavaWorldIdx_)].displayName;
        if (jTitle.size() > 26) jTitle = jTitle.substr(0, 23) + "...";
        pushText(mx + 46.0f, cy + 52.0f, jTitle, 1.65f,
                 detectedJavaWorlds_.empty() ? glm::vec4(0.95f, 0.72f, 0.35f, 1.0f) : glm::vec4(0.95f, 0.98f, 1.0f, 1.0f), false);

        std::string jMeta = detectedJavaWorlds_.empty()
            ? "Usa Carpeta... o .zip..."
            : ("(" + std::to_string(selectedJavaWorldIdx_ + 1) + "/" + std::to_string(detectedJavaWorlds_.size()) +
               ") Seed: " + std::to_string(detectedJavaWorlds_[static_cast<size_t>(selectedJavaWorldIdx_)].seed));
        if (jMeta.size() > 24) jMeta = jMeta.substr(0, 22) + "..";
        pushText(mx + 46.0f, cy + 80.0f, jMeta, 1.35f, {0.72f, 0.78f, 0.86f, 1.0f}, false);

        if (detectedJavaWorlds_.size() > 1) {
            if (drawButton({mx + 28.0f + colW - 104.0f, cy + 72.0f, 88.0f, 30.0f}, "Cambiar",
                           {0.23f, 0.26f, 0.32f, 1.0f}, {0.31f, 0.35f, 0.43f, 1.0f}, true, 1.45f)) {
                selectedJavaWorldIdx_ = (selectedJavaWorldIdx_ + 1) % static_cast<int>(detectedJavaWorlds_.size());
            }
        }

        if (drawButton({mx + 46.0f, cy + 116.0f, colW - 36.0f, 40.0f}, "Importar Mundo Java",
                       {0.18f, 0.48f, 0.70f, 1.0f}, {0.24f, 0.60f, 0.86f, 1.0f},
                       !progSnap.running && !detectedJavaWorlds_.empty(), 1.6f)) {
            startWorldImport(ExternalEdition::Java, detectedJavaWorlds_[static_cast<size_t>(selectedJavaWorldIdx_)].sourcePath);
        }

        float halfB = (colW - 46.0f) * 0.5f;
        if (drawButton({mx + 46.0f, cy + 168.0f, halfB, 36.0f}, "Carpeta...",
                       {0.22f, 0.24f, 0.29f, 1.0f}, {0.29f, 0.32f, 0.39f, 1.0f}, !progSnap.running, 1.55f)) {
            std::string chosen = pickFolderNative("Selecciona carpeta de mundo Minecraft Java");
            if (!chosen.empty()) startWorldImport(ExternalEdition::Java, chosen);
        }
        if (drawButton({mx + 56.0f + halfB, cy + 168.0f, halfB, 36.0f}, ".zip...",
                       {0.22f, 0.24f, 0.29f, 1.0f}, {0.29f, 0.32f, 0.39f, 1.0f}, !progSnap.running, 1.55f)) {
            std::string chosen = pickArchiveNative("Selecciona ZIP de mundo Minecraft Java", "zip");
            if (!chosen.empty()) startWorldImport(ExternalEdition::Java, chosen);
        }
        pushText(mx + 46.0f, cy + 218.0f, "Terreno .mca, seed, cofres e items.", 1.30f, {0.65f, 0.70f, 0.78f, 1.0f}, false);
        pushText(mx + 46.0f, cy + 240.0f, "Lee tambien mundos puestos en saves/.", 1.30f, {0.58f, 0.85f, 0.64f, 1.0f}, false);

        // Right Card: Importa tu Mundo Bedrock
        pushBevelBox(rightX, cy, colW, 278.0f,
                     {0.15f, 0.17f, 0.21f, 1.0f}, {0.23f, 0.27f, 0.34f, 1.0f}, {0.09f, 0.10f, 0.12f, 1.0f}, 2.0f);
        pushText(rightX + 18.0f, cy + 16.0f, "Importa tu mundo Bedrock", 1.88f, {0.54f, 0.94f, 0.68f, 1.0f}, true);

        std::string bTitle = detectedBedrockWorlds_.empty()
            ? "Sin mundos Bedrock locales"
            : detectedBedrockWorlds_[static_cast<size_t>(selectedBedrockWorldIdx_)].displayName;
        if (bTitle.size() > 26) bTitle = bTitle.substr(0, 23) + "...";
        pushText(rightX + 18.0f, cy + 52.0f, bTitle, 1.65f,
                 detectedBedrockWorlds_.empty() ? glm::vec4(0.95f, 0.72f, 0.35f, 1.0f) : glm::vec4(0.95f, 0.98f, 1.0f, 1.0f), false);

        std::string bMeta = detectedBedrockWorlds_.empty()
            ? "Soporta .mcworld y carpetas db/"
            : ("(" + std::to_string(selectedBedrockWorldIdx_ + 1) + "/" + std::to_string(detectedBedrockWorlds_.size()) +
               ") Seed: " + std::to_string(detectedBedrockWorlds_[static_cast<size_t>(selectedBedrockWorldIdx_)].seed));
        if (bMeta.size() > 29) bMeta = bMeta.substr(0, 27) + "..";
        pushText(rightX + 18.0f, cy + 80.0f, bMeta, 1.35f, {0.72f, 0.78f, 0.86f, 1.0f}, false);

        if (detectedBedrockWorlds_.size() > 1) {
            if (drawButton({rightX + colW - 104.0f, cy + 72.0f, 88.0f, 30.0f}, "Cambiar",
                           {0.23f, 0.26f, 0.32f, 1.0f}, {0.31f, 0.35f, 0.43f, 1.0f}, true, 1.45f)) {
                selectedBedrockWorldIdx_ = (selectedBedrockWorldIdx_ + 1) % static_cast<int>(detectedBedrockWorlds_.size());
            }
        }

        if (drawButton({rightX + 18.0f, cy + 116.0f, colW - 36.0f, 40.0f}, "Importar Mundo Bedrock",
                       {0.19f, 0.56f, 0.34f, 1.0f}, {0.25f, 0.70f, 0.44f, 1.0f},
                       !progSnap.running, 1.6f)) {
            if (!detectedBedrockWorlds_.empty()) {
                startWorldImport(ExternalEdition::Bedrock, detectedBedrockWorlds_[static_cast<size_t>(selectedBedrockWorldIdx_)].sourcePath);
            } else {
                std::string chosen = pickArchiveNative("Selecciona mundo Bedrock (.mcworld)", "mcworld");
                if (!chosen.empty()) startWorldImport(ExternalEdition::Bedrock, chosen);
            }
        }

        if (drawButton({rightX + 18.0f, cy + 168.0f, halfB, 36.0f}, "Carpeta...",
                       {0.22f, 0.24f, 0.29f, 1.0f}, {0.29f, 0.32f, 0.39f, 1.0f}, !progSnap.running, 1.55f)) {
            std::string chosen = pickFolderNative("Selecciona carpeta de mundo Bedrock (db/ + level.dat)");
            if (!chosen.empty()) startWorldImport(ExternalEdition::Bedrock, chosen);
        }
        if (drawButton({rightX + 28.0f + halfB, cy + 168.0f, halfB, 36.0f}, ".mcworld",
                       {0.22f, 0.24f, 0.29f, 1.0f}, {0.29f, 0.32f, 0.39f, 1.0f}, !progSnap.running, 1.55f)) {
            std::string chosen = pickArchiveNative("Selecciona archivo .mcworld", "mcworld");
            if (!chosen.empty()) startWorldImport(ExternalEdition::Bedrock, chosen);
        }

        pushText(rightX + 18.0f, cy + 216.0f, "LevelDB, subchunks, cofres e items.", 1.30f, {0.65f, 0.70f, 0.78f, 1.0f}, false);
        if (drawButton({rightX + 18.0f, cy + 236.0f, colW - 36.0f, 28.0f},
                       "Abrir saves/ (" + std::to_string(importedWorldCount_) + " mundos)",
                       {0.20f, 0.22f, 0.27f, 1.0f}, {0.27f, 0.30f, 0.36f, 1.0f}, true, 1.4f)) {
            openFolderNative(PathUtils::getSavesDir());
        }
    } else if (activeTab_ == Tab::Resources) {
        pushBevelBox(mx + 28.0f, cy, mw - 56.0f, 272.0f,
                     {0.15f, 0.17f, 0.20f, 1.0f}, {0.22f, 0.24f, 0.28f, 1.0f}, {0.09f, 0.10f, 0.12f, 1.0f}, 2.0f);
        pushText(mx + 48.0f, cy + 18.0f, "Instalacion Automatica de Recursos", 2.3f, {0.95f, 0.97f, 0.98f, 1.0f}, true);

        std::string mcDisp = mcSourceDir_.string();
        if (mcDisp.size() > 54) mcDisp = "..." + mcDisp.substr(mcDisp.size() - 51);
        pushText(mx + 48.0f, cy + 56.0f, "Carpeta .minecraft: " + mcDisp, 1.7f, {0.78f, 0.82f, 0.88f, 1.0f}, false);

        std::string verDisp = detectedVersions_.empty()
            ? "Ninguna version detectada"
            : ("Version: " + detectedVersions_[static_cast<size_t>(selectedVersionIdx_)] +
               " (" + std::to_string(detectedVersions_.size()) + " disp.)");
        pushText(mx + 48.0f, cy + 84.0f, verDisp, 1.7f,
                 detectedVersions_.empty() ? glm::vec4(0.95f, 0.66f, 0.34f, 1.0f) : glm::vec4(0.56f, 0.92f, 0.62f, 1.0f), false);

        if (!detectedVersions_.empty() && detectedVersions_.size() > 1) {
            if (drawButton({mw + mx - 134.0f, cy + 78.0f, 86.0f, 30.0f}, "Cambiar",
                           {0.24f, 0.26f, 0.32f, 1.0f}, {0.32f, 0.35f, 0.42f, 1.0f}, true, 1.6f)) {
                selectedVersionIdx_ = (selectedVersionIdx_ + 1) % static_cast<int>(detectedVersions_.size());
            }
        }

        if (drawButton({mx + 48.0f, cy + 124.0f, 200.0f, 40.0f}, "Elegir .minecraft...",
                       {0.24f, 0.26f, 0.31f, 1.0f}, {0.32f, 0.35f, 0.42f, 1.0f}, !progSnap.running, 1.8f)) {
            std::string chosen = pickFolderNative("Selecciona carpeta minecraft (.minecraft)");
            if (!chosen.empty()) {
                mcSourceDir_ = std::filesystem::path(chosen);
                refreshDiscovery();
                saveConfig();
                statusBanner_ = detectedVersions_.empty() ? "No se hallo carpeta versions/" : "Instalacion detectada: " + detectedVersions_.front();
                statusIsError_ = detectedVersions_.empty();
            }
        }

        if (drawButton({mx + 262.0f, cy + 124.0f, 210.0f, 40.0f}, "Extraer Recursos",
                       {0.20f, 0.56f, 0.25f, 1.0f}, {0.26f, 0.68f, 0.32f, 1.0f}, !progSnap.running && !detectedVersions_.empty(), 1.8f)) {
            startExtraction(false);
        }

        if (drawButton({mx + 486.0f, cy + 124.0f, 216.0f, 40.0f}, "Importar resources...",
                       {0.24f, 0.26f, 0.31f, 1.0f}, {0.32f, 0.35f, 0.42f, 1.0f}, !progSnap.running, 1.7f)) {
            startImportFolder();
        }

        if (drawButton({mx + 48.0f, cy + 186.0f, 200.0f, 38.0f}, "Abrir Mundos (saves)",
                       {0.20f, 0.22f, 0.27f, 1.0f}, {0.27f, 0.30f, 0.36f, 1.0f}, true, 1.7f)) {
            openFolderNative(PathUtils::getSavesDir());
        }
        if (drawButton({mx + 262.0f, cy + 186.0f, 210.0f, 38.0f}, "Abrir Mods (mods)",
                       {0.20f, 0.22f, 0.27f, 1.0f}, {0.27f, 0.30f, 0.36f, 1.0f}, true, 1.7f)) {
            openFolderNative(PathUtils::getModsDir());
        }
        if (drawButton({mx + 486.0f, cy + 186.0f, 216.0f, 38.0f}, "Reescanear",
                       {0.20f, 0.22f, 0.27f, 1.0f}, {0.27f, 0.30f, 0.36f, 1.0f}, !progSnap.running, 1.7f)) {
            refreshDiscovery();
        }

        std::string rDisp = "Destino resources: " + resourcesDir_.string();
        if (rDisp.size() > 68) rDisp = "Destino resources: ..." + rDisp.substr(rDisp.size() - 50);
        pushText(mx + 48.0f, cy + 240.0f, rDisp, 1.5f, {0.64f, 0.68f, 0.75f, 1.0f}, false);
    } else if (activeTab_ == Tab::Settings) {
        pushBevelBox(mx + 28.0f, cy, mw - 56.0f, 272.0f,
                     {0.15f, 0.17f, 0.20f, 1.0f}, {0.22f, 0.24f, 0.28f, 1.0f}, {0.09f, 0.10f, 0.12f, 1.0f}, 2.0f);
        pushText(mx + 48.0f, cy + 18.0f, "Ajustes del Juego", 2.3f, {0.95f, 0.97f, 0.98f, 1.0f}, true);

        drawTextField({mx + 48.0f, cy + 74.0f, 240.0f, 38.0f}, "Nombre en Multijugador:", username_, 1);
        drawTextField({mx + 318.0f, cy + 74.0f, 280.0f, 38.0f}, "Servidor Auto (opcional host:puerto):", serverAddr_, 3);

        // Render distance controls
        pushText(mx + 48.0f, cy + 136.0f, "Distancia de Renderizado:", 1.8f, {0.74f, 0.78f, 0.84f, 1.0f}, true);
        if (drawButton({mx + 48.0f, cy + 158.0f, 40.0f, 36.0f}, "-",
                       {0.23f, 0.25f, 0.30f, 1.0f}, {0.31f, 0.34f, 0.40f, 1.0f}, renderDistance_ > 4, 2.2f)) {
            renderDistance_ = std::max(4, renderDistance_ - 2);
            saveConfig();
        }
        pushRect(mx + 94.0f, cy + 158.0f, 118.0f, 36.0f, {0.10f, 0.11f, 0.13f, 1.0f});
        std::string rdTxt = std::to_string(renderDistance_) + " chunks";
        pushText(mx + 153.0f - measureText(rdTxt, 1.8f) * 0.5f, cy + 169.0f, rdTxt, 1.8f, {0.94f, 0.96f, 0.98f, 1.0f}, false);
        if (drawButton({mx + 218.0f, cy + 158.0f, 40.0f, 36.0f}, "+",
                       {0.23f, 0.25f, 0.30f, 1.0f}, {0.31f, 0.34f, 0.40f, 1.0f}, renderDistance_ < 20, 2.2f)) {
            renderDistance_ = std::min(20, renderDistance_ + 2);
            saveConfig();
        }

        if (drawButton({mx + 318.0f, cy + 158.0f, 130.0f, 36.0f}, vsync_ ? "VSync: SI" : "VSync: NO",
                       {0.23f, 0.25f, 0.30f, 1.0f}, {0.31f, 0.34f, 0.40f, 1.0f}, true, 1.8f)) {
            vsync_ = !vsync_;
            saveConfig();
        }
        if (drawButton({mx + 462.0f, cy + 158.0f, 136.0f, 36.0f}, language_ == "es_es" ? "Idioma: ES" : "Idioma: EN",
                       {0.23f, 0.25f, 0.30f, 1.0f}, {0.31f, 0.34f, 0.40f, 1.0f}, true, 1.8f)) {
            language_ = (language_ == "es_es") ? "en_us" : "es_es";
            saveConfig();
        }

        if (drawButton({mx + 48.0f, cy + 216.0f, 240.0f, 38.0f}, "Diagnostico (--test)",
                       {0.24f, 0.24f, 0.30f, 1.0f}, {0.33f, 0.33f, 0.42f, 1.0f}, !gameRunning_ && resSummary_.valid, 1.8f)) {
            launchGame(true);
        }
    } else {
        pushBevelBox(mx + 28.0f, cy, mw - 56.0f, 272.0f,
                     {0.15f, 0.17f, 0.20f, 1.0f}, {0.22f, 0.24f, 0.28f, 1.0f}, {0.09f, 0.10f, 0.12f, 1.0f}, 2.0f);
        pushText(mx + 48.0f, cy + 18.0f, "Novedades de MinecraftXtra 1.0", 2.2f, {0.95f, 0.97f, 0.98f, 1.0f}, true);
        static const char* kNotes[] = {
            "• Mundo 1.18+: 21 biomas, Badlands, Dark Forest, Icebergs y picos alpinos.",
            "• Cuevas 3D: Lush Caves, Dripstone, Geodas de Amatista y acuiferos planos.",
            "• Dimensiones completas: Nether mejorado y End con Ender Dragon y Portal negro.",
            "• Bloques waterlogeables (vallas, escaleras, puertas, algas y corales).",
            "• Supervivencia: +1800 recetas, logros, crafteo, audio SDL3 y Mundo Debug.",
            "• Multijugador Java TCP/zlib compatible con servidores LAN e internacionales."
        };
        float startY = cy + 56.0f - newsScroll_ * 0.2f;
        for (int i = 0; i < 6; ++i) {
            float ny = startY + static_cast<float>(i) * 32.0f;
            if (ny >= cy + 44.0f && ny <= cy + 242.0f) {
                pushText(mx + 48.0f, ny, kNotes[i], 1.65f, {0.82f, 0.86f, 0.90f, 1.0f}, false);
            }
        }
    }

    // 3. Bottom Launcher Footer: Progress bar + Status Banner + Big Green PLAY Button
    const float footY = H - 118.0f;
    pushRect(mx, footY, mw, 118.0f, {0.10f, 0.11f, 0.13f, 1.0f});
    pushRect(mx, footY, mw, 2.0f, {0.06f, 0.07f, 0.08f, 1.0f});

    // Progress Bar
    const float barW = mw - 276.0f;
    const Rect barR{mx + 28.0f, footY + 34.0f, barW, 24.0f};
    pushRect(barR.x, barR.y, barR.w, barR.h, {0.06f, 0.07f, 0.09f, 1.0f});
    float frac = 0.0f;
    if (progSnap.running && progSnap.totalItems > 0) {
        frac = std::clamp(static_cast<float>(progSnap.completedItems) / static_cast<float>(progSnap.totalItems), 0.0f, 1.0f);
    } else if (resSummary_.valid) {
        frac = 1.0f;
    }
    if (frac > 0.0f) {
        pushRect(barR.x + 2.0f, barR.y + 2.0f, (barR.w - 4.0f) * frac, barR.h - 4.0f,
                 progSnap.running ? glm::vec4(0.24f, 0.78f, 0.36f, 1.0f) : glm::vec4(0.18f, 0.52f, 0.25f, 1.0f));
    }
    pushOutline(barR.x, barR.y, barR.w, barR.h, 1.5f, {0.22f, 0.25f, 0.30f, 1.0f});

    std::string footMsg = progSnap.running
        ? (progSnap.phase + " (" + std::to_string(progSnap.completedItems) + "/" + std::to_string(progSnap.totalItems) + ")")
        : (!statusBanner_.empty() ? statusBanner_
                                   : (resSummary_.valid ? "Listo para jugar con C Launcher"
                                                        : "Extrae o selecciona la carpeta resources"));
    glm::vec4 msgCol = statusIsError_ ? glm::vec4(0.96f, 0.44f, 0.40f, 1.0f) : glm::vec4(0.84f, 0.89f, 0.94f, 1.0f);
    if (footMsg.size() > 64) footMsg = footMsg.substr(0, 61) + "...";
    pushText(barR.x, footY + 72.0f, footMsg, 1.65f, msgCol, false);

    // Big Emerald Green Mojang-style PLAY CTA button
    std::string playLabel = gameRunning_
        ? "EJECUTANDO..."
        : (progSnap.running
               ? "EXTRAYENDO..."
               : (resSummary_.valid ? "JUGAR" : (!detectedVersions_.empty() ? "INSTALAR Y JUGAR" : "ELEGIR RECURSOS")));
    float playScale = (playLabel == "JUGAR") ? 2.8f : 1.75f;
    bool canClickPlay = !gameRunning_ && !progSnap.running;
    if (drawButton({mx + mw - 224.0f, footY + 26.0f, 196.0f, 64.0f}, playLabel,
                   {0.16f, 0.62f, 0.24f, 1.0f}, {0.22f, 0.74f, 0.31f, 1.0f}, canClickPlay, playScale)) {
        if (!resSummary_.valid && detectedVersions_.empty()) {
            activeTab_ = Tab::Resources;
            startImportFolder();
        } else {
            launchGame(false);
        }
    }

    glm::mat4 ortho = glm::ortho(0.0f, W, H, 0.0f, -1.0f, 1.0f);
    flushBatch(ortho);
}

} // namespace mc
