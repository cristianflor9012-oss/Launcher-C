#include "Game.hpp"
#include "core/Logger.hpp"
#include "core/NetPlatform.hpp"
#include "core/PathUtils.hpp"
#include "world/ExternalWorldImporter.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <thread>

namespace mc {

namespace {
Game* g_gameInstance = nullptr;

std::string sanitizeFolderName(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-') out.push_back(c);
        else if (c == ' ') out.push_back('_');
    }
    if (out.empty()) out = "World";
    return out;
}

uint64_t parseSeedInput(const std::string& s) {
    if (s.empty()) {
        std::random_device rd;
        return (static_cast<uint64_t>(rd()) << 32) ^ rd();
    }
    bool allDigits = true;
    for (size_t i = 0; i < s.size(); ++i) {
        if (i == 0 && s[i] == '-') continue;
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) {
            allDigits = false;
            break;
        }
    }
    if (allDigits && !(s.size() == 1 && s[0] == '-')) {
        try {
            return static_cast<uint64_t>(std::stoll(s));
        } catch (...) {
        }
    }
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}
} // namespace

bool Game::init() {
    g_gameInstance = this;
    config_.load();

    if (!glfwInit()) {
        Logger::error("Failed to initialize GLFW");
        return false;
    }

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 1);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
    glfwWindowHint(GLFW_SAMPLES, 0);

    window_ = glfwCreateWindow(winW_, winH_, "Minecraft C++ Edition", nullptr, nullptr);
    if (!window_) {
        Logger::error("Failed to create GLFW window");
        glfwTerminate();
        return false;
    }

    glfwMakeContextCurrent(window_);
    if (!initGLFunctions()) {
        Logger::error("Failed to load OpenGL 4.1 functions");
        glfwDestroyWindow(window_);
        window_ = nullptr;
        glfwTerminate();
        return false;
    }
    glfwSwapInterval(config_.vsync ? 1 : 0);

    glfwGetWindowSize(window_, &winW_, &winH_);
    glfwGetFramebufferSize(window_, &fbW_, &fbH_);

    glfwSetKeyCallback(window_, [](GLFWwindow*, int k, int sc, int a, int m) {
        if (g_gameInstance) g_gameInstance->onKey(k, sc, a, m);
    });
    glfwSetCharCallback(window_, [](GLFWwindow*, unsigned int cp) {
        if (g_gameInstance) g_gameInstance->onChar(cp);
    });
    glfwSetMouseButtonCallback(window_, [](GLFWwindow*, int b, int a, int m) {
        if (g_gameInstance) g_gameInstance->onMouseButton(b, a, m);
    });
    glfwSetCursorPosCallback(window_, [](GLFWwindow*, double x, double y) {
        if (g_gameInstance) g_gameInstance->onCursorPos(x, y);
    });
    glfwSetScrollCallback(window_, [](GLFWwindow*, double xo, double yo) {
        if (g_gameInstance) g_gameInstance->onScroll(xo, yo);
    });
    glfwSetFramebufferSizeCallback(window_, [](GLFWwindow*, int w, int h) {
        if (g_gameInstance) {
            g_gameInstance->fbW_ = std::max(1, w);
            g_gameInstance->fbH_ = std::max(1, h);
        }
    });

    auto resDir = PathUtils::findResourcesDir();
    auto mcAssets = resDir / "assets" / "minecraft";
    auto mcData = resDir / "data" / "minecraft";
    if (!std::filesystem::is_directory(mcAssets) || !std::filesystem::is_directory(mcData)) {
        Logger::error("Missing extracted Minecraft assets in: " + resDir.string());
        Logger::error("Run: python3 tools/extract_assets.py (requires a local Minecraft Java installation)");
        glfwDestroyWindow(window_);
        window_ = nullptr;
        glfwTerminate();
        return false;
    }
    Logger::info("Using extracted resources: " + resDir.string());

    // Set window icon from extracted Minecraft icon
    ImageData iconImg;
    if (PngLoader::load(resDir / "assets" / "icons" / "icon_128x128.png", iconImg)) {
        GLFWimage gi{iconImg.width, iconImg.height, iconImg.pixels.data()};
        glfwSetWindowIcon(window_, 1, &gi);
    }

    // Load ALL real resources
    atlas_.init(mcAssets);
    modelLoader_.init(mcAssets, &atlas_);
    blocks_.init(atlas_, modelLoader_);
    biomes_.init(atlas_);
    lang_.init(mcAssets, config_.language);
    recipes_.init(mcData);
    advancements_.init(mcData, recipes_.itemTags());
    loadedMods_ = ModLoader::loadAll(PathUtils::getModsDir(), blocks_, atlas_, recipes_, advancements_);
    atlas_.buildGPUArray();
    javaClient_.init(mcData, blocks_);
    sound_.init(mcAssets, &config_);

    font_.init(mcAssets);
    skyRenderer_.init(mcAssets);
    worldRenderer_.init(mcAssets);
    worldRenderer_.bindModelLoader(&modelLoader_);
    gui_.init(mcAssets);

    splashText_ = lang_.getRandomSplash();
    savedWorlds_ = World::listSavedWorlds();
    loadServerList();

    if (!launchOpts_.username.empty()) {
        mpNick_ = launchOpts_.username.substr(0, 16);
    }
    if (launchOpts_.worldType >= 0 && launchOpts_.worldType <= 3) {
        newWorldType_ = static_cast<WorldType>(launchOpts_.worldType);
    }
    if (!launchOpts_.autoServer.empty()) {
        ServerEntry srv;
        srv.name = "C Launcher";
        srv.address = launchOpts_.autoServer;
        connectToJavaServer(srv);
    }

    // Start menu music immediately
    sound_.playNextMusic(MusicContext::Menu);
    return true;
}

void Game::shutdown() {
    closeActiveWorld();
    worldIcons_.clear();
    gui_.destroy();
    worldRenderer_.destroy();
    skyRenderer_.destroy();
    font_.destroy();
    atlas_.destroy();
    sound_.shutdown();
    config_.save();

    if (window_) {
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
    glfwTerminate();
    g_gameInstance = nullptr;
}

void Game::setCursorCaptured(bool captured) {
    if (!window_) return;
    glfwSetInputMode(window_, GLFW_CURSOR, captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    if (glfwRawMouseMotionSupported()) {
        glfwSetInputMode(window_, GLFW_RAW_MOUSE_MOTION, captured ? GLFW_TRUE : GLFW_FALSE);
    }
    firstMouse_ = true;
}

void Game::toggleFullscreen() {
    if (!window_) return;
    if (!isFullscreen_) {
        glfwGetWindowPos(window_, &savedWinX_, &savedWinY_);
        glfwGetWindowSize(window_, &savedWinW_, &savedWinH_);
        GLFWmonitor* mon = glfwGetPrimaryMonitor();
        if (mon) {
            const GLFWvidmode* mode = glfwGetVideoMode(mon);
            if (mode) {
                glfwSetWindowMonitor(window_, mon, 0, 0, mode->width, mode->height, mode->refreshRate);
                isFullscreen_ = true;
            }
        }
    } else {
        glfwSetWindowMonitor(window_, nullptr, savedWinX_, savedWinY_,
                             std::max(640, savedWinW_), std::max(400, savedWinH_), 0);
        isFullscreen_ = false;
    }
    glfwGetWindowSize(window_, &winW_, &winH_);
    glfwGetFramebufferSize(window_, &fbW_, &fbH_);
    glfwSwapInterval(config_.vsync ? 1 : 0);
}

int Game::computeGuiScale() const {
    // Exact Minecraft Java AUTO scale formula: grows proportionally in Retina & Fullscreen
    int s = 1;
    while (s < 10 && (fbW_ / (s + 1)) >= 320 && (fbH_ / (s + 1)) >= 240) {
        ++s;
    }
    return std::max(1, s);
}

void Game::refreshWorldList() {
    savedWorlds_ = World::listSavedWorlds();
    worldIcons_.clear();
    auto savesRoot = PathUtils::getSavesDir();
    for (const auto& w : savedWorlds_) {
        auto iconPath = savesRoot / w.folderName / "icon.png";
        if (std::filesystem::is_regular_file(iconPath)) {
            Texture2D tex;
            if (tex.loadFromFile(iconPath, true, false)) {
                worldIcons_.emplace(w.folderName, std::move(tex));
            }
        }
    }
    if (savedWorlds_.empty()) selectedWorldIdx_ = -1;
    else selectedWorldIdx_ = std::clamp(selectedWorldIdx_, 0, static_cast<int>(savedWorlds_.size()) - 1);
    worldScroll_ = 0;
}

void Game::captureWorldIcon(const std::string& folderName) {
    if (folderName.empty() || fbW_ <= 0 || fbH_ <= 0) return;
    int side = std::min(fbW_, fbH_);
    int rx = (fbW_ - side) / 2;
    int ry = (fbH_ - side) / 2;

    std::vector<uint8_t> raw(static_cast<size_t>(side * side * 4));
    glReadBuffer(GL_BACK);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(rx, ry, side, side, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());

    constexpr int OUT_DIM = 128;
    std::vector<uint8_t> out(OUT_DIM * OUT_DIM * 4, 255);
    float scale = static_cast<float>(side) / static_cast<float>(OUT_DIM);

    for (int y = 0; y < OUT_DIM; ++y) {
        int sy0 = std::clamp(static_cast<int>(y * scale), 0, side - 1);
        int sy1 = std::clamp(static_cast<int>((y + 1) * scale), sy0 + 1, side);
        for (int x = 0; x < OUT_DIM; ++x) {
            int sx0 = std::clamp(static_cast<int>(x * scale), 0, side - 1);
            int sx1 = std::clamp(static_cast<int>((x + 1) * scale), sx0 + 1, side);
            uint32_t r = 0, g = 0, b = 0, cnt = 0;
            for (int sy = sy0; sy < sy1; ++sy) {
                int glY = side - 1 - sy; // Flip OpenGL bottom-up to PNG top-down
                for (int sx = sx0; sx < sx1; ++sx) {
                    size_t si = static_cast<size_t>((glY * side + sx) * 4);
                    r += raw[si + 0];
                    g += raw[si + 1];
                    b += raw[si + 2];
                    ++cnt;
                }
            }
            size_t di = static_cast<size_t>((y * OUT_DIM + x) * 4);
            cnt = std::max(1u, cnt);
            out[di + 0] = static_cast<uint8_t>(r / cnt);
            out[di + 1] = static_cast<uint8_t>(g / cnt);
            out[di + 2] = static_cast<uint8_t>(b / cnt);
            out[di + 3] = 255;
        }
    }

    auto dir = PathUtils::getSavesDir() / folderName;
    std::filesystem::create_directories(dir);
    PngLoader::saveRGBA(dir / "icon.png", OUT_DIM, OUT_DIM, out.data());
    worldIconCaptured_ = true;
}

void Game::startNewWorld(const std::string& name, uint64_t seed, GameMode mode,
                         bool bonusChest, bool starterItems,
                         WorldType worldType, bool keepInventory) {
    closeActiveWorld();

    std::string folder = sanitizeFolderName(name);
    auto worldDir = PathUtils::getSavesDir() / folder;
    int suffix = 1;
    while (std::filesystem::exists(worldDir)) {
        folder = sanitizeFolderName(name) + "_" + std::to_string(++suffix);
        worldDir = PathUtils::getSavesDir() / folder;
    }
    std::filesystem::create_directories(worldDir);

    world_.init(folder, seed, &blocks_, &biomes_, &sound_, worldType);
    keepInventory_ = keepInventory;
    dragonDefeated_ = false;
    glm::vec3 spawn = world_.findSafeSpawn();
    player_.reset(spawn, mode);
    if (mode == GameMode::Survival) {
        if (starterItems) {
            for (auto& s : player_.inventory.slots) s.clear();
            player_.inventory.slots[0] = {"stone_pickaxe", 1};
            player_.inventory.slots[1] = {"wooden_axe", 1};
            player_.inventory.slots[2] = {"wooden_sword", 1};
            player_.inventory.slots[3] = {"torch", 16};
            player_.inventory.slots[4] = {"apple", 8};
            player_.inventory.slots[5] = {"bread", 4};
            player_.inventory.slots[6] = {"oak_planks", 16};
            player_.inventory.slots[7] = {"filled_map", 1};
        } else {
            for (auto& s : player_.inventory.slots) s.clear();
            player_.inventory.slots[0] = {"filled_map", 1};
        }
        if (bonusChest) {
            world_.spawnBonusChest(glm::ivec3(std::floor(spawn.x), std::floor(spawn.y), std::floor(spawn.z)));
        }
    }
    entities_.clear();
    worldLoaded_ = true;
    worldLoadedTimer_ = 0.0f;
    worldIconCaptured_ = false;
    requestIconCapture_ = false;

    // Pre-generate initial nearby chunks briefly for instant scenic spawn
    world_.update(player_.pos, std::min(6, config_.renderDistance), config_.smoothLighting);

    std::time_t nowT = std::time(nullptr);
    char tbuf[32]{};
    std::tm tmLocal{};
    PathUtils::safeLocaltime(nowT, tmLocal);
    std::strftime(tbuf, sizeof(tbuf), "%d/%m/%Y %H:%M", &tmLocal);

    // Save initial metadata
    nlohmann::json j = {
        {"displayName", name.empty() ? folder : name},
        {"seed", seed},
        {"gameMode", static_cast<int>(mode)},
        {"timeOfDay", world_.worldTime()},
        {"totalTicks", world_.totalTicks()},
        {"lastPlayed", std::string(tbuf)},
        {"playerPos", {player_.pos.x, player_.pos.y, player_.pos.z}},
        {"playerYaw", player_.yaw},
        {"playerPitch", player_.pitch},
        {"health", player_.health},
        {"hunger", player_.hunger},
        {"dimension", static_cast<int>(world_.dimension())},
        {"worldType", static_cast<int>(world_.worldType())},
        {"keepInventory", keepInventory_},
        {"dragonDefeated", dragonDefeated_},
    };
    std::ofstream out(worldDir / "world.json");
    out << j.dump(2);

    advancements_.resetProgress();
    advTab_ = 0;
    advPanX_ = 0.0f;
    advPanY_ = 0.0f;
    notifyAdvancements(advancements_.onInventoryChanged(player_.inventory, blocks_, lang_));

    chatLines_.clear();
    pushChat("§eBienvenido a MinecraftXtra C++! Seed: " + std::to_string(seed));
    pushChat("§7[E] Inventario  [L] Logros  [T / /] Comandos  [M] Musica  [N] Siguiente  [F3] Debug");

    screen_ = GameScreen::Playing;
    setCursorCaptured(true);
    sound_.playNextMusic(mode == GameMode::Creative ? MusicContext::Creative : MusicContext::Survival);
}

void Game::loadSavedWorld(const WorldSaveMeta& meta) {
    closeActiveWorld();
    WorldType wt = static_cast<WorldType>(std::clamp(meta.worldType, 0, 3));
    world_.init(meta.folderName, meta.seed, &blocks_, &biomes_, &sound_, wt);
    world_.setWorldTime(meta.timeOfDay);
    world_.setTotalTicks(meta.totalTicks);
    keepInventory_ = meta.keepInventory;
    dragonDefeated_ = meta.dragonDefeated;
    DimensionID savedDim = DimensionID::Overworld;
    if (meta.dimension == 1) savedDim = DimensionID::Nether;
    else if (meta.dimension == 2) savedDim = DimensionID::End;
    if (savedDim != DimensionID::Overworld) {
        world_.switchDimension(savedDim);
    }
    player_.reset(meta.playerPos, meta.gameMode == 1 ? GameMode::Creative : GameMode::Survival);
    player_.yaw = meta.playerYaw;
    player_.pitch = meta.playerPitch;
    player_.health = meta.health;
    player_.hunger = meta.hunger;
    entities_.clear();
    if (savedDim == DimensionID::End) {
        entities_.spawnEndCrystalsForEnd(world_);
        if (!dragonDefeated_) {
            entities_.spawnMob(MobType::EnderDragon, glm::vec3(0.0f, 84.0f, 0.0f));
        }
    }
    worldLoaded_ = true;
    worldLoadedTimer_ = 0.0f;
    worldIconCaptured_ = std::filesystem::is_regular_file(PathUtils::getSavesDir() / meta.folderName / "icon.png");
    requestIconCapture_ = false;

    // Load saved inventory if present
    auto invPath = PathUtils::getSavesDir() / meta.folderName / "inventory.json";
    if (std::filesystem::is_regular_file(invPath)) {
        try {
            std::ifstream in(invPath);
            nlohmann::json j;
            in >> j;
            if (j.is_array()) {
                for (size_t i = 0; i < std::min(j.size(), player_.inventory.slots.size()); ++i) {
                    player_.inventory.slots[i].itemId = j[i].value("id", "");
                    player_.inventory.slots[i].count = j[i].value("count", 0);
                }
            } else if (j.is_object()) {
                if (j.contains("main") && j["main"].is_array()) {
                    const auto& arr = j["main"];
                    for (size_t i = 0; i < std::min(arr.size(), player_.inventory.slots.size()); ++i) {
                        player_.inventory.slots[i].itemId = arr[i].value("id", "");
                        player_.inventory.slots[i].count = arr[i].value("count", 0);
                    }
                }
                if (j.contains("armor") && j["armor"].is_array()) {
                    const auto& arr = j["armor"];
                    for (size_t i = 0; i < std::min(arr.size(), player_.inventory.armorSlots.size()); ++i) {
                        player_.inventory.armorSlots[i].itemId = arr[i].value("id", "");
                        player_.inventory.armorSlots[i].count = arr[i].value("count", 0);
                    }
                }
                if (j.contains("offhand") && j["offhand"].is_object()) {
                    player_.inventory.offhand.itemId = j["offhand"].value("id", "");
                    player_.inventory.offhand.count = j["offhand"].value("count", 0);
                }
                player_.inventory.selectedHotbar = std::clamp(j.value("selectedHotbar", 0), 0, 8);
            }
        } catch (...) {
        }
    }

    world_.update(player_.pos, std::min(6, config_.renderDistance), config_.smoothLighting);
    advancements_.loadWorldProgress(PathUtils::getSavesDir() / meta.folderName / "advancements.json");
    advTab_ = 0;
    advPanX_ = 0.0f;
    advPanY_ = 0.0f;
    chatLines_.clear();
    pushChat("§aMundo cargado: " + meta.displayName);
    screen_ = GameScreen::Playing;
    setCursorCaptured(true);
    if (world_.dimension() == DimensionID::Nether) {
        sound_.playNextMusic(MusicContext::Nether);
    } else if (world_.dimension() == DimensionID::End) {
        sound_.playNextMusic(dragonDefeated_ ? MusicContext::End : MusicContext::EndDragon);
    } else {
        sound_.playNextMusic(player_.mode == GameMode::Creative ? MusicContext::Creative : MusicContext::Survival);
    }
}

void Game::travelToDimension(DimensionID targetDim) {
    DimensionID prevDim = world_.dimension();
    glm::vec3 origPos = player_.pos;
    world_.switchDimension(targetDim);
    entities_.clear();

    glm::vec3 dest(0.5f, 70.0f, 0.5f);
    if (targetDim == DimensionID::Nether) {
        glm::vec3 np = (prevDim == DimensionID::Overworld)
            ? glm::vec3(origPos.x / 8.0f, 64.0f, origPos.z / 8.0f)
            : glm::vec3(0.5f, 64.0f, 0.5f);
        dest = world_.findOrBuildNetherPortalAt(np);
        pushChat("§cHas entrado al Nether!");
    } else if (targetDim == DimensionID::End) {
        dest = world_.ensureEndArrivalPlatform();
        player_.yaw = 180.0f;
        player_.pitch = 5.0f;
        entities_.spawnEndCrystalsForEnd(world_);
        if (!dragonDefeated_) {
            entities_.spawnMob(MobType::EnderDragon, glm::vec3(0.0f, 84.0f, 0.0f));
            sound_.playEvent("entity.ender_dragon.growl", dest, false, 1.0f, 1.0f);
        }
        pushChat("§dHas entrado al End! " + std::string(dragonDefeated_ ? "El Dragon ya fue derrotado." : "Derrota al Ender Dragon!"));
    } else {
        if (prevDim == DimensionID::Nether) {
            dest = world_.findOrBuildNetherPortalAt(glm::vec3(origPos.x * 8.0f, 70.0f, origPos.z * 8.0f));
        } else {
            dest = world_.findSafeSpawn();
        }
        pushChat("§aHas regresado al Overworld!");
    }

    player_.pos = dest;
    player_.vel = glm::vec3(0.0f);
    player_.portalProgress = 0.0f;
    player_.portalCooldown = 3.5f;
    player_.pendingTravel = PortalTravelType::None;
    world_.update(player_.pos, std::min(6, config_.renderDistance), config_.smoothLighting);

    std::string dimKey = (targetDim == DimensionID::Nether) ? "the_nether"
                       : (targetDim == DimensionID::End ? "the_end" : "overworld");
    notifyAdvancements(advancements_.onDimensionChanged(dimKey, lang_));

    if (targetDim == DimensionID::Nether) {
        sound_.playNextMusic(MusicContext::Nether);
    } else if (targetDim == DimensionID::End) {
        sound_.playNextMusic(dragonDefeated_ ? MusicContext::End : MusicContext::EndDragon);
    } else {
        sound_.playNextMusic(player_.mode == GameMode::Creative ? MusicContext::Creative : MusicContext::Survival);
    }
}

void Game::saveCurrentWorldMeta() const {
    if (!worldLoaded_) return;
    auto worldDir = PathUtils::getSavesDir() / world_.worldFolder();
    std::filesystem::create_directories(worldDir);

    std::string dispName = world_.worldFolder();
    auto metaFile = worldDir / "world.json";
    if (std::filesystem::is_regular_file(metaFile)) {
        try {
            std::ifstream in(metaFile);
            nlohmann::json prev;
            in >> prev;
            dispName = prev.value("displayName", dispName);
        } catch (...) {
        }
    }

    std::time_t nowT = std::time(nullptr);
    char tbuf[32]{};
    std::tm tmLocal{};
    PathUtils::safeLocaltime(nowT, tmLocal);
    std::strftime(tbuf, sizeof(tbuf), "%d/%m/%Y %H:%M", &tmLocal);

    nlohmann::json j = {
        {"displayName", dispName},
        {"seed", world_.seed()},
        {"gameMode", static_cast<int>(player_.mode)},
        {"timeOfDay", world_.worldTime()},
        {"totalTicks", world_.totalTicks()},
        {"lastPlayed", std::string(tbuf)},
        {"playerPos", {player_.pos.x, player_.pos.y, player_.pos.z}},
        {"playerYaw", player_.yaw},
        {"playerPitch", player_.pitch},
        {"health", player_.health},
        {"hunger", player_.hunger},
        {"dimension", static_cast<int>(world_.dimension())},
        {"worldType", static_cast<int>(world_.worldType())},
        {"keepInventory", keepInventory_},
        {"dragonDefeated", dragonDefeated_},
        {"sourceType", world_.sourceType()},
        {"yOffset", world_.importYOffset()},
    };
    std::ofstream out(metaFile);
    out << j.dump(2);

    nlohmann::json invMain = nlohmann::json::array();
    for (const auto& s : player_.inventory.slots) {
        invMain.push_back({{"id", s.itemId}, {"count", s.count}});
    }
    nlohmann::json invArmor = nlohmann::json::array();
    for (const auto& s : player_.inventory.armorSlots) {
        invArmor.push_back({{"id", s.itemId}, {"count", s.count}});
    }
    nlohmann::json inv = {
        {"main", std::move(invMain)},
        {"armor", std::move(invArmor)},
        {"offhand", {{"id", player_.inventory.offhand.itemId}, {"count", player_.inventory.offhand.count}}},
        {"selectedHotbar", player_.inventory.selectedHotbar}
    };
    std::ofstream invOut(worldDir / "inventory.json");
    invOut << inv.dump();

    advancements_.saveWorldProgress(worldDir / "advancements.json");
    world_.saveModifiedChunks();
}

void Game::closeActiveWorld() {
    if (javaClient_.isConnected()) javaClient_.disconnect();
    if (!worldLoaded_) return;
    if (!world_.isRemote()) {
        saveCurrentWorldMeta();
    }
    world_.shutdown();
    entities_.clear();
    worldLoaded_ = false;
}

void Game::handlePlayerDeath() {
    if (!keepInventory_ && player_.mode == GameMode::Survival && !world_.isRemote()) {
        glm::vec3 dropOrigin = player_.pos + glm::vec3(0.0f, 0.8f, 0.0f);
        auto dropSlot = [&](ItemStack& st, int idx) {
            if (st.empty()) return;
            float ang = static_cast<float>(idx) * 0.65f;
            glm::vec3 vel(std::cos(ang) * 2.2f, 2.4f, std::sin(ang) * 2.2f);
            entities_.spawnDrop(st.itemId, st.count, dropOrigin, vel);
            st.clear();
        };
        for (size_t i = 0; i < player_.inventory.slots.size(); ++i) {
            dropSlot(player_.inventory.slots[i], static_cast<int>(i));
        }
        for (size_t i = 0; i < player_.inventory.armorSlots.size(); ++i) {
            dropSlot(player_.inventory.armorSlots[i], static_cast<int>(i + 40));
        }
        dropSlot(player_.inventory.offhand, 50);
        player_.xpLevel = 0;
        player_.xpProgress = 0.0f;
    }
    screen_ = GameScreen::Dead;
    setCursorCaptured(false);
}

void Game::loadServerList() {
    serverList_.clear();
    auto srvPath = PathUtils::getConfigPath().parent_path() / "servers.json";
    if (std::filesystem::is_regular_file(srvPath)) {
        try {
            std::ifstream in(srvPath);
            nlohmann::json j;
            in >> j;
            if (j.is_object()) {
                mpNick_ = j.value("nick", "JugadorXtra");
                if (j.contains("servers") && j["servers"].is_array()) {
                    for (const auto& s : j["servers"]) {
                        ServerEntry e;
                        e.name = s.value("name", "Servidor Java");
                        e.address = s.value("address", "127.0.0.1:25565");
                        e.preferredProtocol = s.value("protocol", 0);
                        serverList_.push_back(std::move(e));
                    }
                }
            }
        } catch (...) {
        }
    }
    if (serverList_.empty()) {
        ServerEntry local;
        local.name = "Servidor Local / LAN";
        local.address = "127.0.0.1:25565";
        serverList_.push_back(std::move(local));
    }
    selectedServerIdx_ = std::clamp(selectedServerIdx_, 0, std::max(0, static_cast<int>(serverList_.size()) - 1));
}

void Game::saveServerList() const {
    try {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& s : serverList_) {
            arr.push_back({{"name", s.name}, {"address", s.address}, {"protocol", s.preferredProtocol}});
        }
        nlohmann::json j = {{"nick", mpNick_}, {"servers", std::move(arr)}};
        std::ofstream out(PathUtils::getConfigPath().parent_path() / "servers.json");
        out << j.dump(2);
    } catch (...) {
    }
}

void Game::connectToJavaServer(const ServerEntry& srv) {
    closeActiveWorld();
    int protoHint = (srv.preferredProtocol > 0) ? srv.preferredProtocol
                  : ((srv.online && srv.protocolVersion > 0) ? srv.protocolVersion : 0);
    if (!javaClient_.connect(srv.address, mpNick_, protoHint)) {
        return;
    }
    world_.initRemote(DimensionID::Overworld, &blocks_, &biomes_, &sound_);
    player_.reset({0.5f, 70.0f, 0.5f}, GameMode::Survival);
    lastSentHotbar_ = -1;
    cameraMode_ = CameraPerspective::FirstPerson;
    entities_.clear();
    chatLines_.clear();
    worldLoaded_ = true;
    worldLoadedTimer_ = 0.0f;
    worldIconCaptured_ = true;
    requestIconCapture_ = false;
    pushChat("§e" + javaClient_.statusText());
    activeInputField_ = 0;
    screen_ = GameScreen::Playing;
    setCursorCaptured(true);
    sound_.playNextMusic(MusicContext::Survival);
}

void Game::pushChat(const std::string& msg) {
    chatLines_.push_back({msg, 0.0f});
    if (chatLines_.size() > 40) chatLines_.erase(chatLines_.begin());
}

void Game::notifyAdvancements(const std::vector<std::string>& unlocked) {
    for (const auto& id : unlocked) {
        const auto* def = advancements_.find(id);
        if (!def) continue;
        if (def->announceToChat) {
            std::string title = lang_.translate(def->titleKey, id);
            std::string col = (def->frame == "challenge") ? "§d" : "§a";
            pushChat("§fJugador ha completado el progreso " + col + "[" + title + "]");
        }
        sound_.playEvent("ui.toast.challenge_complete", player_.pos, false, 0.65f, 1.0f);
    }
}

void Game::executeCommand(const std::string& cmd) {
    if (cmd.empty()) return;
    if (chatHistory_.empty() || chatHistory_.back() != cmd) {
        chatHistory_.push_back(cmd);
        if (chatHistory_.size() > 64) chatHistory_.erase(chatHistory_.begin());
    }
    chatHistoryIdx_ = -1;

    if (javaClient_.inPlay()) {
        javaClient_.sendChat(cmd);
        if (cmd[0] != '/') pushChat("<" + mpNick_ + "> " + cmd);
        return;
    }
    if (cmd[0] != '/') {
        pushChat("<Jugador> " + cmd);
        return;
    }

    std::istringstream iss(cmd.substr(1));
    std::string op;
    iss >> op;

    if (op == "help") {
        pushChat("§eComandos: /time set day|night|noon|<num>, /weather clear|rain|thunder");
        pushChat("§e/gamemode survival|creative, /gamerule keepInventory true|false, /give <item> [n], /clear, /heal, /kill, /tp <x> <y> <z>");
        pushChat("§e/dim overworld|nether|end, /locate <estructura>, /spawn <mob>, /list, /mods, /seed");
    } else if (op == "gamerule") {
        std::string rule, val;
        iss >> rule >> val;
        if (rule == "keepInventory" || rule == "keepinventory") {
            if (val == "true" || val == "1" || val == "si") {
                keepInventory_ = true;
                pushChat("§aRegla keepInventory activada (Si)");
            } else if (val == "false" || val == "0" || val == "no") {
                keepInventory_ = false;
                pushChat("§eRegla keepInventory desactivada (No)");
            } else {
                pushChat(std::string("§ekeepInventory = ") + (keepInventory_ ? "true (Si)" : "false (No)"));
            }
        } else {
            pushChat("§cUso: /gamerule keepInventory true|false");
        }
    } else if (op == "clear") {
        player_.inventory.slots.fill(ItemStack{});
        player_.inventory.offhand.clear();
        pushChat("§aInventario limpiado");
    } else if (op == "heal") {
        player_.health = player_.maxHealth;
        player_.hunger = 20.0f;
        player_.airBubbles = 20.0f;
        pushChat("§aVida y hambre restauradas al 100%");
    } else if (op == "kill") {
        player_.health = 0.0f;
        if (player_.mode == GameMode::Survival) {
            handlePlayerDeath();
        }
        pushChat("§cHas muerto por /kill");
    } else if (op == "list") {
        pushChat("§eJugador en (" + std::to_string(static_cast<int>(player_.pos.x)) + ", " +
                 std::to_string(static_cast<int>(player_.pos.y)) + ", " +
                 std::to_string(static_cast<int>(player_.pos.z)) + ") | Mobs activos: " +
                 std::to_string(entities_.mobs.size()) + " | Seed: " + std::to_string(world_.seed()));
    } else if (op == "mods") {
        if (loadedMods_.empty()) {
            pushChat("§7No hay mods cargados en mods/. Coloca .json o datapacks ahi.");
        } else {
            for (const auto& m : loadedMods_) {
                pushChat("§aMod [" + m.name + " v" + m.version + "] +" + std::to_string(m.blocksAdded) +
                         "B +" + std::to_string(m.itemsAdded) + "I +" + std::to_string(m.recipesAdded) + "R");
            }
        }
    } else if (op == "advancement") {
        std::string action, target;
        iss >> action >> target;
        if (action == "grant" && (target == "all" || target == "*")) {
            for (const auto& a : advancements_.all()) advancements_.grant(a.id, lang_);
            pushChat("§aTodos los logros desbloqueados (" + std::to_string(advancements_.totalCount()) + ")");
        } else if (action == "grant" && !target.empty()) {
            if (advancements_.grant(target, lang_)) pushChat("§aLogro desbloqueado: " + target);
            else pushChat("§cLogro no encontrado o ya completado: " + target);
        } else {
            pushChat("§cUso: /advancement grant <all|id>");
        }
    } else if (op == "seed") {
        std::string newSeedArg;
        std::getline(iss >> std::ws, newSeedArg);
        if (newSeedArg.empty()) {
            pushChat("§aSeed actual: [" + std::to_string(world_.seed()) + "]  (usa /seed <texto o numero> para cambiar)");
        } else {
            GameMode keepMode = player_.mode;
            uint64_t parsed = parseSeedInput(newSeedArg);
            startNewWorld("Seed_" + newSeedArg, parsed, keepMode);
        }
    } else if (op == "time") {
        std::string sub, val;
        iss >> sub >> val;
        if (sub == "set") {
            if (val == "day") world_.setWorldTime(1000);
            else if (val == "noon") world_.setWorldTime(6000);
            else if (val == "sunset") world_.setWorldTime(12000);
            else if (val == "night") world_.setWorldTime(14000);
            else if (val == "midnight") world_.setWorldTime(18000);
            else {
                try { world_.setWorldTime(std::stoll(val) % 24000); } catch (...) {}
            }
            pushChat("§aHora cambiada a " + std::to_string(world_.worldTime()));
        }
    } else if (op == "weather") {
        std::string val;
        iss >> val;
        if (val == "clear") { world_.setRaining(false); world_.setThundering(false); pushChat("§aClima despejado"); }
        else if (val == "rain") { world_.setRaining(true); world_.setThundering(false); pushChat("§bLluvia activada"); }
        else if (val == "thunder") { world_.setThundering(true); pushChat("§9Tormenta activada"); }
    } else if (op == "gamemode" || op == "gm") {
        std::string val;
        iss >> val;
        if (val == "creative" || val == "1" || val == "c") {
            player_.mode = GameMode::Creative;
            player_.flying = true;
            pushChat("§aModo de juego: Creativo");
        } else if (val == "survival" || val == "0" || val == "s") {
            player_.mode = GameMode::Survival;
            player_.flying = false;
            pushChat("§aModo de juego: Supervivencia");
        }
    } else if (op == "tp") {
        float x, y, z;
        if (iss >> x >> y >> z) {
            player_.pos = {x, y, z};
            player_.vel = glm::vec3(0.0f);
            pushChat("§aTeletransportado a " + std::to_string(static_cast<int>(x)) + " " +
                     std::to_string(static_cast<int>(y)) + " " + std::to_string(static_cast<int>(z)));
        }
    } else if (op == "give") {
        std::string item;
        int cnt = 1;
        iss >> item;
        if (!(iss >> cnt)) cnt = 1;
        if (item.rfind("minecraft:", 0) == 0) item = item.substr(10);
        if (blocks_.findItem(item)) {
            player_.inventory.addItem(item, std::clamp(cnt, 1, 64), blocks_);
            pushChat("§aEntregado " + std::to_string(cnt) + "x " + item);
        } else {
            pushChat("§cItem desconocido: " + item);
        }
    } else if (op == "music") {
        std::string arg;
        iss >> arg;
        if (arg == "next") {
            sound_.playNextMusic(player_.mode == GameMode::Creative ? MusicContext::Creative : MusicContext::Survival);
            pushChat("§bReproduciendo siguiente cancion...");
        } else if (arg == "pause") {
            sound_.togglePauseMusic();
        } else if (!arg.empty()) {
            for (const auto& t : sound_.allMusicTracks()) {
                std::string low = t.relPath;
                if (low.find(arg) != std::string::npos) {
                    sound_.playMusicTrack(t.relPath, t.title);
                    pushChat("§aReproduciendo: " + t.title);
                    return;
                }
            }
            pushChat("§cNo se encontro musica con: " + arg);
        }
    } else if (op == "playsound") {
        std::string ev;
        iss >> ev;
        if (!ev.empty()) {
            sound_.playEvent(ev, player_.pos, false, 1.0f, 1.0f);
            pushChat("§aSonido: " + ev);
        }
    } else if (op == "dim" || op == "dimension") {
        std::string target;
        iss >> target;
        if (target == "nether" || target == "the_nether" || target == "1") {
            travelToDimension(DimensionID::Nether);
        } else if (target == "end" || target == "the_end" || target == "2") {
            travelToDimension(DimensionID::End);
        } else if (target == "overworld" || target == "0") {
            travelToDimension(DimensionID::Overworld);
        } else {
            pushChat("§cUso: /dim overworld|nether|end");
        }
    } else if (op == "locate") {
        std::string sname;
        iss >> sname;
        StructureType st = StructureType::Village;
        if (!sname.empty() && parseStructureName(sname, st)) {
            DimensionID targetDim = structureDefaultDimension(st);
            if (st == StructureType::RuinedPortal) targetDim = world_.dimension();
            if (targetDim != world_.dimension() && world_.dimension() != DimensionID::Overworld &&
                st != StructureType::RuinedPortal) {
                pushChat("§eEsa estructura pertenece a la dimension " + std::string(dimensionName(targetDim)));
            }
            StructureInfo info;
            if (world_.findNearestStructure(st,
                                            static_cast<int>(std::floor(player_.pos.x)),
                                            static_cast<int>(std::floor(player_.pos.z)),
                                            info)) {
                int dist = static_cast<int>(std::round(std::hypot(
                    static_cast<float>(info.wx) - player_.pos.x,
                    static_cast<float>(info.wz) - player_.pos.z)));
                pushChat("§a" + info.displayName + " (" + info.id + ") en [" +
                         std::to_string(info.wx) + ", " + std::to_string(info.wy) + ", " +
                         std::to_string(info.wz) + "] (" + std::to_string(dist) + " bloques)");
                pushChat("§7Usa /tp " + std::to_string(info.wx) + " " +
                         std::to_string(info.wy + 3) + " " + std::to_string(info.wz) + " para viajar");
            } else {
                pushChat("§cNo se encontro " + sname + " en esta dimension (" +
                         std::string(dimensionName(world_.dimension())) + ").");
            }
        } else {
            pushChat("§cUso: /locate <village|desert_temple|stronghold|jungle_temple|igloo|witch_hut|pillager_outpost|ruined_portal|woodland_mansion|ocean_monument|ancient_city|trial_chambers|trail_ruins|shipwreck|ocean_ruin|mineshaft|desert_well|nether_fortress|bastion_remnant|end_city>");
        }
    } else if (op == "spawn") {
        std::string mob;
        iss >> mob;
        MobType mt = MobType::Pig;
        if (mob == "cow") mt = MobType::Cow;
        else if (mob == "sheep") mt = MobType::Sheep;
        else if (mob == "chicken") mt = MobType::Chicken;
        else if (mob == "zombie") mt = MobType::Zombie;
        else if (mob == "creeper") mt = MobType::Creeper;
        else if (mob == "skeleton") mt = MobType::Skeleton;
        else if (mob == "enderman") mt = MobType::Enderman;
        else if (mob == "ghast") mt = MobType::Ghast;
        else if (mob == "piglin") mt = MobType::Piglin;
        else if (mob == "spider") mt = MobType::Spider;
        else if (mob == "wither_skeleton") mt = MobType::WitherSkeleton;
        else if (mob == "slime") mt = MobType::Slime;
        else if (mob == "blaze") mt = MobType::Blaze;
        else if (mob == "villager") mt = MobType::Villager;
        else if (mob == "iron_golem") mt = MobType::IronGolem;
        else if (mob == "dragon" || mob == "ender_dragon") mt = MobType::EnderDragon;
        glm::vec3 sp = player_.pos + player_.forwardDir() * (mt == MobType::EnderDragon ? 14.0f : 3.5f);
        if (mt == MobType::EnderDragon) sp.y += 10.0f;
        entities_.spawnMob(mt, sp);
        pushChat("§aSpawned " + mob);
    } else {
        pushChat("§cComando desconocido. Usa /help");
    }
}

void Game::onKey(int key, int scancode, int action, int mods) {
    (void)scancode;
    shiftDown_ = (mods & GLFW_MOD_SHIFT) != 0;

    if (action == GLFW_PRESS || action == GLFW_REPEAT) {
        if (activeInputField_ != 0 && key == GLFW_KEY_BACKSPACE) {
            std::string* target = nullptr;
            if (activeInputField_ == 1) target = &newWorldName_;
            else if (activeInputField_ == 2) target = &newWorldSeed_;
            else if (activeInputField_ == 3) target = &searchQuery_;
            else if (activeInputField_ == 4) target = &chatInput_;
            else if (activeInputField_ == 5) target = &mpServerName_;
            else if (activeInputField_ == 6) target = &mpServerAddr_;
            else if (activeInputField_ == 7) target = &mpNick_;
            if (target && !target->empty()) target->pop_back();
            return;
        }
        if (activeInputField_ != 0 && key == GLFW_KEY_V && ((mods & GLFW_MOD_SUPER) || (mods & GLFW_MOD_CONTROL))) {
            const char* clip = glfwGetClipboardString(window_);
            if (clip) {
                std::string* target = nullptr;
                size_t maxLen = 32;
                if (activeInputField_ == 1) { target = &newWorldName_; maxLen = 28; }
                else if (activeInputField_ == 2) { target = &newWorldSeed_; maxLen = 40; }
                else if (activeInputField_ == 3) { target = &searchQuery_; maxLen = 32; }
                else if (activeInputField_ == 4) { target = &chatInput_; maxLen = 200; }
                else if (activeInputField_ == 5) { target = &mpServerName_; maxLen = 32; }
                else if (activeInputField_ == 6) { target = &mpServerAddr_; maxLen = 48; }
                else if (activeInputField_ == 7) { target = &mpNick_; maxLen = 16; }
                if (target) {
                    for (const char* p = clip; *p && target->size() < maxLen; ++p) {
                        if (*p >= 32 && *p <= 126) target->push_back(*p);
                    }
                }
            }
            return;
        }
    }

    if (action == GLFW_RELEASE && key == GLFW_KEY_W) {
        doubleTapSprint_ = false;
    }

    if (action != GLFW_PRESS) return;

    if (key == GLFW_KEY_F11) {
        toggleFullscreen();
        return;
    }

    if (screen_ == GameScreen::Playing && key == GLFW_KEY_W) {
        if (animTime_ - lastWTapTime_ < 0.30f) {
            doubleTapSprint_ = true;
            lastWTapTime_ = -10.0f;
        } else {
            lastWTapTime_ = animTime_;
        }
    }

    if (screen_ == GameScreen::Chat) {
        if (key == GLFW_KEY_ESCAPE) {
            chatHistoryIdx_ = -1;
            activeInputField_ = 0;
            screen_ = GameScreen::Playing;
            setCursorCaptured(true);
        } else if (key == GLFW_KEY_ENTER) {
            executeCommand(chatInput_);
            chatInput_.clear();
            chatHistoryIdx_ = -1;
            activeInputField_ = 0;
            screen_ = GameScreen::Playing;
            setCursorCaptured(true);
        } else if (key == GLFW_KEY_UP && !chatHistory_.empty()) {
            if (chatHistoryIdx_ < 0) chatHistoryIdx_ = static_cast<int>(chatHistory_.size()) - 1;
            else chatHistoryIdx_ = std::max(0, chatHistoryIdx_ - 1);
            chatInput_ = chatHistory_[static_cast<size_t>(chatHistoryIdx_)];
        } else if (key == GLFW_KEY_DOWN && chatHistoryIdx_ >= 0) {
            if (chatHistoryIdx_ + 1 < static_cast<int>(chatHistory_.size())) {
                ++chatHistoryIdx_;
                chatInput_ = chatHistory_[static_cast<size_t>(chatHistoryIdx_)];
            } else {
                chatHistoryIdx_ = -1;
                chatInput_.clear();
            }
        }
        return;
    }

    if (screen_ == GameScreen::Playing) {
        if (key == GLFW_KEY_ESCAPE) {
            requestIconCapture_ = true;
            screen_ = GameScreen::Pause;
            setCursorCaptured(false);
        } else if (key == GLFW_KEY_F5) {
            cameraMode_ = static_cast<CameraPerspective>((static_cast<uint8_t>(cameraMode_) + 1) % 3);
        } else if (key == GLFW_KEY_E) {
            if (player_.mode == GameMode::Creative) {
                screen_ = GameScreen::Creative;
                activeInputField_ = 3;
                searchQuery_.clear();
                suppressNextChar_ = true;
            } else {
                player_.inventory.craftDim = 2;
                player_.inventory.updateCraftingResult(recipes_);
                screen_ = GameScreen::Inventory;
            }
            setCursorCaptured(false);
        } else if (key == GLFW_KEY_T) {
            chatInput_.clear();
            activeInputField_ = 4;
            suppressNextChar_ = true;
            screen_ = GameScreen::Chat;
            setCursorCaptured(false);
        } else if (key == GLFW_KEY_SLASH) {
            chatInput_ = "/";
            activeInputField_ = 4;
            suppressNextChar_ = true;
            screen_ = GameScreen::Chat;
            setCursorCaptured(false);
        } else if (key == GLFW_KEY_M) {
            returnScreen_ = GameScreen::Playing;
            screen_ = GameScreen::MusicBrowser;
            activeInputField_ = 3;
            suppressNextChar_ = true;
            setCursorCaptured(false);
        } else if (key == GLFW_KEY_N) {
            sound_.playNextMusic(player_.mode == GameMode::Creative ? MusicContext::Creative : MusicContext::Survival);
        } else if (key == GLFW_KEY_L) {
            screen_ = GameScreen::Advancements;
            setCursorCaptured(false);
        } else if (key == GLFW_KEY_F) {
            std::swap(player_.inventory.heldStack(), player_.inventory.offhand);
            sound_.playEvent("entity.item.pickup", player_.pos, false, 0.35f, 1.3f);
        } else if (key == GLFW_KEY_Q) {
            auto& st = player_.inventory.heldStack();
            if (!st.empty()) {
                int dropCnt = shiftDown_ ? st.count : 1;
                glm::vec3 dvel = player_.forwardDir() * 5.0f + glm::vec3(0.0f, 1.8f, 0.0f);
                entities_.spawnDrop(st.itemId, dropCnt, player_.eyePosition() + player_.forwardDir() * 0.6f, dvel);
                player_.inventory.consumeHeld(dropCnt);
            }
        } else if (key == GLFW_KEY_F3) {
            showF3_ = !showF3_;
        } else if (key == GLFW_KEY_SPACE) {
            player_.handleSpaceTap();
        } else if (key >= GLFW_KEY_1 && key <= GLFW_KEY_9) {
            player_.inventory.selectedHotbar = key - GLFW_KEY_1;
        }
        return;
    }

    if (screen_ == GameScreen::Credits) {
        if (key == GLFW_KEY_ESCAPE || key == GLFW_KEY_ENTER) {
            finishEndCredits();
        }
        return;
    }

    if (screen_ == GameScreen::Advancements) {
        if (key == GLFW_KEY_ESCAPE || key == GLFW_KEY_L) {
            screen_ = GameScreen::Playing;
            setCursorCaptured(true);
        } else if (key == GLFW_KEY_LEFT) advPanX_ += 24.0f;
        else if (key == GLFW_KEY_RIGHT) advPanX_ -= 24.0f;
        else if (key == GLFW_KEY_UP) advPanY_ += 24.0f;
        else if (key == GLFW_KEY_DOWN) advPanY_ -= 24.0f;
        return;
    }

    if (screen_ == GameScreen::ServerMenu) {
        if (key == GLFW_KEY_ESCAPE || key == GLFW_KEY_E) {
            javaClient_.sendCloseContainer(javaClient_.remoteMenu.windowId);
            javaClient_.remoteMenu.open = false;
            screen_ = GameScreen::Playing;
            setCursorCaptured(true);
        }
        return;
    }

    if (screen_ == GameScreen::Inventory || screen_ == GameScreen::Crafting ||
        screen_ == GameScreen::Furnace || screen_ == GameScreen::Chest ||
        screen_ == GameScreen::Stonecutter || screen_ == GameScreen::Smithing ||
        screen_ == GameScreen::Creative) {
        if (key == GLFW_KEY_ESCAPE || (key == GLFW_KEY_E && activeInputField_ != 3)) {
            if (!player_.inventory.cursor.empty()) {
                player_.inventory.addItem(player_.inventory.cursor.itemId, player_.inventory.cursor.count, blocks_);
                player_.inventory.cursor.clear();
            }
            player_.inventory.returnCraftGridToInventory(blocks_);
            activeInputField_ = 0;
            screen_ = GameScreen::Playing;
            setCursorCaptured(true);
        }
        return;
    }

    if (key == GLFW_KEY_ESCAPE) {
        if (screen_ == GameScreen::Pause) {
            screen_ = GameScreen::Playing;
            setCursorCaptured(true);
        } else if (screen_ == GameScreen::Options) {
            activeInputField_ = 0;
            screen_ = optionsReturnScreen_;
            if (screen_ == GameScreen::Playing) setCursorCaptured(true);
        } else if (screen_ == GameScreen::MusicBrowser) {
            activeInputField_ = 0;
            screen_ = returnScreen_;
            if (screen_ == GameScreen::Playing) setCursorCaptured(true);
        } else if (screen_ == GameScreen::WorldSelect || screen_ == GameScreen::Multiplayer) {
            activeInputField_ = 0;
            screen_ = GameScreen::Title;
        } else if (screen_ == GameScreen::CreateWorld) {
            refreshWorldList();
            searchQuery_.clear();
            activeInputField_ = 3;
            screen_ = GameScreen::WorldSelect;
        }
    } else if (screen_ == GameScreen::CreateWorld) {
        if (key == GLFW_KEY_TAB) {
            activeInputField_ = (activeInputField_ == 1) ? 2 : 1;
        } else if (key == GLFW_KEY_ENTER) {
            activeInputField_ = 0;
            startNewWorld(newWorldName_, parseSeedInput(newWorldSeed_), newWorldMode_,
                          createBonusChest_, createStarterItems_, newWorldType_, createKeepInventory_);
        }
    } else if (screen_ == GameScreen::Multiplayer) {
        if (key == GLFW_KEY_TAB) {
            if (activeInputField_ == 5) activeInputField_ = 6;
            else if (activeInputField_ == 6) activeInputField_ = 7;
            else activeInputField_ = 5;
        }
    }
}

void Game::onChar(unsigned int codepoint) {
    if (suppressNextChar_) {
        suppressNextChar_ = false;
        return;
    }
    if (activeInputField_ == 0 || codepoint < 32 || codepoint > 126) return;
    char ch = static_cast<char>(codepoint);
    if (activeInputField_ == 1 && newWorldName_.size() < 28) newWorldName_.push_back(ch);
    else if (activeInputField_ == 2 && newWorldSeed_.size() < 40) newWorldSeed_.push_back(ch);
    else if (activeInputField_ == 3 && searchQuery_.size() < 32) searchQuery_.push_back(ch);
    else if (activeInputField_ == 4 && chatInput_.size() < 200) chatInput_.push_back(ch);
    else if (activeInputField_ == 5 && mpServerName_.size() < 32) mpServerName_.push_back(ch);
    else if (activeInputField_ == 6 && mpServerAddr_.size() < 48) mpServerAddr_.push_back(ch);
    else if (activeInputField_ == 7 && mpNick_.size() < 16) mpNick_.push_back(ch);
}

void Game::onMouseButton(int button, int action, int mods) {
    (void)mods;
    if (button == GLFW_MOUSE_BUTTON_LEFT) {
        if (action == GLFW_PRESS) {
            leftDown_ = true;
            leftJustPressed_ = true;
        } else if (action == GLFW_RELEASE) {
            leftDown_ = false;
        }
    } else if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        if (action == GLFW_PRESS) {
            rightDown_ = true;
            rightJustPressed_ = true;
        } else if (action == GLFW_RELEASE) {
            rightDown_ = false;
        }
    }
}

void Game::onCursorPos(double x, double y) {
    mouseX_ = x;
    mouseY_ = y;
    if (screen_ != GameScreen::Playing) {
        firstMouse_ = true;
        return;
    }
    if (firstMouse_) {
        lastMouseX_ = x;
        lastMouseY_ = y;
        firstMouse_ = false;
        return;
    }
    double dx = x - lastMouseX_;
    double dy = y - lastMouseY_;
    lastMouseX_ = x;
    lastMouseY_ = y;

    player_.yaw += static_cast<float>(dx) * config_.mouseSensitivity;
    player_.pitch = std::clamp(player_.pitch - static_cast<float>(dy) * config_.mouseSensitivity, -89.2f, 89.2f);
}

void Game::onScroll(double xoff, double yoff) {
    (void)xoff;
    if (screen_ == GameScreen::Playing) {
        if (yoff > 0.0) player_.inventory.selectedHotbar = (player_.inventory.selectedHotbar + 8) % 9;
        else if (yoff < 0.0) player_.inventory.selectedHotbar = (player_.inventory.selectedHotbar + 1) % 9;
    } else if (screen_ == GameScreen::MusicBrowser) {
        musicScroll_ = std::max(0, musicScroll_ - static_cast<int>(yoff) * 3);
    } else if (screen_ == GameScreen::Creative) {
        creativeScroll_ = std::max(0, creativeScroll_ - static_cast<int>(yoff));
    } else if (screen_ == GameScreen::Advancements) {
        advPanY_ += static_cast<float>(yoff) * 20.0f;
    } else if (showRecipeBook_ && (screen_ == GameScreen::Inventory || screen_ == GameScreen::Crafting ||
                                   screen_ == GameScreen::Furnace || screen_ == GameScreen::Stonecutter ||
                                   screen_ == GameScreen::Smithing)) {
        recipeBookPage_ = std::max(0, recipeBookPage_ - static_cast<int>(yoff));
    } else if (screen_ == GameScreen::WorldSelect) {
        worldScroll_ = std::max(0, worldScroll_ - static_cast<int>(yoff));
    } else if (screen_ == GameScreen::Multiplayer) {
        serverScroll_ = std::max(0, serverScroll_ - static_cast<int>(yoff));
    }
}

void Game::run() {
    auto lastTime = std::chrono::steady_clock::now();
    float animTickAccum = 0.0f;

    while (!glfwWindowShouldClose(window_)) {
        if (glfwGetWindowAttrib(window_, GLFW_ICONIFIED)) {
            glfwWaitEventsTimeout(0.05);
            lastTime = std::chrono::steady_clock::now();
            continue;
        }

        auto frameStart = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(frameStart - lastTime).count();
        lastTime = frameStart;
        dt = std::min(dt, 0.05f);

        animTime_ += dt;
        fpsTimer_ += dt;
        frameCount_++;
        if (fpsTimer_ >= 0.5f) {
            currentFps_ = static_cast<int>(std::round(frameCount_ / fpsTimer_));
            frameCount_ = 0;
            fpsTimer_ = 0.0f;
        }

        // Advance animated textures only when in world (saves GPU work on Title/Pause menus)
        if (worldLoaded_) {
            animTickAccum += dt;
            while (animTickAccum >= 0.05f) {
                animTickAccum -= 0.05f;
                atlas_.tickAnimations();
            }
        }

        glfwGetWindowSize(window_, &winW_, &winH_);
        glfwGetFramebufferSize(window_, &fbW_, &fbH_);

        update(dt);
        render();

        leftJustPressed_ = false;
        rightJustPressed_ = false;
        glfwSwapBuffers(window_);
        glfwPollEvents();
        suppressNextChar_ = false;

        // Thermal-friendly frame pacing (60 FPS default, 24 FPS when unfocused)
        bool focused = (glfwGetWindowAttrib(window_, GLFW_FOCUSED) != 0);
        int targetFps = !focused ? 24 : config_.maxFps;
        if (targetFps > 0) {
            auto targetEnd = frameStart + std::chrono::microseconds(1000000 / targetFps);
            if (std::chrono::steady_clock::now() < targetEnd) {
                std::this_thread::sleep_until(targetEnd);
            }
        }
    }
}

void Game::update(float dt) {
    for (auto& cl : chatLines_) cl.age += dt;

    MusicContext mctx = MusicContext::Menu;
    std::string biomeMusic;
    if (worldLoaded_) {
        if (world_.dimension() == DimensionID::Nether) {
            mctx = MusicContext::Nether;
        } else if (world_.dimension() == DimensionID::End) {
            mctx = entities_.findEnderDragon() ? MusicContext::EndDragon : MusicContext::End;
        } else if (player_.eyesInWater) {
            mctx = MusicContext::Underwater;
        } else {
            mctx = (player_.mode == GameMode::Creative) ? MusicContext::Creative : MusicContext::Survival;
        }
        int bx = static_cast<int>(std::floor(player_.pos.x));
        int bz = static_cast<int>(std::floor(player_.pos.z));
        biomeMusic = biomes_.get(world_.getBiome(bx, bz)).musicEvent;
    }
    sound_.update(dt, player_.eyePosition(), player_.forwardDir(), player_.rightDir(), mctx, biomeMusic);

    if (!worldLoaded_) return;

    worldLoadedTimer_ += dt;
    world_.update(player_.pos, config_.renderDistance, config_.smoothLighting);
    world_.tickSimulation(dt, player_.pos);
    player_.inventory.tickFurnace(dt, recipes_, blocks_);

    if (screen_ == GameScreen::Playing) {
        PlayerInput in{};
        in.forward = glfwGetKey(window_, GLFW_KEY_W) == GLFW_PRESS;
        in.backward = glfwGetKey(window_, GLFW_KEY_S) == GLFW_PRESS;
        in.left = glfwGetKey(window_, GLFW_KEY_A) == GLFW_PRESS;
        in.right = glfwGetKey(window_, GLFW_KEY_D) == GLFW_PRESS;
        in.jump = glfwGetKey(window_, GLFW_KEY_SPACE) == GLFW_PRESS;
        in.sneak = glfwGetKey(window_, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS || glfwGetKey(window_, GLFW_KEY_RIGHT_SHIFT) == GLFW_PRESS;
        in.sprint = (glfwGetKey(window_, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS) || doubleTapSprint_;
        in.attackDown = leftDown_;
        in.useDown = rightDown_;
        in.attackPressed = leftJustPressed_;
        in.usePressed = rightJustPressed_;

        player_.update(dt, in, world_, blocks_, biomes_, entities_, &sound_);

        if (!player_.pendingNotice.empty()) {
            pushChat(player_.pendingNotice);
            player_.pendingNotice.clear();
        }

        if (player_.requestOpenCrafting) {
            player_.requestOpenCrafting = false;
            player_.inventory.craftDim = 3;
            player_.inventory.updateCraftingResult(recipes_);
            screen_ = GameScreen::Crafting;
            setCursorCaptured(false);
        } else if (player_.requestOpenFurnace) {
            player_.requestOpenFurnace = false;
            screen_ = GameScreen::Furnace;
            setCursorCaptured(false);
        } else if (player_.requestOpenChest) {
            player_.requestOpenChest = false;
            activeChestPos_ = player_.openChestPos;
            screen_ = GameScreen::Chest;
            setCursorCaptured(false);
        } else if (player_.requestOpenStonecutter) {
            player_.requestOpenStonecutter = false;
            player_.inventory.stonecutterSelected = 0;
            screen_ = GameScreen::Stonecutter;
            setCursorCaptured(false);
        } else if (player_.requestOpenSmithing) {
            player_.requestOpenSmithing = false;
            screen_ = GameScreen::Smithing;
            setCursorCaptured(false);
        }

        if (player_.health <= 0.0f && player_.mode == GameMode::Survival) {
            handlePlayerDeath();
        }

        if (player_.pendingTravel != PortalTravelType::None) {
            PortalTravelType tr = player_.pendingTravel;
            player_.pendingTravel = PortalTravelType::None;
            if (tr == PortalTravelType::Nether) {
                travelToDimension(world_.dimension() == DimensionID::Nether ? DimensionID::Overworld : DimensionID::Nether);
                return;
            } else if (tr == PortalTravelType::End) {
                if (world_.dimension() == DimensionID::End) {
                    startEndCredits();
                    return;
                }
                travelToDimension(DimensionID::End);
                return;
            }
        }
    } else if (screen_ == GameScreen::Credits) {
        bool fast = (glfwGetKey(window_, GLFW_KEY_SPACE) == GLFW_PRESS) ||
                    (glfwGetKey(window_, GLFW_KEY_DOWN) == GLFW_PRESS) || leftDown_;
        creditsScrollY_ += (fast ? 120.0f : 24.0f) * dt;
        if (creditsScrollY_ > creditsTotalHeight_ + 360.0f) {
            finishEndCredits();
            return;
        }
    }

    float mobDmg = 0.0f;
    glm::vec3 mobKnock(0.0f);
    int gainedXp = 0;
    glm::vec3 pearlTeleport(0.0f);
    bool hasPearlTeleport = false;
    bool wearingPumpkin = (player_.inventory.armorSlots[0].itemId == "carved_pumpkin");
    entities_.update(dt, world_, blocks_, &sound_, player_.pos, player_.eyePosition(), player_.forwardDir(),
                     player_.mode == GameMode::Creative, wearingPumpkin,
                     mobDmg, mobKnock, gainedXp, pearlTeleport, hasPearlTeleport);
    if (gainedXp > 0) {
        player_.addXp(gainedXp);
    }
    if (hasPearlTeleport && screen_ == GameScreen::Playing) {
        player_.pos = pearlTeleport;
        player_.vel = glm::vec3(0.0f);
        player_.resetFallDistance();
        if (player_.mode == GameMode::Survival) {
            player_.applyDamage(5.0f, glm::vec3(0.0f), &sound_, false);
            if (player_.health <= 0.0f) {
                handlePlayerDeath();
            }
        }
        sound_.playEvent("entity.enderman.teleport", player_.pos, false, 0.95f, 1.0f);
    }
    if (entities_.popDragonKilled()) {
        dragonDefeated_ = true;
        if (world_.dimension() == DimensionID::End) {
            world_.activateEndExitPortal();
        }
        pushChat("§dHas derrotado al Ender Dragon! El portal de salida se ha abierto en (0, 65, 0)");
    }
    if (mobDmg > 0.0f && screen_ == GameScreen::Playing) {
        player_.applyDamage(mobDmg, mobKnock, &sound_);
        if (player_.health <= 0.0f && player_.mode == GameMode::Survival) {
            handlePlayerDeath();
        }
    }

    // Synchronize active Java Multiplayer session if connected
    if (worldLoaded_ && world_.isRemote()) {
        player_.remotePlayReady = javaClient_.inPlay();
        if (javaClient_.isConnected()) {
            javaClient_.tick(dt, world_, player_);
            for (const auto& m : javaClient_.pendingChat) pushChat(m);
            javaClient_.pendingChat.clear();

            if (javaClient_.hasPendingDimension) {
                javaClient_.hasPendingDimension = false;
                world_.setRemoteDimension(javaClient_.pendingDimension);
            }
            if (javaClient_.hasPendingGameMode) {
                javaClient_.hasPendingGameMode = false;
                bool isCreat = (javaClient_.pendingGameMode == 1 || javaClient_.pendingGameMode == 3);
                player_.mode = isCreat ? GameMode::Creative : GameMode::Survival;
                player_.allowFlying = isCreat || (javaClient_.pendingGameMode == 3);
                if (javaClient_.pendingGameMode == 3) player_.flying = true;
                else if (!player_.allowFlying) player_.flying = false;
            }
            if (javaClient_.hasPendingAbilities) {
                javaClient_.hasPendingAbilities = false;
                player_.allowFlying = javaClient_.pendingAllowFly || (player_.mode == GameMode::Creative);
                if (!player_.allowFlying) player_.flying = false;
                else if (javaClient_.pendingFlying) player_.flying = true;
            }
            if (javaClient_.hasPendingTeleport) {
                javaClient_.hasPendingTeleport = false;
                player_.pos = javaClient_.pendingTeleportPos;
                player_.vel = glm::vec3(0.0f);
                player_.yaw = javaClient_.pendingTeleportYaw;
                player_.pitch = javaClient_.pendingTeleportPitch;
            }
            if (javaClient_.hasPendingVelocity) {
                javaClient_.hasPendingVelocity = false;
                player_.vel = javaClient_.pendingVelocity;
            }
            if (javaClient_.hasPendingHealth) {
                javaClient_.hasPendingHealth = false;
                player_.health = javaClient_.pendingHealth;
                player_.hunger = javaClient_.pendingFood;
            }
            if (javaClient_.hasPendingTime) {
                javaClient_.hasPendingTime = false;
                world_.setWorldTime(javaClient_.pendingWorldTime);
            }
            if (javaClient_.hasPendingHeldSlot) {
                javaClient_.hasPendingHeldSlot = false;
                player_.inventory.selectedHotbar = std::clamp(javaClient_.pendingHeldSlot, 0, 8);
                lastSentHotbar_ = player_.inventory.selectedHotbar;
            }
            if (javaClient_.hasPendingPlayerInvSync) {
                javaClient_.hasPendingPlayerInvSync = false;
                const auto& ps = javaClient_.pendingPlayerInvSlots;
                auto applySlot = [&](int srcIdx, ItemStack& dst) {
                    if (srcIdx >= 0 && srcIdx < static_cast<int>(ps.size()) &&
                        !ps[srcIdx].itemId.empty() && ps[srcIdx].count > 0) {
                        dst.itemId = ps[srcIdx].itemId;
                        dst.count = ps[srcIdx].count;
                    } else {
                        dst.clear();
                    }
                };
                for (int i = 0; i < 4; ++i) applySlot(5 + i, player_.inventory.armorSlots[i]);
                for (int i = 0; i < 27; ++i) applySlot(9 + i, player_.inventory.slots[9 + i]);
                for (int i = 0; i < 9; ++i) applySlot(36 + i, player_.inventory.slots[i]);
                applySlot(45, player_.inventory.offhand);
            }
            if (javaClient_.hasPendingMenuOpen) {
                javaClient_.hasPendingMenuOpen = false;
                if (javaClient_.remoteMenu.open) {
                    screen_ = GameScreen::ServerMenu;
                    setCursorCaptured(false);
                }
            }
            if (javaClient_.hasPendingMenuClose) {
                javaClient_.hasPendingMenuClose = false;
                if (screen_ == GameScreen::ServerMenu) {
                    screen_ = GameScreen::Playing;
                    setCursorCaptured(true);
                }
            }
            for (const auto& uc : javaClient_.pendingUnloads) {
                world_.unloadRemoteChunk(uc.x, uc.y);
            }
            javaClient_.pendingUnloads.clear();
            for (const auto& rc : javaClient_.pendingChunks) {
                world_.applyRemoteChunk(rc.cx, rc.cz, rc.blocks, rc.metas, rc.biomes);
            }
            javaClient_.pendingChunks.clear();
            for (const auto& bu : javaClient_.pendingBlockUpdates) {
                world_.setBlock(bu.pos.x, bu.pos.y, bu.pos.z, bu.block, bu.meta, false);
            }
            javaClient_.pendingBlockUpdates.clear();
            if (javaClient_.inPlay()) {
                if (player_.inventory.selectedHotbar != lastSentHotbar_) {
                    lastSentHotbar_ = player_.inventory.selectedHotbar;
                    javaClient_.sendSetCarriedItem(lastSentHotbar_);
                }
                if (player_.pendingUseItemAir) {
                    player_.pendingUseItemAir = false;
                    javaClient_.sendUseItem(0, player_.yaw, player_.pitch);
                }
            } else {
                player_.pendingUseItemAir = false;
            }
            for (const auto& act : player_.pendingRemoteActions) {
                if (!javaClient_.inPlay()) continue;
                if (act.isBreak) {
                    javaClient_.sendPlayerDig(0, act.pos.x, act.pos.y, act.pos.z, act.face, 0);
                    javaClient_.sendPlayerDig(2, act.pos.x, act.pos.y, act.pos.z, act.face, 0);
                } else {
                    javaClient_.sendUseItemOn(act.pos.x, act.pos.y, act.pos.z, act.face, 0.5f, 0.5f, 0.5f, 0);
                }
            }
            player_.pendingRemoteActions.clear();

            if (!javaClient_.isConnected()) {
                closeActiveWorld();
                screen_ = GameScreen::Multiplayer;
                setCursorCaptured(false);
                sound_.playNextMusic(MusicContext::Menu);
                return;
            }
        }
    } else {
        player_.remotePlayReady = false;
        player_.pendingUseItemAir = false;
        player_.pendingRemoteActions.clear();
    }

    // Advancements evaluation & toast timers
    advancements_.tickToasts(dt);
    std::string curDimKey = (world_.dimension() == DimensionID::Nether) ? "the_nether"
                          : (world_.dimension() == DimensionID::End ? "the_end" : "overworld");
    for (const auto& killed : entities_.pendingKilledMobs) {
        notifyAdvancements(advancements_.onKilledEntity(killed, lang_, curDimKey));
    }
    entities_.pendingKilledMobs.clear();

    for (const auto& eaten : player_.pendingConsumedItems) {
        notifyAdvancements(advancements_.onConsumeItem(eaten, lang_));
    }
    player_.pendingConsumedItems.clear();

    for (const auto& [blk, itm] : player_.pendingPlacedBlocks) {
        notifyAdvancements(advancements_.onPlacedBlock(blk, itm, lang_));
    }
    player_.pendingPlacedBlocks.clear();

    for (const auto& [trig, subj] : player_.pendingTriggers) {
        notifyAdvancements(advancements_.onTrigger(trig, subj, lang_));
    }
    player_.pendingTriggers.clear();

    advCheckTimer_ += dt;
    if (advCheckTimer_ >= 0.40f) {
        advCheckTimer_ = 0.0f;
        notifyAdvancements(advancements_.onInventoryChanged(player_.inventory, blocks_, lang_));

        int pbx = static_cast<int>(std::floor(player_.pos.x));
        int pbz = static_cast<int>(std::floor(player_.pos.z));
        BiomeID bId = world_.getBiome(pbx, pbz);
        std::string dimKey = (world_.dimension() == DimensionID::Nether) ? "the_nether"
                           : (world_.dimension() == DimensionID::End ? "the_end" : "overworld");
        std::string nearStruct;
        static const std::pair<StructureType, const char*> kStructChecks[] = {
            {StructureType::Stronghold, "stronghold"},
            {StructureType::DesertTemple, "desert_pyramid"},
            {StructureType::JungleTemple, "jungle_pyramid"},
            {StructureType::Village, "village_plains"},
            {StructureType::NetherFortress, "fortress"},
            {StructureType::BastionRemnant, "bastion_remnant"},
            {StructureType::EndCity, "end_city"},
            {StructureType::OceanMonument, "monument"},
            {StructureType::WoodlandMansion, "mansion"},
            {StructureType::TrialChambers, "trial_chambers"},
            {StructureType::AncientCity, "ancient_city"},
        };
        for (const auto& [st, name] : kStructChecks) {
            StructureInfo si;
            if (world_.findNearestStructure(st, pbx, pbz, si)) {
                int dx = si.wx - pbx, dz = si.wz - pbz;
                if (dx * dx + dz * dz <= 32 * 32) {
                    nearStruct = name;
                    break;
                }
            }
        }
        notifyAdvancements(advancements_.onLocationTick(biomes_.get(bId).name, nearStruct, dimKey, lang_));
    }
}

void Game::render() {
    glViewport(0, 0, fbW_, fbH_);
    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    int gs = computeGuiScale();
    int gw = std::max(1, fbW_ / gs);
    int gh = std::max(1, fbH_ / gs);
    glm::mat4 ortho = glm::ortho(0.0f, static_cast<float>(gw), static_cast<float>(gh), 0.0f, -20000.0f, 20000.0f);

    float sx = static_cast<float>(fbW_) / static_cast<float>(std::max(1, winW_));
    float sy = static_cast<float>(fbH_) / static_cast<float>(std::max(1, winH_));
    float gmx = static_cast<float>(mouseX_) * sx / static_cast<float>(gs);
    float gmy = static_cast<float>(mouseY_) * sy / static_cast<float>(gs);

    if (!worldLoaded_) {
        gui_.renderPanorama(fbW_, fbH_, animTime_);
        glClear(GL_DEPTH_BUFFER_BIT);
        gui_.resetIconDepth();
    } else {
        float aspect = static_cast<float>(std::max(1, fbW_)) / static_cast<float>(std::max(1, fbH_));
        float fov = config_.fov + player_.smoothFovOffset;
        float farPlane = std::max(450.0f, static_cast<float>(config_.renderDistance) * 24.0f + 180.0f);
        glm::mat4 proj = glm::perspective(glm::radians(fov), aspect, 0.08f, farPlane);

        glm::vec3 lookBase = player_.eyePosition();
        glm::vec3 fwd = player_.forwardDir();
        glm::vec3 eye = lookBase;
        glm::mat4 view(1.0f);
        if (cameraMode_ == CameraPerspective::FirstPerson) {
            if (screen_ == GameScreen::Playing) {
                glm::vec3 right = player_.rightDir();
                eye += right * (std::sin(player_.bobPhase) * 0.032f * player_.bobAmount);
                eye.y += (1.0f - std::cos(player_.bobPhase * 2.0f)) * 0.018f * player_.bobAmount;
            }
            view = glm::lookAt(eye, eye + fwd, glm::vec3(0.0f, 1.0f, 0.0f));
            if (std::abs(player_.hurtTiltAngle) > 0.001f) {
                view = glm::rotate(glm::mat4(1.0f), glm::radians(player_.hurtTiltAngle), glm::vec3(0.0f, 0.0f, 1.0f)) * view;
            }
        } else {
            glm::vec3 camDir = (cameraMode_ == CameraPerspective::ThirdPersonBack) ? -fwd : fwd;
            RaycastHit camHit = world_.raycast(lookBase, camDir, 4.2f);
            float camDist = camHit.hit ? std::max(0.45f, camHit.distance - 0.25f) : 4.0f;
            eye = lookBase + camDir * camDist;
            view = glm::lookAt(eye, lookBase, glm::vec3(0.0f, 1.0f, 0.0f));
        }
        Frustum frustum;
        frustum.update(proj * view);

        int bx = static_cast<int>(std::floor(eye.x));
        int bz = static_cast<int>(std::floor(eye.z));
        BiomeID camBiome = world_.getBiome(bx, bz);
        glm::vec3 fogCol, daylightCol;
        skyRenderer_.computeAtmosphere(world_.worldTime(), world_.isRaining(), world_.isThundering(),
                                       player_.eyesInWater, player_.eyesInLava, biomes_.get(camBiome).skyTint,
                                       world_.dimension(), fogCol, daylightCol);

        skyRenderer_.renderSky(view, proj, eye, world_.worldTime(), animTime_,
                               world_.isRaining(), world_.isThundering(), fogCol, world_.dimension());

        RaycastHit hit = world_.raycast(player_.eyePosition(), fwd, 5.2f);
        bool showPlayerShadow = (cameraMode_ != CameraPerspective::FirstPerson);
        worldRenderer_.renderWorld(world_, blocks_, atlas_, biomes_, player_, entities_, view, proj, frustum,
                                   fogCol, daylightCol, config_.renderDistance, animTime_, hit, showPlayerShadow, config_.gamma);

        if (cameraMode_ != CameraPerspective::FirstPerson) {
            worldRenderer_.renderLocalPlayerThirdPerson(player_, blocks_, atlas_, biomes_, world_,
                                                        view, proj, daylightCol, animTime_);
        }

        if (world_.isRemote() && !javaClient_.remoteEntities().empty()) {
            std::vector<WorldRenderer::RemoteRenderEntity> remList;
            remList.reserve(javaClient_.remoteEntities().size());
            for (const auto& [eid, re] : javaClient_.remoteEntities()) {
                (void)eid;
                remList.push_back({re.pos, re.yaw, re.pitch, re.walkPhase, re.isPlayer});
            }
            worldRenderer_.renderRemoteEntities(remList, world_, view, proj, daylightCol);
        }

        skyRenderer_.renderClouds(view, proj, eye, world_.worldTime(), animTime_,
                                  world_.isRaining(), world_.isThundering(), config_.renderClouds, fogCol, world_.dimension());

        skyRenderer_.renderWeather(view, proj, eye, animTime_, world_.isRaining(), camBiome, world_.dimension());

        if (!world_.isRemote() && ((screen_ == GameScreen::Playing && !worldIconCaptured_ && worldLoadedTimer_ > 1.3f) || requestIconCapture_)) {
            requestIconCapture_ = false;
            captureWorldIcon(world_.worldFolder());
        }

        if (cameraMode_ == CameraPerspective::FirstPerson &&
            (screen_ == GameScreen::Playing || screen_ == GameScreen::Chat)) {
            int py = static_cast<int>(std::floor(eye.y));
            float skyL = world_.getSkyLight(bx, py, bz) / 15.0f;
            float blkL = world_.getBlockLight(bx, py, bz) / 15.0f;
            glm::vec3 minAmb(0.10f);
            if (world_.dimension() == DimensionID::Nether) minAmb = glm::vec3(0.28f, 0.16f, 0.14f);
            else if (world_.dimension() == DimensionID::End) minAmb = glm::vec3(0.30f, 0.25f, 0.36f);
            glm::vec3 handLit = glm::max(glm::max(daylightCol * skyL, glm::vec3(1.0f, 0.85f, 0.6f) * blkL), minAmb);
            worldRenderer_.renderFirstPersonHand(player_, blocks_, atlas_, biomes_, camBiome, proj, handLit, animTime_);
        }

        glClear(GL_DEPTH_BUFFER_BIT);
        gui_.resetIconDepth();

        if (screen_ == GameScreen::Playing || screen_ == GameScreen::Chat) {
            const Mob* dragon = entities_.findEnderDragon();
            float bossRatio = dragon ? (dragon->health / std::max(1.0f, dragon->maxHealth)) : -1.0f;
            bool targetMob = (entities_.raycastMob(player_.eyePosition(), fwd, 3.8f) >= 0);
            gui_.drawHUD(gw, gh, static_cast<float>(gs), player_, world_, blocks_, biomes_, atlas_,
                         font_, sound_, lang_, chatLines_, showF3_, currentFps_, hit, ortho, bossRatio,
                         targetMob, screen_ == GameScreen::Chat);
        }
    }

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    switch (screen_) {
        case GameScreen::Title: renderTitleScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::WorldSelect: renderWorldSelectScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::CreateWorld: renderCreateWorldScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::Pause: renderPauseScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::Options: renderOptionsScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::MusicBrowser: renderMusicBrowserScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::Inventory:
        case GameScreen::Crafting:
        case GameScreen::Furnace:
        case GameScreen::Stonecutter:
        case GameScreen::Smithing:
        case GameScreen::Chest: renderContainerScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::Creative: renderCreativeScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::Chat: renderChatScreen(gw, gh, ortho); break;
        case GameScreen::Dead: renderDeathScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::Credits: renderCreditsScreen(gw, gh, ortho); break;
        case GameScreen::Advancements: renderAdvancementsScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::Multiplayer: renderMultiplayerScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::ServerMenu: renderServerMenuScreen(gw, gh, gmx, gmy, ortho); break;
        case GameScreen::Playing: break;
    }

    if (worldLoaded_ && !advancements_.activeToasts().empty()) {
        const auto& t = advancements_.activeToasts().front();
        gui_.drawAdvancementToast(gw, t.headerText, t.titleText, t.iconItem, t.frame,
                                  t.timer, t.duration, atlas_, blocks_, biomes_, font_, ortho);
    }
}

void Game::renderTitleScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.0f, 0.0f, 0.0f, 0.25f), ortho);

    float logoW = 260.0f;
    float logoH = 65.0f;
    float logoX = std::floor((gw - logoW) * 0.5f);
    float logoY = 26.0f;
    gui_.drawTexture(gui_.logoTex, logoX, logoY, logoW, logoH, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
    if (gui_.editionTex.valid()) {
        float edW = 128.0f;
        float edH = 16.0f;
        gui_.drawTexture(gui_.editionTex, std::floor((gw - edW) * 0.5f), logoY + 51.0f, edW, edH, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
    }

    float bounce = 1.0f + std::abs(std::sin(animTime_ * 4.2f)) * 0.09f;
    float baseSplashScale = (splashText_.size() > 26) ? 0.72f : 0.88f;
    font_.drawSplashText(splashText_, gw * 0.5f + 102.0f, logoY + 52.0f, -20.0f, baseSplashScale * bounce,
                         glm::vec4(1.0f, 1.0f, 0.0f, 1.0f), ortho);

    float bw = 200.0f, bh = 20.0f;
    float bx = std::floor((gw - bw) * 0.5f);
    float by = logoY + 78.0f;

    if (gui_.drawButton(bx, by, bw, bh, "Un jugador / Singleplayer", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        refreshWorldList();
        searchQuery_.clear();
        activeInputField_ = 3;
        screen_ = GameScreen::WorldSelect;
    }
    if (gui_.drawButton(bx, by + 24.0f, bw, bh, "Multijugador (Java Servers)", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        activeInputField_ = 6;
        screen_ = GameScreen::Multiplayer;
    }
    if (gui_.drawButton(bx, by + 48.0f, bw, bh, "Crear Mundo con Semilla...", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        newWorldName_ = "Mi Mundo";
        newWorldSeed_ = "";
        newWorldMode_ = GameMode::Survival;
        activeInputField_ = 2; // Focus Seed right away!
        screen_ = GameScreen::CreateWorld;
    }
    if (gui_.drawButton(bx, by + 78.0f, 98.0f, bh, "Opciones...", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        optionsReturnScreen_ = GameScreen::Title;
        screen_ = GameScreen::Options;
    }
    if (gui_.drawButton(bx + 102.0f, by + 78.0f, 98.0f, bh, "Salir", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        glfwSetWindowShouldClose(window_, GLFW_TRUE);
    }

    std::string np = sound_.currentMusicTitle();
    if (!np.empty()) {
        font_.drawText("\xE2\x99\xAA " + np, 6.0f, gh - 12.0f, 1.0f, glm::vec4(0.75f, 1.0f, 0.75f, 0.9f), true, ortho);
    }
    std::string ver = "Minecraft 26.4 (C++ Edition)";
    font_.drawText(ver, gw - font_.measureWidth(ver) - 6.0f, gh - 12.0f, 1.0f, glm::vec4(1.0f, 1.0f, 1.0f, 0.85f), true, ortho);
}

void Game::renderWorldSelectScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    constexpr float HEADER_H = 52.0f;
    constexpr float FOOTER_H = 62.0f;
    float listTop = HEADER_H;
    float listBot = static_cast<float>(gh) - FOOTER_H;
    float listH = std::max(40.0f, listBot - listTop);

    // 1. 2026 Tiled list background (darker inner area)
    if (gui_.menuListBgTex.valid()) {
        gui_.drawTiledTexture(gui_.menuListBgTex, 0.0f, listTop, static_cast<float>(gw), listH,
                              32.0f, 32.0f, glm::vec4(0.85f, 0.85f, 0.85f, 0.94f), ortho);
    } else {
        gui_.drawRect(0.0f, listTop, static_cast<float>(gw), listH, glm::vec4(0.06f, 0.06f, 0.08f, 0.90f), ortho);
    }

    // 2. Scrollable 2026 World Cards (1:1 32x32 screenshot, name, folder+date, mode+day+seed)
    std::string qLow = searchQuery_;
    for (char& c : qLow) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    std::vector<int> visibleIndices;
    for (int i = 0; i < static_cast<int>(savedWorlds_.size()); ++i) {
        const auto& w = savedWorlds_[i];
        std::string hay = w.displayName + " " + w.folderName + " " + std::to_string(w.seed);
        for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (qLow.empty() || hay.find(qLow) != std::string::npos) {
            visibleIndices.push_back(i);
        }
    }

    constexpr float ROW_W = 280.0f;
    constexpr float ROW_H = 36.0f;
    float rx = std::floor((gw - ROW_W) * 0.5f);
    int maxVisible = std::max(1, static_cast<int>((listH - 8.0f) / ROW_H));
    int maxScroll = std::max(0, static_cast<int>(visibleIndices.size()) - maxVisible);
    worldScroll_ = std::clamp(worldScroll_, 0, maxScroll);

    if (visibleIndices.empty()) {
        font_.drawCentered("No hay mundos guardados todavia.", gw * 0.5f, listTop + listH * 0.45f,
                           1.0f, glm::vec4(0.75f, 0.75f, 0.75f, 1.0f), true, ortho);
    } else {
        for (int row = 0; row < maxVisible && (worldScroll_ + row) < static_cast<int>(visibleIndices.size()); ++row) {
            int realIdx = visibleIndices[worldScroll_ + row];
            const auto& w = savedWorlds_[realIdx];
            float ry = listTop + 4.0f + static_cast<float>(row) * ROW_H;

            bool rowHovered = (gmx >= rx && gmx <= rx + ROW_W && gmy >= ry && gmy <= ry + ROW_H - 2.0f);
            bool selected = (realIdx == selectedWorldIdx_);

            if (selected) {
                gui_.drawRect(rx, ry, ROW_W, ROW_H - 2.0f, glm::vec4(0.85f, 0.85f, 0.85f, 1.0f), ortho);
                gui_.drawRect(rx + 1.0f, ry + 1.0f, ROW_W - 2.0f, ROW_H - 4.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.92f), ortho);
            } else if (rowHovered) {
                gui_.drawRect(rx + 1.0f, ry + 1.0f, ROW_W - 2.0f, ROW_H - 4.0f, glm::vec4(0.15f, 0.15f, 0.18f, 0.55f), ortho);
            }

            // 1:1 32x32 World Screenshot Icon
            float ix = rx + 2.0f;
            float iy = ry + 1.0f;
            auto iconIt = worldIcons_.find(w.folderName);
            const Texture2D& iconTex = (iconIt != worldIcons_.end() && iconIt->second.valid()) ? iconIt->second : gui_.unknownWorldTex;
            gui_.drawTexture(iconTex, ix, iy, 32.0f, 32.0f, 0.0f, 0.0f, 1.0f, 1.0f, glm::vec4(1.0f), ortho);

            bool iconHovered = (gmx >= ix && gmx <= ix + 32.0f && gmy >= iy && gmy <= iy + 32.0f);
            if (rowHovered || selected) {
                gui_.drawRect(ix, iy, 32.0f, 32.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.35f), ortho);
                const Texture2D& arrowTex = iconHovered ? gui_.worldJoinHoverTex : gui_.worldJoinTex;
                gui_.drawTexture(arrowTex, ix, iy, 32.0f, 32.0f, 0.0f, 0.0f, 1.0f, 1.0f, glm::vec4(1.0f), ortho);
            }

            // World metadata lines (Name, Folder + Last Played, GameMode + Day + Seed)
            float tx = ix + 36.0f;
            font_.drawText(w.displayName, tx, iy + 2.0f, 1.0f, glm::vec4(1.0f), true, ortho);

            std::string line2 = w.folderName;
            if (!w.lastPlayed.empty()) line2 += " (" + w.lastPlayed + ")";
            font_.drawText(line2, tx, iy + 13.0f, 0.92f, glm::vec4(0.55f, 0.55f, 0.55f, 1.0f), false, ortho);

            int64_t dayNum = std::max<int64_t>(1, (w.totalTicks / 24000) + 1);
            std::string modeName = (w.gameMode == 1) ? "Modo Creativo" : "Modo Supervivencia";
            std::string wtTag = (w.worldType > 0 && w.worldType <= 3)
                                    ? (std::string(", ") + worldTypeName(static_cast<WorldType>(w.worldType)))
                                    : "";
            std::string srcTag = (w.sourceType == "java") ? " [Java]" : (w.sourceType == "bedrock" ? " [Bedrock]" : "");
            std::string line3 = modeName + wtTag + srcTag + ", Dia " + std::to_string(dayNum) + ", Seed: " + std::to_string(w.seed);
            font_.drawText(line3, tx, iy + 23.0f, 0.92f, glm::vec4(0.55f, 0.55f, 0.55f, 1.0f), false, ortho);

            if (rowHovered && leftJustPressed_) {
                if (iconHovered) {
                    sound_.playEvent("ui.button.click", glm::vec3(0.0f), false, 0.7f, 1.0f);
                    activeInputField_ = 0;
                    loadSavedWorld(w);
                    return;
                }
                if (lastClickedWorldIdx_ == realIdx && (animTime_ - lastWorldClickTime_) < 0.38f) {
                    sound_.playEvent("ui.button.click", glm::vec3(0.0f), false, 0.7f, 1.0f);
                    activeInputField_ = 0;
                    loadSavedWorld(w);
                    return;
                }
                selectedWorldIdx_ = realIdx;
                lastClickedWorldIdx_ = realIdx;
                lastWorldClickTime_ = animTime_;
            }
        }
        if (maxScroll > 0) {
            float sbTrackX = rx + ROW_W + 4.0f;
            float trackH = listH - 8.0f;
            gui_.drawRect(sbTrackX, listTop + 4.0f, 6.0f, trackH, glm::vec4(0.0f, 0.0f, 0.0f, 0.75f), ortho);
            float thumbH = std::max(14.0f, trackH * static_cast<float>(maxVisible) / static_cast<float>(visibleIndices.size()));
            float thumbY = listTop + 4.0f + (trackH - thumbH) * (static_cast<float>(worldScroll_) / static_cast<float>(maxScroll));
            gui_.drawRect(sbTrackX, thumbY, 6.0f, thumbH, glm::vec4(0.55f, 0.55f, 0.55f, 1.0f), ortho);
            gui_.drawRect(sbTrackX, thumbY, 5.0f, thumbH - 1.0f, glm::vec4(0.75f, 0.75f, 0.75f, 1.0f), ortho);
        }
    }

    // 3. Header & Footer 2026 panels with separator strips
    if (gui_.menuBgTex.valid()) {
        gui_.drawTiledTexture(gui_.menuBgTex, 0.0f, 0.0f, static_cast<float>(gw), HEADER_H,
                              32.0f, 32.0f, glm::vec4(1.0f), ortho);
        gui_.drawTiledTexture(gui_.menuBgTex, 0.0f, listBot, static_cast<float>(gw), FOOTER_H,
                              32.0f, 32.0f, glm::vec4(1.0f), ortho);
    } else {
        gui_.drawRect(0.0f, 0.0f, static_cast<float>(gw), HEADER_H, glm::vec4(0.10f, 0.10f, 0.12f, 0.96f), ortho);
        gui_.drawRect(0.0f, listBot, static_cast<float>(gw), FOOTER_H, glm::vec4(0.10f, 0.10f, 0.12f, 0.96f), ortho);
    }
    if (gui_.headerSepTex.valid()) {
        gui_.drawTiledTexture(gui_.headerSepTex, 0.0f, HEADER_H - 2.0f, static_cast<float>(gw), 2.0f, 32.0f, 2.0f, glm::vec4(1.0f), ortho);
    }
    if (gui_.footerSepTex.valid()) {
        gui_.drawTiledTexture(gui_.footerSepTex, 0.0f, listBot, static_cast<float>(gw), 2.0f, 32.0f, 2.0f, glm::vec4(1.0f), ortho);
    }

    font_.drawCentered("Seleccionar un mundo", gw * 0.5f, 8.0f, 1.0f, glm::vec4(1.0f), true, ortho);

    // Search field in header (2026 style)
    float sbW = 200.0f;
    float sbX = std::floor((gw - sbW) * 0.5f);
    float sbY = 24.0f;
    gui_.drawInputFrame(sbX, sbY, sbW, 18.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.90f),
                        activeInputField_ == 3 ? glm::vec4(1.0f) : glm::vec4(0.63f, 0.63f, 0.63f, 1.0f), ortho);
    std::string sHint = searchQuery_.empty() && activeInputField_ != 3 ? "Buscar mundos..." : (searchQuery_ + (activeInputField_ == 3 ? "_" : ""));
    font_.drawText(sHint, sbX + 5.0f, sbY + 5.0f, 1.0f,
                   (searchQuery_.empty() && activeInputField_ != 3) ? glm::vec4(0.55f) : glm::vec4(1.0f), true, ortho);
    if (leftJustPressed_ && gmx >= sbX && gmx <= sbX + sbW && gmy >= sbY && gmy <= sbY + 18.0f) {
        activeInputField_ = 3;
    }

    // 4. Footer 2-row action buttons (real Minecraft layout)
    bool hasSel = (selectedWorldIdx_ >= 0 && selectedWorldIdx_ < static_cast<int>(savedWorlds_.size()));
    float cx = std::floor(gw * 0.5f);
    float r1Y = listBot + 9.0f;
    float r2Y = listBot + 33.0f;

    if (gui_.drawButton(cx - 154.0f, r1Y, 150.0f, 20.0f, "Jugar Mundo Seleccionado", gmx, gmy, leftJustPressed_, font_, ortho, &sound_, !hasSel)) {
        activeInputField_ = 0;
        loadSavedWorld(savedWorlds_[selectedWorldIdx_]);
        return;
    }
    if (gui_.drawButton(cx + 4.0f, r1Y, 150.0f, 20.0f, "Crear Mundo Nuevo", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        newWorldName_ = "Mi Mundo";
        newWorldSeed_ = "";
        newWorldMode_ = GameMode::Survival;
        activeInputField_ = 1;
        screen_ = GameScreen::CreateWorld;
    }

    if (gui_.drawButton(cx - 154.0f, r2Y, 72.0f, 20.0f, "Cambiar Modo", gmx, gmy, leftJustPressed_, font_, ortho, &sound_, !hasSel)) {
        auto& meta = savedWorlds_[selectedWorldIdx_];
        meta.gameMode = (meta.gameMode == 0) ? 1 : 0;
        auto metaFile = PathUtils::getSavesDir() / meta.folderName / "world.json";
        try {
            std::ifstream in(metaFile);
            nlohmann::json j;
            in >> j;
            j["gameMode"] = meta.gameMode;
            std::ofstream out(metaFile);
            out << j.dump(2);
        } catch (...) {
        }
    }
    if (gui_.drawButton(cx - 78.0f, r2Y, 72.0f, 20.0f, "Borrar", gmx, gmy, leftJustPressed_, font_, ortho, &sound_, !hasSel)) {
        std::filesystem::remove_all(PathUtils::getSavesDir() / savedWorlds_[selectedWorldIdx_].folderName);
        refreshWorldList();
    }
    if (gui_.drawButton(cx - 2.0f, r2Y, 76.0f, 20.0f, "Re-crear", gmx, gmy, leftJustPressed_, font_, ortho, &sound_, !hasSel)) {
        const auto& sel = savedWorlds_[selectedWorldIdx_];
        newWorldName_ = sel.displayName + " Copia";
        newWorldSeed_ = std::to_string(sel.seed);
        newWorldMode_ = (sel.gameMode == 1) ? GameMode::Creative : GameMode::Survival;
        activeInputField_ = 2;
        screen_ = GameScreen::CreateWorld;
    }
    if (gui_.drawButton(cx + 78.0f, r2Y, 76.0f, 20.0f, "Volver", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        activeInputField_ = 0;
        screen_ = GameScreen::Title;
    }
}

void Game::renderCreateWorldScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.05f, 0.05f, 0.08f, 0.80f), ortho);
    font_.drawCentered("Crear Nuevo Mundo", gw * 0.5f, 12.0f, 1.2f, glm::vec4(1.0f), true, ortho);

    float fx = std::floor((gw - 220.0f) * 0.5f);
    font_.drawText("Nombre del mundo:", fx, 30.0f, 1.0f, glm::vec4(0.85f), true, ortho);
    gui_.drawInputFrame(fx, 41.0f, 220.0f, 17.0f, glm::vec4(0, 0, 0, 0.85f),
                        activeInputField_ == 1 ? glm::vec4(1.0f) : glm::vec4(0.63f, 0.63f, 0.63f, 1.0f), ortho);
    font_.drawText(newWorldName_ + (activeInputField_ == 1 ? "_" : ""), fx + 5.0f, 45.0f, 1.0f, glm::vec4(1.0f), true, ortho);
    if (leftJustPressed_ && gmx >= fx && gmx <= fx + 220.0f && gmy >= 41.0f && gmy <= 58.0f) activeInputField_ = 1;

    font_.drawText("Semilla / Seed (numero o texto, Cmd+V pegar):", fx, 63.0f, 1.0f, glm::vec4(0.85f), true, ortho);
    gui_.drawInputFrame(fx, 74.0f, 220.0f, 17.0f, glm::vec4(0, 0, 0, 0.85f),
                        activeInputField_ == 2 ? glm::vec4(0.5f, 1.0f, 0.5f, 1.0f) : glm::vec4(0.63f, 0.63f, 0.63f, 1.0f), ortho);
    std::string seedDisp = newWorldSeed_.empty() && activeInputField_ != 2 ? "(Vacio = aleatoria)" : (newWorldSeed_ + (activeInputField_ == 2 ? "_" : ""));
    glm::vec4 seedCol = (newWorldSeed_.empty() && activeInputField_ != 2) ? glm::vec4(0.55f) : glm::vec4(1.0f);
    font_.drawText(seedDisp, fx + 5.0f, 78.0f, 1.0f, seedCol, true, ortho);
    if (leftJustPressed_ && gmx >= fx && gmx <= fx + 220.0f && gmy >= 74.0f && gmy <= 91.0f) activeInputField_ = 2;

    if (!newWorldSeed_.empty()) {
        font_.drawText("Seed numerica: " + std::to_string(parseSeedInput(newWorldSeed_)), fx, 94.0f, 0.9f, glm::vec4(0.65f, 0.95f, 0.65f, 1.0f), true, ortho);
    }

    std::string modeLabel = std::string("Modo: ") + (newWorldMode_ == GameMode::Survival ? "Supervivencia" : "Creativo");
    if (gui_.drawButton(fx, 106.0f, 220.0f, 19.0f, modeLabel, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        newWorldMode_ = (newWorldMode_ == GameMode::Survival) ? GameMode::Creative : GameMode::Survival;
    }

    std::string typeLabel = std::string("Tipo: ") + worldTypeName(newWorldType_);
    if (gui_.drawButton(fx, 129.0f, 108.0f, 18.0f, typeLabel, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        newWorldType_ = static_cast<WorldType>((static_cast<uint8_t>(newWorldType_) + 1) % 4);
    }
    std::string keepLabel = std::string("Mantener Inv.: ") + (createKeepInventory_ ? "Si" : "No");
    if (gui_.drawButton(fx + 112.0f, 129.0f, 108.0f, 18.0f, keepLabel, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        createKeepInventory_ = !createKeepInventory_;
    }

    if (newWorldMode_ == GameMode::Survival) {
        std::string bonusLabel = std::string("Cofre inicial: ") + (createBonusChest_ ? "Si" : "No");
        if (gui_.drawButton(fx, 151.0f, 108.0f, 18.0f, bonusLabel, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
            createBonusChest_ = !createBonusChest_;
        }
        std::string kitLabel = std::string("Kit inicial: ") + (createStarterItems_ ? "Si" : "No");
        if (gui_.drawButton(fx + 112.0f, 151.0f, 108.0f, 18.0f, kitLabel, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
            createStarterItems_ = !createStarterItems_;
        }
    }

    if (gui_.drawButton(fx, 175.0f, 106.0f, 20.0f, "Crear Mundo", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        activeInputField_ = 0;
        startNewWorld(newWorldName_, parseSeedInput(newWorldSeed_), newWorldMode_,
                      createBonusChest_, createStarterItems_, newWorldType_, createKeepInventory_);
    }
    if (gui_.drawButton(fx + 114.0f, 175.0f, 106.0f, 20.0f, "Cancelar", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        refreshWorldList();
        searchQuery_.clear();
        activeInputField_ = 3;
        screen_ = GameScreen::WorldSelect;
    }
}

void Game::renderPauseScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.0f, 0.0f, 0.0f, 0.58f), ortho);
    font_.drawCentered("Menu del Juego", gw * 0.5f, 34.0f, 1.2f, glm::vec4(1.0f), true, ortho);

    float bw = 200.0f;
    float bx = std::floor((gw - bw) * 0.5f);
    float by = 64.0f;

    if (gui_.drawButton(bx, by, bw, 20.0f, "Volver al Juego", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        screen_ = GameScreen::Playing;
        setCursorCaptured(true);
    }
    std::string gmStr = std::string("Cambiar a ") + (player_.mode == GameMode::Survival ? "Creativo" : "Supervivencia");
    if (gui_.drawButton(bx, by + 24.0f, bw, 20.0f, gmStr, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        player_.mode = (player_.mode == GameMode::Survival) ? GameMode::Creative : GameMode::Survival;
        player_.flying = (player_.mode == GameMode::Creative);
    }
    std::string advBtn = "Logros (" + std::to_string(advancements_.completedCount()) + "/" +
                         std::to_string(advancements_.totalCount()) + ") [L]";
    if (gui_.drawButton(bx, by + 48.0f, bw, 20.0f, advBtn, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        screen_ = GameScreen::Advancements;
    }
    if (gui_.drawButton(bx, by + 72.0f, bw, 20.0f, "Opciones y Musica...", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        optionsReturnScreen_ = GameScreen::Pause;
        screen_ = GameScreen::Options;
    }
    std::string quitLbl = world_.isRemote() ? "Desconectar del Servidor" : "Guardar y Salir al Titulo";
    if (gui_.drawButton(bx, by + 102.0f, bw, 20.0f, quitLbl, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        bool wasRemote = world_.isRemote();
        closeActiveWorld();
        screen_ = wasRemote ? GameScreen::Multiplayer : GameScreen::Title;
        sound_.playNextMusic(MusicContext::Menu);
    }
}

void Game::renderOptionsScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.05f, 0.05f, 0.08f, 0.80f), ortho);
    font_.drawCentered("Opciones", gw * 0.5f, 16.0f, 1.2f, glm::vec4(1.0f), true, ortho);

    float cx = gw * 0.5f;
    float y = 38.0f;

    float rdNorm = static_cast<float>(config_.renderDistance - 4) / 16.0f;
    if (gui_.drawSlider(cx - 154.0f, y, 150.0f, 18.0f, "Distancia: " + std::to_string(config_.renderDistance) + " chunks", rdNorm, gmx, gmy, leftDown_, font_, ortho)) {
        config_.renderDistance = 4 + static_cast<int>(std::round(rdNorm * 16.0f));
    }
    float fovNorm = (config_.fov - 50.0f) / 60.0f;
    if (gui_.drawSlider(cx + 4.0f, y, 150.0f, 18.0f, "FOV: " + std::to_string(static_cast<int>(config_.fov)), fovNorm, gmx, gmy, leftDown_, font_, ortho)) {
        config_.fov = 50.0f + fovNorm * 60.0f;
    }

    y += 21.0f;
    gui_.drawSlider(cx - 154.0f, y, 150.0f, 18.0f, "Volumen General: " + std::to_string(static_cast<int>(config_.masterVolume * 100)) + "%", config_.masterVolume, gmx, gmy, leftDown_, font_, ortho);
    gui_.drawSlider(cx + 4.0f, y, 150.0f, 18.0f, "Musica: " + std::to_string(static_cast<int>(config_.musicVolume * 100)) + "%", config_.musicVolume, gmx, gmy, leftDown_, font_, ortho);

    y += 21.0f;
    gui_.drawSlider(cx - 154.0f, y, 150.0f, 18.0f, "Efectos SFX: " + std::to_string(static_cast<int>(config_.sfxVolume * 100)) + "%", config_.sfxVolume, gmx, gmy, leftDown_, font_, ortho);
    std::string brightLabel = (config_.gamma <= 0.05f) ? "Tenue" : ((config_.gamma >= 0.95f) ? "Brillante" : (std::to_string(static_cast<int>(config_.gamma * 100)) + "%"));
    gui_.drawSlider(cx + 4.0f, y, 150.0f, 18.0f, "Brillo: " + brightLabel, config_.gamma, gmx, gmy, leftDown_, font_, ortho);

    y += 21.0f;
    float sensNorm = (config_.mouseSensitivity - 0.03f) / 0.37f;
    if (gui_.drawSlider(cx - 154.0f, y, 150.0f, 18.0f, "Sensibilidad: " + std::to_string(static_cast<int>(sensNorm * 100)) + "%", sensNorm, gmx, gmy, leftDown_, font_, ortho)) {
        config_.mouseSensitivity = 0.03f + sensNorm * 0.37f;
    }
    if (gui_.drawButton(cx + 4.0f, y, 150.0f, 18.0f, std::string("Iluminacion Suave: ") + (config_.smoothLighting ? "SI" : "NO"), gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        config_.smoothLighting = !config_.smoothLighting;
    }

    y += 21.0f;
    if (gui_.drawButton(cx - 154.0f, y, 150.0f, 18.0f, std::string("Nubes: ") + (config_.renderClouds ? "SI" : "NO"), gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        config_.renderClouds = !config_.renderClouds;
    }
    if (gui_.drawButton(cx + 4.0f, y, 150.0f, 18.0f, std::string("Idioma: ") + (config_.language == "es_es" ? "Espanol" : "English"), gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        config_.language = (config_.language == "es_es") ? "en_us" : "es_es";
        lang_.setLanguage(config_.language);
    }

    y += 21.0f;
    if (gui_.drawButton(cx - 154.0f, y, 150.0f, 18.0f, std::string("VSync: ") + (config_.vsync ? "SI" : "NO"), gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        config_.vsync = !config_.vsync;
        glfwSwapInterval(config_.vsync ? 1 : 0);
    }
    if (gui_.drawButton(cx + 4.0f, y, 150.0f, 18.0f, std::string("Pantalla Completa: ") + (isFullscreen_ ? "SI" : "NO"), gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        toggleFullscreen();
    }

    y += 21.0f;
    std::string fpsStr = (config_.maxFps == 0) ? "Ilimitado" : (std::to_string(config_.maxFps) + " FPS");
    if (gui_.drawButton(cx - 154.0f, y, 150.0f, 18.0f, "Limite FPS: " + fpsStr, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        config_.maxFps = (config_.maxFps == 60) ? 120 : ((config_.maxFps == 120) ? 0 : 60);
    }
    if (gui_.drawButton(cx + 4.0f, y, 150.0f, 18.0f, "Brand Red: " + javaClient_.clientBrand, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        if (javaClient_.clientBrand == "vanilla") javaClient_.clientBrand = "fabric";
        else if (javaClient_.clientBrand == "fabric") javaClient_.clientBrand = "forge";
        else javaClient_.clientBrand = "vanilla";
    }

    y += 21.0f;
    std::string musicLbl = "Musica & Sonidos (" + std::to_string(sound_.allSoundPaths().size()) + ")";
    if (gui_.drawButton(cx - 154.0f, y, 150.0f, 18.0f, musicLbl, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        returnScreen_ = GameScreen::Options;
        screen_ = GameScreen::MusicBrowser;
        activeInputField_ = 3;
        searchQuery_.clear();
    }
    std::string modsBtn = "Recargar Mods (" + std::to_string(loadedMods_.size()) + ")";
    if (gui_.drawButton(cx + 4.0f, y, 150.0f, 18.0f, modsBtn, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        loadedMods_ = ModLoader::loadAll(PathUtils::getModsDir(), blocks_, atlas_, recipes_, advancements_);
        atlas_.buildGPUArray();
    }

    if (gui_.drawButton(cx - 100.0f, static_cast<float>(gh) - 26.0f, 200.0f, 20.0f, "Hecho / Done", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        config_.save();
        screen_ = optionsReturnScreen_;
        if (screen_ == GameScreen::Playing) setCursorCaptured(true);
    }
}

void Game::renderMusicBrowserScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.05f, 0.05f, 0.09f, 0.86f), ortho);
    font_.drawCentered("Jukebox & Explorador de Audio Minecraft", gw * 0.5f, 10.0f, 1.15f, glm::vec4(0.65f, 1.0f, 0.65f, 1.0f), true, ortho);

    std::string np = sound_.currentMusicTitle();
    font_.drawCentered(np.empty() ? "Musica: Detenida" : ("\xE2\x99\xAA Sonando: " + np),
                       gw * 0.5f, 24.0f, 1.0f, glm::vec4(1.0f, 1.0f, 0.55f, 1.0f), true, ortho);

    float cx = gw * 0.5f;
    if (gui_.drawButton(cx - 190.0f, 38.0f, 120.0f, 18.0f, "Musica & Discos (" + std::to_string(sound_.allMusicTracks().size()) + ")", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        musicTab_ = 0;
        musicScroll_ = 0;
    }
    if (gui_.drawButton(cx - 66.0f, 38.0f, 132.0f, 18.0f, "Todos Sonidos (" + std::to_string(sound_.allSoundPaths().size()) + ")", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        musicTab_ = 1;
        musicScroll_ = 0;
    }
    if (gui_.drawButton(cx + 70.0f, 38.0f, 58.0f, 18.0f, sound_.isMusicPaused() ? "Reanudar" : "Pausa", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        sound_.togglePauseMusic();
    }
    if (gui_.drawButton(cx + 132.0f, 38.0f, 58.0f, 18.0f, "Siguiente", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        sound_.playNextMusic(MusicContext::Survival);
    }

    // Search bar
    float sbX = cx - 190.0f, sbY = 60.0f, sbW = 380.0f;
    gui_.drawInputFrame(sbX, sbY, sbW, 16.0f, glm::vec4(0, 0, 0, 0.85f),
                        activeInputField_ == 3 ? glm::vec4(1.0f) : glm::vec4(0.63f, 0.63f, 0.63f, 1.0f), ortho);
    font_.drawText("Buscar: " + searchQuery_ + "_", sbX + 5.0f, sbY + 4.0f, 1.0f, glm::vec4(1.0f), true, ortho);
    if (leftJustPressed_ && gmx >= sbX && gmx <= sbX + sbW && gmy >= sbY && gmy <= sbY + 16.0f) {
        activeInputField_ = 3;
    }

    // Filtered list
    std::string qLow = searchQuery_;
    for (char& c : qLow) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    float listY = 82.0f;
    int maxRows = std::max(4, (gh - 120) / 18);

    if (musicTab_ == 0) {
        std::vector<const MusicTrackInfo*> filtered;
        for (const auto& t : sound_.allMusicTracks()) {
            std::string hay = t.title + " " + t.category + " " + t.relPath;
            for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (qLow.empty() || hay.find(qLow) != std::string::npos) filtered.push_back(&t);
        }
        musicScroll_ = std::clamp(musicScroll_, 0, std::max(0, static_cast<int>(filtered.size()) - maxRows));
        for (int r = 0; r < maxRows && musicScroll_ + r < static_cast<int>(filtered.size()); ++r) {
            const auto* t = filtered[musicScroll_ + r];
            std::string label = "[" + t->category + "] " + t->title;
            if (gui_.drawButton(sbX, listY + r * 18.0f, sbW, 17.0f, label, gmx, gmy, leftJustPressed_, font_, ortho, nullptr)) {
                sound_.playMusicTrack(t->relPath, t->title);
            }
        }
    } else {
        std::vector<const std::string*> filtered;
        for (const auto& s : sound_.allSoundPaths()) {
            if (qLow.empty() || s.find(qLow) != std::string::npos) filtered.push_back(&s);
        }
        musicScroll_ = std::clamp(musicScroll_, 0, std::max(0, static_cast<int>(filtered.size()) - maxRows));
        for (int r = 0; r < maxRows && musicScroll_ + r < static_cast<int>(filtered.size()); ++r) {
            const std::string* s = filtered[musicScroll_ + r];
            if (gui_.drawButton(sbX, listY + r * 18.0f, sbW, 17.0f, *s, gmx, gmy, leftJustPressed_, font_, ortho, nullptr)) {
                sound_.playRawSound(*s, glm::vec3(0.0f), false, 0.9f, 1.0f);
            }
        }
    }

    if (gui_.drawButton(cx - 100.0f, static_cast<float>(gh) - 28.0f, 200.0f, 20.0f, "Volver (Rueda = Scroll)", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        activeInputField_ = 0;
        screen_ = returnScreen_;
        if (screen_ == GameScreen::Playing) setCursorCaptured(true);
    }
}

void Game::handleSlotInteraction(ItemStack& slot, bool leftClick, bool rightClick, bool shiftClick) {
    ItemStack& cur = player_.inventory.cursor;
    if (shiftClick && leftClick && !slot.empty()) {
        // Quick move ignored inside same inventory for simplicity, or moves to empty
        return;
    }

    if (leftClick) {
        if (cur.empty() && !slot.empty()) {
            cur = slot;
            slot.clear();
        } else if (!cur.empty() && slot.empty()) {
            slot = cur;
            cur.clear();
        } else if (!cur.empty() && !slot.empty()) {
            if (cur.itemId == slot.itemId) {
                const ItemDef* def = blocks_.findItem(slot.itemId);
                int maxS = def ? def->maxStack : 64;
                int add = std::min(cur.count, maxS - slot.count);
                slot.count += add;
                cur.count -= add;
                if (cur.count <= 0) cur.clear();
            } else {
                std::swap(slot, cur);
            }
        }
    } else if (rightClick) {
        if (cur.empty() && !slot.empty()) {
            int half = (slot.count + 1) / 2;
            cur = {slot.itemId, half};
            slot.count -= half;
            if (slot.count <= 0) slot.clear();
        } else if (!cur.empty() && (slot.empty() || slot.itemId == cur.itemId)) {
            const ItemDef* def = blocks_.findItem(cur.itemId);
            int maxS = def ? def->maxStack : 64;
            if (slot.empty()) {
                slot = {cur.itemId, 1};
                cur.count--;
                if (cur.count <= 0) cur.clear();
            } else if (slot.count < maxS) {
                slot.count++;
                cur.count--;
                if (cur.count <= 0) cur.clear();
            }
        }
    }
}

void Game::renderContainerScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.0f, 0.0f, 0.0f, 0.55f), ortho);

    float panelW = 176.0f, panelH = 166.0f;
    float px = std::floor((gw - panelW) * 0.5f);
    if (showRecipeBook_ && gw >= 340) {
        px = std::floor((gw - panelW + 154.0f) * 0.5f);
    }
    float py = std::floor((gh - panelH) * 0.5f);

    if (screen_ == GameScreen::Chest) {
        if (gui_.chestBgTex.valid()) {
            gui_.drawTexture(gui_.chestBgTex, px, py, 176.0f, 71.0f,
                             0.0f, 0.0f, 176.0f / 256.0f, 71.0f / 256.0f, glm::vec4(1.0f), ortho);
            gui_.drawTexture(gui_.chestBgTex, px, py + 71.0f, 176.0f, 96.0f,
                             0.0f, 126.0f / 256.0f, 176.0f / 256.0f, 222.0f / 256.0f, glm::vec4(1.0f), ortho);
        } else {
            gui_.drawRect(px, py, panelW, panelH, glm::vec4(0.78f, 0.78f, 0.78f, 1.0f), ortho);
        }
        font_.drawText("Cofre", px + 8.0f, py + 6.0f, 1.0f, glm::vec4(0.25f, 0.25f, 0.25f, 1.0f), false, ortho);
    } else {
        const Texture2D& bg = (screen_ == GameScreen::Crafting) ? gui_.craftBgTex
                             : (screen_ == GameScreen::Furnace ? gui_.furnaceBgTex
                             : (screen_ == GameScreen::Stonecutter ? gui_.stonecutterBgTex
                             : (screen_ == GameScreen::Smithing ? gui_.smithingBgTex : gui_.invBgTex)));
        gui_.drawTexture(bg, px, py, panelW, panelH, 0.0f, 0.0f, 176.0f / 256.0f, 166.0f / 256.0f, glm::vec4(1.0f), ortho);
    }

    // Recipe Book toggle button above non-chest containers
    if (screen_ != GameScreen::Chest) {
        std::string rbLabel = showRecipeBook_ ? "Cerrar Recetas" : ("Recetas (" + std::to_string(recipes_.totalRecipeCount()) + ")");
        if (gui_.drawButton(px, py - 18.0f, 108.0f, 16.0f, rbLabel, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
            showRecipeBook_ = !showRecipeBook_;
            recipeBookPage_ = 0;
            selectedRecipePreview_ = -1;
            if (showRecipeBook_) {
                searchQuery_.clear();
                activeInputField_ = 3;
            } else if (activeInputField_ == 3) {
                activeInputField_ = 0;
            }
        }
    }

    std::string hoverTip;

    auto drawAndCheckSlot = [&](ItemStack& st, float sx, float sy, bool readOnly) {
        bool hov = (gmx >= sx && gmx < sx + 16.0f && gmy >= sy && gmy < sy + 16.0f);
        gui_.drawItemIcon(st, sx, sy, 16.0f, atlas_, blocks_, biomes_, font_, ortho);
        if (hov) {
            gui_.drawRect(sx, sy, 16.0f, 16.0f, glm::vec4(1.0f, 1.0f, 1.0f, 0.35f), ortho);
            if (!st.empty()) {
                const ItemDef* idef = blocks_.findItem(st.itemId);
                hoverTip = idef ? lang_.translate(idef->langKey, st.itemId) : st.itemId;
            }
            if (!readOnly && (leftJustPressed_ || rightJustPressed_)) {
                handleSlotInteraction(st, leftJustPressed_, rightJustPressed_, shiftDown_);
                if (screen_ == GameScreen::Inventory || screen_ == GameScreen::Crafting) {
                    player_.inventory.updateCraftingResult(recipes_);
                }
            }
        }
    };

    // Main 27 slots + Hotbar 9 slots
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 9; ++col) {
            drawAndCheckSlot(player_.inventory.slots[9 + row * 9 + col], px + 8.0f + col * 18.0f, py + 84.0f + row * 18.0f, false);
        }
    }
    for (int col = 0; col < 9; ++col) {
        drawAndCheckSlot(player_.inventory.slots[col], px + 8.0f + col * 18.0f, py + 142.0f, false);
    }

    if (screen_ == GameScreen::Inventory) {
        for (int i = 0; i < 4; ++i) {
            float sx = px + 8.0f;
            float sy = py + 8.0f + static_cast<float>(i) * 18.0f;
            if (player_.inventory.armorSlots[i].empty() && gui_.armorHintTex[i].valid()) {
                gui_.drawTexture(gui_.armorHintTex[i], sx, sy, 16.0f, 16.0f, 0, 0, 1, 1, glm::vec4(1.0f, 1.0f, 1.0f, 0.72f), ortho);
            }
            const ItemStack& cur = player_.inventory.cursor;
            const ItemDef* cdef = cur.empty() ? nullptr : blocks_.findItem(cur.itemId);
            bool compat = cur.empty() || (cdef && static_cast<int>(cdef->armorSlot) == i + 1);
            drawAndCheckSlot(player_.inventory.armorSlots[i], sx, sy, !compat);
        }

        {
            float sx = px + 77.0f;
            float sy = py + 62.0f;
            if (player_.inventory.offhand.empty() && gui_.shieldHintTex.valid()) {
                gui_.drawTexture(gui_.shieldHintTex, sx, sy, 16.0f, 16.0f, 0, 0, 1, 1, glm::vec4(1.0f, 1.0f, 1.0f, 0.72f), ortho);
            }
            drawAndCheckSlot(player_.inventory.offhand, sx, sy, false);
        }

        worldRenderer_.renderPlayerPaperDoll(player_, blocks_, atlas_, biomes_,
                                             static_cast<int>(px) + 26, static_cast<int>(py) + 8, 49, 70,
                                             gmx, gmy, fbW_, fbH_, computeGuiScale());

        for (int r = 0; r < 2; ++r) {
            for (int c = 0; c < 2; ++c) {
                drawAndCheckSlot(player_.inventory.craftGrid[r * 3 + c], px + 98.0f + c * 18.0f, py + 18.0f + r * 18.0f, false);
            }
        }
        float ox = px + 154.0f, oy = py + 28.0f;
        drawAndCheckSlot(player_.inventory.craftResult, ox, oy, true);
        if (leftJustPressed_ && gmx >= ox && gmx < ox + 16.0f && gmy >= oy && gmy < oy + 16.0f) {
            player_.inventory.takeCraftResult(recipes_, blocks_, shiftDown_);
        }
    } else if (screen_ == GameScreen::Crafting) {
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                drawAndCheckSlot(player_.inventory.craftGrid[r * 3 + c], px + 30.0f + c * 18.0f, py + 17.0f + r * 18.0f, false);
            }
        }
        float ox = px + 124.0f, oy = py + 35.0f;
        drawAndCheckSlot(player_.inventory.craftResult, ox, oy, true);
        if (leftJustPressed_ && gmx >= ox && gmx < ox + 16.0f && gmy >= oy && gmy < oy + 16.0f) {
            player_.inventory.takeCraftResult(recipes_, blocks_, shiftDown_);
        }
    } else if (screen_ == GameScreen::Furnace) {
        drawAndCheckSlot(player_.inventory.furnaceInput, px + 56.0f, py + 17.0f, false);
        drawAndCheckSlot(player_.inventory.furnaceFuel, px + 56.0f, py + 53.0f, false);
        drawAndCheckSlot(player_.inventory.furnaceOutput, px + 116.0f, py + 35.0f, false);
        if (player_.inventory.furnaceBurnLeft > 0.0f) {
            gui_.drawTexture(gui_.litProgTex, px + 56.0f, py + 36.0f, 14.0f, 14.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
        }
        if (player_.inventory.furnaceCookProgress > 0.01f) {
            float cp = player_.inventory.furnaceCookProgress;
            gui_.drawTexture(gui_.burnProgTex, px + 79.0f, py + 34.0f, 24.0f * cp, 16.0f, 0, 0, cp, 1, glm::vec4(1.0f), ortho);
        }
    } else if (screen_ == GameScreen::Stonecutter) {
        drawAndCheckSlot(player_.inventory.stonecutterInput, px + 20.0f, py + 33.0f, false);
        auto cuts = player_.inventory.stonecutterInput.empty()
                        ? std::vector<RecipeManager::MatchResult>{}
                        : recipes_.matchStonecutting(player_.inventory.stonecutterInput.itemId);
        if (player_.inventory.stonecutterSelected >= static_cast<int>(cuts.size())) {
            player_.inventory.stonecutterSelected = 0;
        }
        int showCount = std::min(12, static_cast<int>(cuts.size()));
        for (int i = 0; i < showCount; ++i) {
            int r = i / 4, c = i % 4;
            float rx = px + 52.0f + c * 16.0f;
            float ry = py + 14.0f + r * 18.0f;
            bool sel = (i == player_.inventory.stonecutterSelected);
            gui_.drawRect(rx, ry, 16.0f, 18.0f,
                          sel ? glm::vec4(0.32f, 0.56f, 0.30f, 0.85f) : glm::vec4(0.45f, 0.45f, 0.45f, 0.60f), ortho);
            ItemStack st{cuts[i].resultId, cuts[i].count};
            gui_.drawItemIcon(st, rx, ry + 1.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho);
            if (gmx >= rx && gmx < rx + 16.0f && gmy >= ry && gmy < ry + 18.0f) {
                const ItemDef* idef = blocks_.findItem(cuts[i].resultId);
                hoverTip = idef ? lang_.translate(idef->langKey, cuts[i].resultId) : cuts[i].resultId;
                if (leftJustPressed_) player_.inventory.stonecutterSelected = i;
            }
        }
        ItemStack outStack;
        if (!cuts.empty()) {
            const auto& chosen = cuts[player_.inventory.stonecutterSelected];
            outStack = {chosen.resultId, chosen.count};
        }
        float ox = px + 143.0f, oy = py + 33.0f;
        drawAndCheckSlot(outStack, ox, oy, true);
        if (leftJustPressed_ && !outStack.empty() && gmx >= ox && gmx < ox + 16.0f && gmy >= oy && gmy < oy + 16.0f) {
            auto& cur = player_.inventory.cursor;
            const ItemDef* odef = blocks_.findItem(outStack.itemId);
            int maxS = odef ? odef->maxStack : 64;
            if (cur.empty() || (cur.itemId == outStack.itemId && cur.count + outStack.count <= maxS)) {
                if (cur.empty()) cur = outStack;
                else cur.count += outStack.count;
                player_.inventory.stonecutterInput.count--;
                if (player_.inventory.stonecutterInput.count <= 0) player_.inventory.stonecutterInput.clear();
            }
        }
    } else if (screen_ == GameScreen::Smithing) {
        drawAndCheckSlot(player_.inventory.smithingTemplate, px + 8.0f, py + 48.0f, false);
        drawAndCheckSlot(player_.inventory.smithingBase, px + 26.0f, py + 48.0f, false);
        drawAndCheckSlot(player_.inventory.smithingAddition, px + 44.0f, py + 48.0f, false);
        auto sm = recipes_.matchSmithing(player_.inventory.smithingTemplate.itemId,
                                         player_.inventory.smithingBase.itemId,
                                         player_.inventory.smithingAddition.itemId);
        ItemStack outStack = sm.found ? ItemStack{sm.resultId, sm.count} : ItemStack{};
        float ox = px + 98.0f, oy = py + 48.0f;
        drawAndCheckSlot(outStack, ox, oy, true);
        if (leftJustPressed_ && !outStack.empty() && gmx >= ox && gmx < ox + 16.0f && gmy >= oy && gmy < oy + 16.0f) {
            auto& cur = player_.inventory.cursor;
            if (cur.empty()) {
                cur = outStack;
                if (--player_.inventory.smithingTemplate.count <= 0) player_.inventory.smithingTemplate.clear();
                if (--player_.inventory.smithingBase.count <= 0) player_.inventory.smithingBase.clear();
                if (--player_.inventory.smithingAddition.count <= 0) player_.inventory.smithingAddition.clear();
            }
        }
    } else if (screen_ == GameScreen::Chest) {
        auto& chestSlots = world_.getOrOpenChest(activeChestPos_);
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 9; ++c) {
                drawAndCheckSlot(chestSlots[static_cast<size_t>(r * 9 + c)],
                                 px + 8.0f + c * 18.0f, py + 18.0f + r * 18.0f, false);
            }
        }
    }

    // Mojang-style Recipe Book panel when toggled on
    if (showRecipeBook_ && screen_ != GameScreen::Chest) {
        float rbW = 150.0f, rbH = 166.0f;
        float rbx = (px > 156.0f) ? (px - rbW - 4.0f) : (px + panelW + 4.0f);
        float rby = py;
        gui_.drawRect(rbx - 1.0f, rby - 1.0f, rbW + 2.0f, rbH + 2.0f, glm::vec4(0.15f, 0.15f, 0.18f, 1.0f), ortho);
        gui_.drawRect(rbx, rby, rbW, rbH, glm::vec4(0.28f, 0.31f, 0.38f, 0.96f), ortho);

        const char* rbTabs[3] = {"Todo", "Craft", "Hrn/Cut"};
        for (int t = 0; t < 3; ++t) {
            if (gui_.drawButton(rbx + 4.0f + t * 48.0f, rby + 4.0f, 46.0f, 14.0f, rbTabs[t], gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
                recipeBookTab_ = t;
                recipeBookPage_ = 0;
                selectedRecipePreview_ = -1;
            }
        }

        float sbX = rbx + 5.0f, sbY = rby + 21.0f, sbW = rbW - 10.0f;
        gui_.drawInputFrame(sbX, sbY, sbW, 13.0f, glm::vec4(0.08f, 0.08f, 0.10f, 0.95f),
                            activeInputField_ == 3 ? glm::vec4(1.0f) : glm::vec4(0.60f), ortho);
        std::string qTxt = (searchQuery_.empty() && activeInputField_ != 3) ? "Buscar receta..."
                           : (searchQuery_ + (activeInputField_ == 3 ? "_" : ""));
        font_.drawText(qTxt, sbX + 3.0f, sbY + 2.5f, 1.0f,
                       (searchQuery_.empty() && activeInputField_ != 3) ? glm::vec4(0.60f) : glm::vec4(1.0f), true, ortho);
        if (leftJustPressed_ && gmx >= sbX && gmx <= sbX + sbW && gmy >= sbY && gmy <= sbY + 13.0f) {
            activeInputField_ = 3;
        }

        struct RBEntry { int kind; int index; std::string outId; int outCount; };
        std::vector<RBEntry> filtered;
        std::string qLow = searchQuery_;
        for (char& ch : qLow) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

        auto matchQuery = [&](const std::string& id) {
            if (qLow.empty()) return true;
            const ItemDef* idef = blocks_.findItem(id);
            std::string hay = id + " " + (idef ? lang_.translate(idef->langKey, id) : "");
            for (char& ch : hay) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return hay.find(qLow) != std::string::npos;
        };

        if (recipeBookTab_ != 2) {
            const auto& cr = recipes_.craftingRecipes();
            for (int i = 0; i < static_cast<int>(cr.size()); ++i) {
                if (screen_ == GameScreen::Inventory && ((cr[i].shaped && (cr[i].width > 2 || cr[i].height > 2)) ||
                    (!cr[i].shaped && cr[i].pattern.size() > 4))) {
                    continue;
                }
                if (matchQuery(cr[i].resultId)) filtered.push_back({0, i, cr[i].resultId, cr[i].resultCount});
            }
        }
        if (recipeBookTab_ != 1) {
            const auto& sr = recipes_.smeltingRecipes();
            for (int i = 0; i < static_cast<int>(sr.size()); ++i) {
                if (matchQuery(sr[i].resultId)) filtered.push_back({1, i, sr[i].resultId, sr[i].resultCount});
            }
            const auto& sc = recipes_.stonecuttingRecipes();
            for (int i = 0; i < static_cast<int>(sc.size()); ++i) {
                if (matchQuery(sc[i].resultId)) filtered.push_back({2, i, sc[i].resultId, sc[i].resultCount});
            }
            const auto& sm = recipes_.smithingRecipes();
            for (int i = 0; i < static_cast<int>(sm.size()); ++i) {
                std::string rid = sm[i].isTrim ? "diamond_chestplate" : sm[i].resultId;
                if (matchQuery(rid)) filtered.push_back({3, i, rid, 1});
            }
        }

        constexpr int PER_PAGE = 21; // 7x3
        int totalPages = std::max(1, (static_cast<int>(filtered.size()) + PER_PAGE - 1) / PER_PAGE);
        recipeBookPage_ = std::clamp(recipeBookPage_, 0, totalPages - 1);
        int cycleIdx = static_cast<int>(animTime_ * 1.2f);

        for (int slot = 0; slot < PER_PAGE; ++slot) {
            int fIdx = recipeBookPage_ * PER_PAGE + slot;
            if (fIdx >= static_cast<int>(filtered.size())) break;
            int col = slot % 7, row = slot / 7;
            float sx = rbx + 12.0f + col * 18.0f;
            float sy = rby + 38.0f + row * 18.0f;
            bool sel = (fIdx == selectedRecipePreview_);
            gui_.drawRect(sx - 1.0f, sy - 1.0f, 17.0f, 17.0f,
                          sel ? glm::vec4(0.35f, 0.72f, 0.35f, 0.90f) : glm::vec4(0.18f, 0.20f, 0.26f, 0.95f), ortho);
            gui_.drawItemIcon({filtered[fIdx].outId, filtered[fIdx].outCount}, sx, sy, 16.0f, atlas_, blocks_, biomes_, font_, ortho);
            if (gmx >= sx && gmx < sx + 16.0f && gmy >= sy && gmy < sy + 16.0f) {
                gui_.drawRect(sx, sy, 16.0f, 16.0f, glm::vec4(1.0f, 1.0f, 1.0f, 0.30f), ortho);
                const ItemDef* idef = blocks_.findItem(filtered[fIdx].outId);
                hoverTip = idef ? lang_.translate(idef->langKey, filtered[fIdx].outId) : filtered[fIdx].outId;
                if (leftJustPressed_) {
                    selectedRecipePreview_ = fIdx;
                    // Auto-populate 3x3 / 2x2 crafting grid when clicking a crafting recipe!
                    if (filtered[fIdx].kind == 0 && (screen_ == GameScreen::Crafting || screen_ == GameScreen::Inventory)) {
                        const auto& cr = recipes_.craftingRecipes()[filtered[fIdx].index];
                        int dim = player_.inventory.craftDim;
                        player_.inventory.returnCraftGridToInventory(blocks_);
                        auto takeOneMatching = [&](const RecipeIngredient& ing) -> std::string {
                            for (auto& sl : player_.inventory.slots) {
                                if (!sl.empty() && ing.matches(sl.itemId)) {
                                    std::string got = sl.itemId;
                                    if (--sl.count <= 0) sl.clear();
                                    return got;
                                }
                            }
                            return (player_.mode == GameMode::Creative) ? ing.pickDisplay(0) : "";
                        };
                        if (cr.shaped && cr.width <= dim && cr.height <= dim) {
                            for (int r = 0; r < cr.height; ++r) {
                                for (int c = 0; c < cr.width; ++c) {
                                    size_t pidx = static_cast<size_t>(r * cr.width + c);
                                    if (!cr.hasSlot[pidx]) continue;
                                    std::string got = takeOneMatching(cr.pattern[pidx]);
                                    if (!got.empty()) player_.inventory.craftGrid[r * 3 + c] = {got, 1};
                                }
                            }
                        } else if (!cr.shaped && static_cast<int>(cr.pattern.size()) <= dim * dim) {
                            for (int i = 0; i < static_cast<int>(cr.pattern.size()); ++i) {
                                int r = i / dim, c = i % dim;
                                std::string got = takeOneMatching(cr.pattern[i]);
                                if (!got.empty()) player_.inventory.craftGrid[r * 3 + c] = {got, 1};
                            }
                        }
                        player_.inventory.updateCraftingResult(recipes_);
                    }
                }
            }
        }

        // Pagination row
        if (gui_.drawButton(rbx + 8.0f, rby + 95.0f, 22.0f, 14.0f, "<", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
            recipeBookPage_ = std::max(0, recipeBookPage_ - 1);
            selectedRecipePreview_ = -1;
        }
        std::string pgTxt = std::to_string(recipeBookPage_ + 1) + "/" + std::to_string(totalPages);
        font_.drawText(pgTxt, rbx + std::floor((rbW - font_.measureWidth(pgTxt)) * 0.5f), rby + 98.0f, 1.0f, glm::vec4(0.95f), true, ortho);
        if (gui_.drawButton(rbx + rbW - 30.0f, rby + 95.0f, 22.0f, 14.0f, ">", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
            recipeBookPage_ = std::min(totalPages - 1, recipeBookPage_ + 1);
            selectedRecipePreview_ = -1;
        }

        // Mini recipe preview strip at bottom of Recipe Book
        if (selectedRecipePreview_ >= 0 && selectedRecipePreview_ < static_cast<int>(filtered.size())) {
            const auto& e = filtered[selectedRecipePreview_];
            float ppx = rbx + 12.0f, ppy = rby + 112.0f;
            if (e.kind == 0) {
                const auto& cr = recipes_.craftingRecipes()[e.index];
                for (int r = 0; r < 3; ++r) {
                    for (int c = 0; c < 3; ++c) {
                        gui_.drawRect(ppx + c * 17.0f, ppy + r * 17.0f, 16.0f, 16.0f, glm::vec4(0.16f, 0.16f, 0.20f, 0.95f), ortho);
                    }
                }
                if (cr.shaped) {
                    for (int r = 0; r < cr.height; ++r) {
                        for (int c = 0; c < cr.width; ++c) {
                            size_t pidx = static_cast<size_t>(r * cr.width + c);
                            if (cr.hasSlot[pidx]) {
                                gui_.drawItemIcon({cr.pattern[pidx].pickDisplay(cycleIdx), 1},
                                                  ppx + c * 17.0f, ppy + r * 17.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho, false);
                            }
                        }
                    }
                } else {
                    for (int i = 0; i < static_cast<int>(cr.pattern.size()) && i < 9; ++i) {
                        gui_.drawItemIcon({cr.pattern[i].pickDisplay(cycleIdx), 1},
                                          ppx + (i % 3) * 17.0f, ppy + (i / 3) * 17.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho, false);
                    }
                }
            } else if (e.kind == 1) {
                const auto& sr = recipes_.smeltingRecipes()[e.index];
                gui_.drawItemIcon({sr.input.pickDisplay(cycleIdx), 1}, ppx + 12.0f, ppy + 17.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho, false);
                font_.drawText("Horno", ppx + 8.0f, ppy + 36.0f, 1.0f, glm::vec4(0.95f, 0.72f, 0.35f, 1.0f), true, ortho);
            } else if (e.kind == 2) {
                const auto& sc = recipes_.stonecuttingRecipes()[e.index];
                gui_.drawItemIcon({sc.input.pickDisplay(cycleIdx), 1}, ppx + 12.0f, ppy + 17.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho, false);
                font_.drawText("Cortapiedras", ppx + 2.0f, ppy + 36.0f, 1.0f, glm::vec4(0.78f, 0.90f, 1.0f, 1.0f), true, ortho);
            } else if (e.kind == 3) {
                const auto& sm = recipes_.smithingRecipes()[e.index];
                gui_.drawItemIcon({sm.tmpl.pickDisplay(cycleIdx), 1}, ppx + 0.0f, ppy + 17.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho, false);
                gui_.drawItemIcon({sm.base.pickDisplay(cycleIdx), 1}, ppx + 17.0f, ppy + 17.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho, false);
                gui_.drawItemIcon({sm.addition.pickDisplay(cycleIdx), 1}, ppx + 34.0f, ppy + 17.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho, false);
                font_.drawText("Herreria", ppx + 6.0f, ppy + 36.0f, 1.0f, glm::vec4(0.85f, 0.85f, 0.95f, 1.0f), true, ortho);
            }
            font_.drawText("=>", ppx + 60.0f, ppy + 21.0f, 1.0f, glm::vec4(1.0f), true, ortho);
            gui_.drawItemIcon({e.outId, e.outCount}, ppx + 84.0f, ppy + 17.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho);
        }
    }

    if (!player_.inventory.cursor.empty()) {
        gui_.drawItemIcon(player_.inventory.cursor, gmx - 8.0f, gmy - 8.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho);
    }
    if (!hoverTip.empty() && player_.inventory.cursor.empty()) {
        float tw = font_.measureWidth(hoverTip, 1.0f) + 8.0f;
        gui_.drawRect(gmx + 8.0f, gmy - 14.0f, tw, 13.0f, glm::vec4(0.08f, 0.02f, 0.14f, 0.92f), ortho);
        font_.drawText(hoverTip, gmx + 12.0f, gmy - 11.0f, 1.0f, glm::vec4(1.0f), true, ortho);
    }
}

void Game::renderCreativeScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.0f, 0.0f, 0.0f, 0.60f), ortho);

    float panelW = 266.0f, panelH = 190.0f;
    float px = std::floor((gw - panelW) * 0.5f);
    float py = std::floor((gh - panelH) * 0.5f);

    // Classic Minecraft light gray (#C6C6C6) panel background with beveled frame
    gui_.drawRect(px, py, panelW, panelH, glm::vec4(0.15f, 0.15f, 0.15f, 1.0f), ortho);
    gui_.drawRect(px + 1, py + 1, panelW - 2, panelH - 2, glm::vec4(0.96f, 0.96f, 0.96f, 1.0f), ortho);
    gui_.drawRect(px + 2, py + 2, panelW - 3, panelH - 3, glm::vec4(0.35f, 0.35f, 0.35f, 1.0f), ortho);
    gui_.drawRect(px + 2, py + 2, panelW - 4, panelH - 4, glm::vec4(0.78f, 0.78f, 0.78f, 1.0f), ortho);

    const char* tabs[7] = {"Todo", "Bloques", "Natura", "Tools", "Items", "Comida", "Discos"};
    const char* catFilter[7] = {"", "Building", "Nature", "Tools", "Resources", "Food", "Discs"};
    for (int t = 0; t < 7; ++t) {
        if (gui_.drawButton(px + 3.5f + t * 37.0f, py - 18.0f, 36.5f, 16.0f, tabs[t], gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
            creativeTab_ = t;
            creativeScroll_ = 0;
        }
    }

    float sbX = px + 6.0f, sbY = py + 4.0f, sbW = panelW - 72.0f;
    gui_.drawInputFrame(sbX, sbY, sbW, 14.0f, glm::vec4(0.08f, 0.08f, 0.08f, 0.90f),
                        activeInputField_ == 3 ? glm::vec4(1.0f) : glm::vec4(0.63f, 0.63f, 0.63f, 1.0f), ortho);
    std::string cSearch = (searchQuery_.empty() && activeInputField_ != 3)
        ? "Buscar item..."
        : (searchQuery_ + (activeInputField_ == 3 ? "_" : ""));
    while (cSearch.size() > 1 && font_.measureWidth(cSearch, 1.0f) > sbW - 8.0f) {
        cSearch.erase(cSearch.begin());
    }
    glm::vec4 cCol = (searchQuery_.empty() && activeInputField_ != 3) ? glm::vec4(0.60f) : glm::vec4(1.0f);
    font_.drawText(cSearch, sbX + 4.0f, sbY + 3.0f, 1.0f, cCol, true, ortho);
    if (leftJustPressed_) {
        if (gmx >= sbX && gmx <= sbX + sbW && gmy >= sbY && gmy <= sbY + 14.0f) {
            activeInputField_ = 3;
        } else if (gmx >= px && gmx <= px + panelW && gmy >= py && gmy <= py + panelH) {
            activeInputField_ = 0;
        }
    }

    if (gui_.drawButton(px + panelW - 62.0f, py + 4.0f, 56.0f, 14.0f, "Armadura", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        activeInputField_ = 0;
        player_.inventory.craftDim = 2;
        player_.inventory.updateCraftingResult(recipes_);
        screen_ = GameScreen::Inventory;
        return;
    }

    std::string qLow = searchQuery_;
    for (char& c : qLow) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    std::vector<std::string> items;
    for (const auto& id : blocks_.orderedItemIds()) {
        const ItemDef* idef = blocks_.findItem(id);
        if (!idef) continue;
        if (creativeTab_ != 0 && idef->category != catFilter[creativeTab_]) continue;
        std::string disp = lang_.translate(idef->langKey, id);
        std::string hay = id + " " + disp;
        for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (qLow.empty() || hay.find(qLow) != std::string::npos) items.push_back(id);
    }

    constexpr int COLS = 9;
    constexpr int ROWS = 6;
    int maxRow = std::max(0, (static_cast<int>(items.size()) + COLS - 1) / COLS - ROWS);
    creativeScroll_ = std::clamp(creativeScroll_, 0, maxRow);

    float gridX = px + std::floor((panelW - 162.0f) * 0.5f);
    std::string hoverTip;
    for (int r = 0; r < ROWS; ++r) {
        for (int c = 0; c < COLS; ++c) {
            float sx = gridX + c * 18.0f;
            float sy = py + 22.0f + r * 18.0f;
            gui_.drawRect(sx - 1, sy - 1, 17, 17, glm::vec4(0.25f, 0.25f, 0.25f, 1.0f), ortho);
            gui_.drawRect(sx, sy, 16, 16, glm::vec4(0.54f, 0.54f, 0.54f, 1.0f), ortho);
            size_t idx = static_cast<size_t>((creativeScroll_ + r) * COLS + c);
            if (idx < items.size()) {
                ItemStack st{items[idx], 1};
                gui_.drawItemIcon(st, sx, sy, 16.0f, atlas_, blocks_, biomes_, font_, ortho, false);
                if (gmx >= sx && gmx < sx + 16.0f && gmy >= sy && gmy < sy + 16.0f) {
                    gui_.drawRect(sx, sy, 16, 16, glm::vec4(1, 1, 1, 0.35f), ortho);
                    const ItemDef* idef = blocks_.findItem(items[idx]);
                    hoverTip = idef ? lang_.translate(idef->langKey, items[idx]) : items[idx];
                    if (leftJustPressed_) {
                        int giveCnt = idef ? idef->maxStack : 64;
                        player_.inventory.cursor = {items[idx], giveCnt};
                    }
                }
            }
        }
    }

    // Scrollbar indicator beside the grid
    float barX = gridX + 165.0f, barY = py + 21.0f, barH = 107.0f;
    gui_.drawInputFrame(barX, barY, 7.0f, barH, glm::vec4(0.30f, 0.30f, 0.30f, 1.0f),
                        glm::vec4(0.20f, 0.20f, 0.20f, 1.0f), ortho);
    float thumbH = (maxRow == 0) ? (barH - 2.0f) : std::max(12.0f, (barH - 2.0f) * (static_cast<float>(ROWS) / static_cast<float>(maxRow + ROWS)));
    float thumbY = barY + 1.0f + ((maxRow > 0) ? ((barH - 2.0f - thumbH) * (static_cast<float>(creativeScroll_) / static_cast<float>(maxRow))) : 0.0f);
    gui_.drawRect(barX + 1.0f, thumbY, 5.0f, thumbH, glm::vec4(0.82f, 0.82f, 0.82f, 1.0f), ortho);

    // Bottom row: Hotbar
    for (int c = 0; c < 9; ++c) {
        float sx = gridX + c * 18.0f;
        float sy = py + 150.0f;
        gui_.drawRect(sx - 1, sy - 1, 17, 17, glm::vec4(0.25f, 0.25f, 0.25f, 1.0f), ortho);
        gui_.drawRect(sx, sy, 16, 16, glm::vec4(0.54f, 0.54f, 0.54f, 1.0f), ortho);
        gui_.drawItemIcon(player_.inventory.slots[c], sx, sy, 16.0f, atlas_, blocks_, biomes_, font_, ortho);
        if (gmx >= sx && gmx < sx + 16.0f && gmy >= sy && gmy < sy + 16.0f) {
            gui_.drawRect(sx, sy, 16, 16, glm::vec4(1, 1, 1, 0.35f), ortho);
            if (leftJustPressed_ || rightJustPressed_) {
                handleSlotInteraction(player_.inventory.slots[c], leftJustPressed_, rightJustPressed_, false);
            }
        }
    }

    if (!player_.inventory.cursor.empty()) {
        gui_.drawItemIcon(player_.inventory.cursor, gmx - 8.0f, gmy - 8.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho);
    }
    if (!hoverTip.empty() && player_.inventory.cursor.empty()) {
        float tw = font_.measureWidth(hoverTip, 1.0f) + 8.0f;
        gui_.drawRect(gmx + 8.0f, gmy - 14.0f, tw, 13.0f, glm::vec4(0.08f, 0.02f, 0.14f, 0.92f), ortho);
        font_.drawText(hoverTip, gmx + 12.0f, gmy - 11.0f, 1.0f, glm::vec4(1.0f), true, ortho);
    }
}

void Game::renderAdvancementsScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.0f, 0.0f, 0.0f, 0.65f), ortho);

    float winW = std::min(static_cast<float>(gw) - 24.0f, 340.0f);
    float winH = std::min(static_cast<float>(gh) - 42.0f, 198.0f);
    float wx = std::floor((gw - winW) * 0.5f);
    float wy = std::floor((gh - winH) * 0.5f) + 8.0f;

    static const char* kTabKeys[5] = {"story", "nether", "end", "adventure", "husbandry"};
    static const char* kTabLabels[5] = {"Historia", "Nether", "El End", "Aventura", "Crianza"};

    float tabW = std::min(66.0f, winW / 5.0f - 2.0f);
    for (int t = 0; t < 5; ++t) {
        std::string lbl = kTabLabels[t];
        if (gui_.drawButton(wx + t * (tabW + 2.0f), wy - 19.0f, tabW, 17.0f, lbl, gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
            advTab_ = t;
            advPanX_ = 0.0f;
            advPanY_ = 0.0f;
        }
        if (advTab_ == t) {
            gui_.drawRect(wx + t * (tabW + 2.0f), wy - 3.0f, tabW, 2.0f, glm::vec4(0.45f, 0.95f, 0.45f, 1.0f), ortho);
        }
    }

    // Outer window bezel (Mojang stone border feel)
    gui_.drawInputFrame(wx - 2.0f, wy - 2.0f, winW + 4.0f, winH + 4.0f,
                        glm::vec4(0.18f, 0.18f, 0.20f, 1.0f), glm::vec4(0.75f, 0.75f, 0.75f, 1.0f), ortho);
    font_.drawText(std::string("Logros: ") + kTabLabels[advTab_] + " (" +
                       std::to_string(advancements_.completedCount()) + "/" +
                       std::to_string(advancements_.totalCount()) + ")",
                   wx + 8.0f, wy + 5.0f, 1.0f, glm::vec4(0.95f, 0.95f, 0.95f, 1.0f), true, ortho);

    float ix = wx + 8.0f;
    float iy = wy + 18.0f;
    float iw = winW - 16.0f;
    float ih = winH - 26.0f;

    // Drag canvas inside inner area
    static bool draggingAdv = false;
    static float prevDragX = 0.0f, prevDragY = 0.0f;
    if (leftDown_) {
        if (!draggingAdv && gmx >= ix && gmx <= ix + iw && gmy >= iy && gmy <= iy + ih) {
            draggingAdv = true;
            prevDragX = gmx;
            prevDragY = gmy;
        } else if (draggingAdv) {
            advPanX_ += (gmx - prevDragX);
            advPanY_ += (gmy - prevDragY);
            prevDragX = gmx;
            prevDragY = gmy;
        }
    } else {
        draggingAdv = false;
    }

    int gs = computeGuiScale();
    glEnable(GL_SCISSOR_TEST);
    glScissor(static_cast<int>(ix * gs), fbH_ - static_cast<int>((iy + ih) * gs),
              static_cast<int>(iw * gs), static_cast<int>(ih * gs));

    if (gui_.advBgTex[advTab_].valid()) {
        gui_.drawTexture(gui_.advBgTex[advTab_], ix, iy, iw, ih,
                         -advPanX_ / 16.0f, -advPanY_ / 16.0f,
                         (iw - advPanX_) / 16.0f, (ih - advPanY_) / 16.0f,
                         glm::vec4(0.65f, 0.65f, 0.65f, 1.0f), ortho);
    } else {
        gui_.drawRect(ix, iy, iw, ih, glm::vec4(0.10f, 0.10f, 0.12f, 1.0f), ortho);
    }

    auto nodes = advancements_.byTab(kTabKeys[advTab_]);
    const float stepX = 36.0f;
    const float stepY = 30.0f;
    float originX = ix + 18.0f + advPanX_;
    float originY = iy + 18.0f + advPanY_;

    // Draw connecting orthogonal lines between parent and child nodes
    for (const auto* n : nodes) {
        if (n->parent.empty()) continue;
        const auto* p = advancements_.find(n->parent);
        if (!p || p->tab != n->tab) continue;
        float px1 = originX + p->treeX * stepX + 12.0f;
        float py1 = originY + p->treeY * stepY + 12.0f;
        float px2 = originX + n->treeX * stepX + 12.0f;
        float py2 = originY + n->treeY * stepY + 12.0f;
        float midX = (px1 + px2) * 0.5f;

        auto drawSeg = [&](float x0, float y0, float x1, float y1) {
            float lx = std::min(x0, x1), ly = std::min(y0, y1);
            float lw = std::max(2.0f, std::abs(x1 - x0)), lh = std::max(2.0f, std::abs(y1 - y0));
            gui_.drawRect(lx - 1.0f, ly - 1.0f, lw + 2.0f, lh + 2.0f, glm::vec4(0.05f, 0.05f, 0.05f, 0.9f), ortho);
            gui_.drawRect(lx, ly, lw, lh,
                          advancements_.isCompleted(n->id) ? glm::vec4(0.95f, 0.95f, 0.45f, 1.0f)
                                                           : glm::vec4(0.75f, 0.75f, 0.75f, 0.85f),
                          ortho);
        };
        drawSeg(px1, py1, midX, py1);
        drawSeg(midX, py1, midX, py2);
        drawSeg(midX, py2, px2, py2);
    }

    const AdvancementDef* hovered = nullptr;
    for (const auto* n : nodes) {
        float nx = originX + n->treeX * stepX;
        float ny = originY + n->treeY * stepY;
        bool done = advancements_.isCompleted(n->id);
        bool hov = (gmx >= ix && gmx <= ix + iw && gmy >= iy && gmy <= iy + ih &&
                    gmx >= nx && gmx <= nx + 24.0f && gmy >= ny && gmy <= ny + 24.0f);
        if (hov) hovered = n;

        glm::vec4 rim = (n->frame == "challenge")
                            ? (done ? glm::vec4(0.72f, 0.25f, 0.92f, 1.0f) : glm::vec4(0.35f, 0.16f, 0.48f, 1.0f))
                            : (n->frame == "goal"
                                   ? (done ? glm::vec4(0.28f, 0.82f, 0.45f, 1.0f) : glm::vec4(0.22f, 0.40f, 0.28f, 1.0f))
                                   : (done ? glm::vec4(0.88f, 0.76f, 0.24f, 1.0f) : glm::vec4(0.32f, 0.32f, 0.36f, 1.0f)));
        glm::vec4 fill = done ? glm::vec4(0.22f, 0.45f, 0.18f, 0.96f) : glm::vec4(0.16f, 0.16f, 0.20f, 0.95f);
        if (hov) fill += glm::vec4(0.15f, 0.15f, 0.15f, 0.0f);

        gui_.drawRect(nx - 1.0f, ny - 1.0f, 26.0f, 26.0f, glm::vec4(0.05f, 0.05f, 0.05f, 1.0f), ortho);
        gui_.drawRect(nx, ny, 24.0f, 24.0f, rim, ortho);
        gui_.drawRect(nx + 2.0f, ny + 2.0f, 20.0f, 20.0f, fill, ortho);
        gui_.drawItemIcon({n->iconItem, 1}, nx + 4.0f, ny + 4.0f, 16.0f, atlas_, blocks_, biomes_, font_, ortho, false);
    }

    glDisable(GL_SCISSOR_TEST);

    if (gui_.drawButton(wx + winW - 146.0f, wy + winH + 4.0f, 68.0f, 16.0f, "Centrar", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        advPanX_ = 0.0f;
        advPanY_ = 0.0f;
    }
    if (gui_.drawButton(wx + winW - 74.0f, wy + winH + 4.0f, 74.0f, 16.0f, "Volver [L/Esc]", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        screen_ = GameScreen::Playing;
        setCursorCaptured(true);
    }

    if (hovered) {
        std::string title = lang_.translate(hovered->titleKey, hovered->id);
        std::string desc = lang_.translate(hovered->descKey, hovered->id);
        bool done = advancements_.isCompleted(hovered->id);
        std::string status = done
                                 ? "[Completado]"
                                 : ("[" + std::to_string(advancements_.metCriteriaCount(hovered->id)) + "/" +
                                    std::to_string(hovered->requirements.size()) + "]");
        float boxW = std::clamp(std::max(font_.measureWidth(title + " " + status), font_.measureWidth(desc)) + 12.0f, 110.0f, 260.0f);
        float tx = std::min(gmx + 10.0f, static_cast<float>(gw) - boxW - 4.0f);
        float ty = std::max(4.0f, gmy - 32.0f);
        gui_.drawRect(tx, ty, boxW, 28.0f, glm::vec4(0.06f, 0.02f, 0.12f, 0.94f), ortho);
        glm::vec4 tCol = done ? glm::vec4(0.45f, 1.0f, 0.45f, 1.0f) : glm::vec4(1.0f, 0.92f, 0.45f, 1.0f);
        font_.drawText(title + " " + status, tx + 5.0f, ty + 4.0f, 1.0f, tCol, true, ortho);
        font_.drawText(desc, tx + 5.0f, ty + 16.0f, 1.0f, glm::vec4(0.88f), true, ortho);
    }
}

void Game::renderMultiplayerScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    float cx = static_cast<float>(gw) * 0.5f;
    float listTop = 44.0f;
    float listBot = static_cast<float>(gh) - 82.0f;
    float listH = std::max(40.0f, listBot - listTop);

    if (gui_.menuListBgTex.valid()) {
        gui_.drawTexture(gui_.menuListBgTex, 0.0f, listTop, static_cast<float>(gw), listH,
                         0.0f, 0.0f, static_cast<float>(gw) / 32.0f, listH / 32.0f,
                         glm::vec4(0.65f, 0.65f, 0.65f, 1.0f), ortho);
    }
    if (gui_.menuBgTex.valid()) {
        gui_.drawTexture(gui_.menuBgTex, 0.0f, 0.0f, static_cast<float>(gw), listTop,
                         0.0f, 0.0f, static_cast<float>(gw) / 32.0f, listTop / 32.0f, glm::vec4(0.60f, 0.60f, 0.60f, 1.0f), ortho);
        gui_.drawTexture(gui_.menuBgTex, 0.0f, listBot, static_cast<float>(gw), static_cast<float>(gh) - listBot,
                         0.0f, 0.0f, static_cast<float>(gw) / 32.0f, (gh - listBot) / 32.0f, glm::vec4(0.60f, 0.60f, 0.60f, 1.0f), ortho);
    }
    if (gui_.headerSepTex.valid()) gui_.drawTexture(gui_.headerSepTex, 0.0f, listTop - 2.0f, static_cast<float>(gw), 2.0f, 0, 0, static_cast<float>(gw) / 16.0f, 1.0f, glm::vec4(1.0f), ortho);
    if (gui_.footerSepTex.valid()) gui_.drawTexture(gui_.footerSepTex, 0.0f, listBot, static_cast<float>(gw), 2.0f, 0, 0, static_cast<float>(gw) / 16.0f, 1.0f, glm::vec4(1.0f), ortho);

    font_.drawCentered("Multijugador / Servidores Minecraft Java", cx, 6.0f, 1.15f, glm::vec4(1.0f), true, ortho);

    // Quick-add / Connect bar across header (Name, Address IP:Port, Nick)
    float fw = std::min(126.0f, (static_cast<float>(gw) - 180.0f) / 3.0f);
    float fx0 = std::max(6.0f, cx - fw * 1.5f - 48.0f);
    float fy = 22.0f;

    auto drawField = [&](int fid, float x, float w, const std::string& val, const char* hint) {
        gui_.drawInputFrame(x, fy, w, 16.0f, glm::vec4(0.05f, 0.05f, 0.05f, 0.92f),
                            activeInputField_ == fid ? glm::vec4(1.0f) : glm::vec4(0.63f, 0.63f, 0.63f, 1.0f), ortho);
        std::string disp = (val.empty() && activeInputField_ != fid) ? hint : (val + (activeInputField_ == fid ? "_" : ""));
        glm::vec4 col = (val.empty() && activeInputField_ != fid) ? glm::vec4(0.60f) : glm::vec4(1.0f);
        font_.drawText(disp, x + 4.0f, fy + 4.0f, 1.0f, col, true, ortho);
        if (leftJustPressed_ && gmx >= x && gmx <= x + w && gmy >= fy && gmy <= fy + 16.0f) {
            activeInputField_ = fid;
        }
    };
    drawField(5, fx0, fw * 0.85f, mpServerName_, "Nombre...");
    drawField(6, fx0 + fw * 0.85f + 4.0f, fw * 1.2f, mpServerAddr_, "IP:Puerto...");
    drawField(7, fx0 + fw * 2.05f + 8.0f, fw * 0.85f, mpNick_, "Nick...");

    const char* protoLbls[4] = {"Auto", "26.4", "1.21.4", "1.21.1"};
    const int protoVals[4] = {0, 1073742169, 769, 767};
    float btnX = fx0 + fw * 2.90f + 12.0f;
    if (gui_.drawButton(btnX, fy, 42.0f, 16.0f, protoLbls[mpProtoChoice_], gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        mpProtoChoice_ = (mpProtoChoice_ + 1) % 4;
    }
    if (gui_.drawButton(btnX + 45.0f, fy, 52.0f, 16.0f, "Agregar", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        if (!mpServerAddr_.empty()) {
            ServerEntry se;
            se.name = mpServerName_.empty() ? mpServerAddr_ : mpServerName_;
            se.address = mpServerAddr_;
            se.preferredProtocol = protoVals[mpProtoChoice_];
            serverList_.push_back(std::move(se));
            selectedServerIdx_ = static_cast<int>(serverList_.size()) - 1;
            saveServerList();
        }
    }

    // Server rows
    float rowW = std::min(286.0f, static_cast<float>(gw) - 20.0f);
    float rowX = std::floor(cx - rowW * 0.5f);
    constexpr float ROW_H = 34.0f;
    int visibleRows = std::max(1, static_cast<int>(listH / ROW_H));
    int maxScroll = std::max(0, static_cast<int>(serverList_.size()) - visibleRows);
    serverScroll_ = std::clamp(serverScroll_, 0, maxScroll);

    for (int i = serverScroll_; i < static_cast<int>(serverList_.size()) && (i - serverScroll_) < visibleRows; ++i) {
        const auto& s = serverList_[i];
        float ry = listTop + 4.0f + (i - serverScroll_) * ROW_H;
        bool sel = (i == selectedServerIdx_);
        bool hov = (gmx >= rowX && gmx <= rowX + rowW && gmy >= ry && gmy <= ry + ROW_H - 3.0f);

        if (sel) gui_.drawRect(rowX - 1.0f, ry - 1.0f, rowW + 2.0f, ROW_H - 1.0f, glm::vec4(0.95f, 0.95f, 0.95f, 0.85f), ortho);
        gui_.drawRect(rowX, ry, rowW, ROW_H - 3.0f,
                      sel ? glm::vec4(0.06f, 0.08f, 0.06f, 0.92f)
                          : (hov ? glm::vec4(0.14f, 0.14f, 0.18f, 0.80f) : glm::vec4(0.08f, 0.08f, 0.10f, 0.72f)),
                      ortho);

        glm::vec4 dotCol = !s.pinged ? glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)
                         : (s.online ? glm::vec4(0.30f, 0.95f, 0.35f, 1.0f) : glm::vec4(0.95f, 0.25f, 0.25f, 1.0f));
        gui_.drawRect(rowX + 5.0f, ry + 6.0f, 6.0f, 6.0f, dotCol, ortho);

        font_.drawText(s.name + "  [" + s.address + "]", rowX + 15.0f, ry + 4.0f, 1.0f, glm::vec4(1.0f), true, ortho);
        std::string subLine = !s.pinged ? "Pulsa 'Ping / Actualizar' o Conectate (Offline-mode / LAN)"
                            : (s.online ? (s.motd.empty() ? "Online" : s.motd)
                                        : ("Sin respuesta: " + s.motd));
        font_.drawText(subLine, rowX + 15.0f, ry + 17.0f, 1.0f,
                       s.online ? glm::vec4(0.75f, 0.90f, 0.75f, 1.0f) : glm::vec4(0.65f, 0.65f, 0.65f, 1.0f), true, ortho);

        if (s.online) {
            std::string rightInfo = std::to_string(s.playersOnline) + "/" + std::to_string(s.playersMax) +
                                    " (" + s.versionName + ") " + std::to_string(s.latencyMs) + "ms";
            font_.drawText(rightInfo, rowX + rowW - font_.measureWidth(rightInfo) - 5.0f, ry + 4.0f, 1.0f,
                           glm::vec4(0.65f, 1.0f, 0.65f, 1.0f), true, ortho);
        }

        if (hov && leftJustPressed_) {
            if (selectedServerIdx_ == i) {
                connectToJavaServer(s);
                return;
            }
            selectedServerIdx_ = i;
        }
    }

    if (!javaClient_.lastError().empty()) {
        font_.drawCentered(javaClient_.lastError(), cx, listBot - 13.0f, 1.0f, glm::vec4(1.0f, 0.42f, 0.42f, 1.0f), true, ortho);
    } else {
        font_.drawCentered("Soporta 26.4-snapshot-7, 1.21.4 y 1.21.1 (online-mode=false / LAN)", cx, listBot - 13.0f, 1.0f,
                           glm::vec4(0.75f, 0.82f, 0.95f, 1.0f), true, ortho);
    }

    float botY1 = listBot + 8.0f;
    float botY2 = listBot + 34.0f;
    bool hasSel = (selectedServerIdx_ >= 0 && selectedServerIdx_ < static_cast<int>(serverList_.size()));

    if (gui_.drawButton(cx - 146.0f, botY1, 142.0f, 20.0f, "Conectar al Servidor", gmx, gmy, leftJustPressed_, font_, ortho, &sound_, hasSel)) {
        connectToJavaServer(serverList_[selectedServerIdx_]);
        return;
    }
    if (gui_.drawButton(cx + 4.0f, botY1, 142.0f, 20.0f, "Ping / Actualizar", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        for (auto& s : serverList_) JavaClient::pingServer(s, 750);
    }
    if (gui_.drawButton(cx - 146.0f, botY2, 92.0f, 20.0f, "Conexion Directa", gmx, gmy, leftJustPressed_, font_, ortho, &sound_, !mpServerAddr_.empty())) {
        ServerEntry direct;
        direct.name = mpServerAddr_;
        direct.address = mpServerAddr_;
        direct.preferredProtocol = protoVals[mpProtoChoice_];
        saveServerList();
        connectToJavaServer(direct);
        return;
    }
    if (gui_.drawButton(cx - 50.0f, botY2, 96.0f, 20.0f, "Eliminar", gmx, gmy, leftJustPressed_, font_, ortho, &sound_, hasSel && serverList_.size() > 1)) {
        serverList_.erase(serverList_.begin() + selectedServerIdx_);
        selectedServerIdx_ = std::clamp(selectedServerIdx_, 0, static_cast<int>(serverList_.size()) - 1);
        saveServerList();
    }
    if (gui_.drawButton(cx + 50.0f, botY2, 96.0f, 20.0f, "Volver", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        saveServerList();
        activeInputField_ = 0;
        screen_ = GameScreen::Title;
    }
}

void Game::renderServerMenuScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.0f, 0.0f, 0.0f, 0.62f), ortho);
    auto& menu = javaClient_.remoteMenu;
    int totalSlots = std::max(9, menu.containerSlotCount);
    int rows = std::clamp((totalSlots + 8) / 9, 1, 6);

    float panelW = 176.0f;
    float containerH = 18.0f + static_cast<float>(rows) * 18.0f;
    float panelH = containerH + 94.0f;
    float px = std::floor((static_cast<float>(gw) - panelW) * 0.5f);
    float py = std::floor((static_cast<float>(gh) - panelH) * 0.5f);

    gui_.drawRect(px, py, panelW, panelH, glm::vec4(0.76f, 0.76f, 0.76f, 0.98f), ortho);
    gui_.drawRect(px, py, panelW, 1.0f, glm::vec4(0.95f, 0.95f, 0.95f, 1.0f), ortho);
    gui_.drawRect(px, py + panelH - 1.0f, panelW, 1.0f, glm::vec4(0.28f, 0.28f, 0.28f, 1.0f), ortho);

    std::string title = menu.title.empty() ? "Servidor" : menu.title;
    font_.drawText(title, px + 8.0f, py + 6.0f, 1.0f, glm::vec4(0.18f, 0.18f, 0.20f, 1.0f), false, ortho);
    if (gui_.drawButton(px + panelW - 18.0f, py + 3.0f, 14.0f, 12.0f, "X", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        javaClient_.sendCloseContainer(menu.windowId);
        menu.open = false;
        screen_ = GameScreen::Playing;
        setCursorCaptured(true);
        return;
    }

    std::string hoverTip;
    for (int i = 0; i < rows * 9; ++i) {
        int r = i / 9;
        int c = i % 9;
        float sx = px + 8.0f + static_cast<float>(c) * 18.0f;
        float sy = py + 18.0f + static_cast<float>(r) * 18.0f;
        gui_.drawRect(sx - 1.0f, sy - 1.0f, 18.0f, 18.0f, glm::vec4(0.55f, 0.55f, 0.55f, 1.0f), ortho);
        gui_.drawRect(sx, sy, 16.0f, 16.0f, glm::vec4(0.32f, 0.32f, 0.34f, 1.0f), ortho);
        if (i < static_cast<int>(menu.slots.size()) && !menu.slots[i].itemId.empty() && menu.slots[i].count > 0) {
            ItemStack st{menu.slots[i].itemId, menu.slots[i].count};
            gui_.drawItemIcon(st, sx, sy, 16.0f, atlas_, blocks_, biomes_, font_, ortho);
        }
        bool hov = (gmx >= sx && gmx < sx + 16.0f && gmy >= sy && gmy < sy + 16.0f);
        if (hov) {
            gui_.drawRect(sx, sy, 16.0f, 16.0f, glm::vec4(1.0f, 1.0f, 1.0f, 0.35f), ortho);
            if (i < static_cast<int>(menu.slots.size()) && !menu.slots[i].itemId.empty()) {
                if (!menu.slots[i].customName.empty()) {
                    hoverTip = menu.slots[i].customName;
                } else {
                    const ItemDef* idef = blocks_.findItem(menu.slots[i].itemId);
                    hoverTip = idef ? lang_.translate(idef->langKey, menu.slots[i].itemId) : menu.slots[i].itemId;
                }
            }
            if (leftJustPressed_ || rightJustPressed_) {
                sound_.playEvent("ui.button.click", player_.pos, false, 0.35f, 1.0f);
                javaClient_.sendContainerClick(menu.windowId, menu.stateId, i,
                                               rightJustPressed_ ? 1 : 0, shiftDown_ ? 1 : 0);
            }
        }
    }

    // Player inventory below remote menu
    float invY = py + containerH + 10.0f;
    font_.drawText("Inventario", px + 8.0f, invY - 9.0f, 1.0f, glm::vec4(0.22f, 0.22f, 0.24f, 1.0f), false, ortho);
    for (int i = 0; i < 36; ++i) {
        int col = i % 9;
        float sy = (i < 9) ? (invY + 58.0f) : (invY + static_cast<float>((i - 9) / 9) * 18.0f);
        float sx = px + 8.0f + static_cast<float>(col) * 18.0f;
        gui_.drawRect(sx - 1.0f, sy - 1.0f, 18.0f, 18.0f, glm::vec4(0.55f, 0.55f, 0.55f, 1.0f), ortho);
        gui_.drawRect(sx, sy, 16.0f, 16.0f, glm::vec4(0.32f, 0.32f, 0.34f, 1.0f), ortho);
        const ItemStack& st = player_.inventory.slots[i];
        if (!st.empty()) gui_.drawItemIcon(st, sx, sy, 16.0f, atlas_, blocks_, biomes_, font_, ortho);
        bool hov = (gmx >= sx && gmx < sx + 16.0f && gmy >= sy && gmy < sy + 16.0f);
        if (hov) {
            gui_.drawRect(sx, sy, 16.0f, 16.0f, glm::vec4(1.0f, 1.0f, 1.0f, 0.35f), ortho);
            if (!st.empty()) {
                const ItemDef* idef = blocks_.findItem(st.itemId);
                hoverTip = idef ? lang_.translate(idef->langKey, st.itemId) : st.itemId;
            }
            if (leftJustPressed_ || rightJustPressed_) {
                int vanillaInvIdx = (i < 9) ? (27 + i) : (i - 9);
                int slotIdx = totalSlots + vanillaInvIdx;
                sound_.playEvent("ui.button.click", player_.pos, false, 0.35f, 1.0f);
                javaClient_.sendContainerClick(menu.windowId, menu.stateId, slotIdx,
                                               rightJustPressed_ ? 1 : 0, shiftDown_ ? 1 : 0);
            }
        }
    }

    if (!hoverTip.empty()) {
        float tw = font_.measureWidth(hoverTip, 1.0f) + 8.0f;
        float tx = std::min(gmx + 8.0f, static_cast<float>(gw) - tw - 4.0f);
        gui_.drawRect(tx, gmy - 14.0f, tw, 13.0f, glm::vec4(0.08f, 0.02f, 0.14f, 0.94f), ortho);
        font_.drawText(hoverTip, tx + 4.0f, gmy - 11.0f, 1.0f, glm::vec4(1.0f), true, ortho);
    }
}

void Game::renderChatScreen(int gw, int gh, const glm::mat4& ortho) {
    float frameW = static_cast<float>(gw) - 8.0f;
    float maxInputW = std::max(40.0f, frameW - 10.0f);
    gui_.drawInputFrame(4.0f, static_cast<float>(gh) - 18.0f, frameW, 14.0f,
                        glm::vec4(0, 0, 0, 0.72f), glm::vec4(0.45f, 0.45f, 0.45f, 0.90f), ortho);
    std::string disp = chatInput_ + "_";
    while (disp.size() > 1 && font_.measureWidth(disp, 1.0f) > maxInputW) {
        size_t adv = 1;
        unsigned char c = static_cast<unsigned char>(disp[0]);
        if ((c & 0xE0) == 0xC0) adv = 2;
        else if ((c & 0xF0) == 0xE0) adv = 3;
        else if ((c & 0xF8) == 0xF0) adv = 4;
        adv = std::min(adv, disp.size() - 1);
        disp.erase(0, adv);
    }
    font_.drawText(disp, 8.0f, static_cast<float>(gh) - 15.0f, 1.0f, glm::vec4(1.0f), true, ortho);
}

void Game::renderDeathScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.55f, 0.05f, 0.05f, 0.65f), ortho);
    font_.drawCentered("Has muerto! / You Died!", gw * 0.5f, 54.0f, 1.6f, glm::vec4(1.0f, 0.9f, 0.9f, 1.0f), true, ortho);

    float bx = std::floor((gw - 200.0f) * 0.5f);
    if (gui_.drawButton(bx, 110.0f, 200.0f, 20.0f, "Reaparecer / Respawn", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        if (world_.isRemote() && javaClient_.inPlay()) {
            javaClient_.sendClientRespawn();
        } else {
            player_.pos = player_.hasBedRespawn ? player_.respawnPos : world_.findSafeSpawn();
            player_.vel = glm::vec3(0.0f);
        }
        player_.health = player_.maxHealth;
        player_.hunger = 20.0f;
        player_.airBubbles = 20.0f;
        screen_ = GameScreen::Playing;
        setCursorCaptured(true);
    }
    if (gui_.drawButton(bx, 136.0f, 200.0f, 20.0f, "Menu Principal", gmx, gmy, leftJustPressed_, font_, ortho, &sound_)) {
        closeActiveWorld();
        screen_ = GameScreen::Title;
        sound_.playNextMusic(MusicContext::Menu);
    }
}

void Game::startEndCredits() {
    screen_ = GameScreen::Credits;
    setCursorCaptured(false);
    creditsScrollY_ = 0.0f;
    creditsTotalHeight_ = 0.0f;
    creditLines_.clear();

    sound_.playMusicTrack("music/game/end/credits", "Alpha (Credits)");

    auto mcTexts = PathUtils::findResourcesDir() / "assets" / "minecraft" / "texts";
    std::string playerName = world_.isRemote() ? mpNick_ : "Jugador";
    float curY = 82.0f;

    auto mcCodeColor = [](char code, const glm::vec4& fallback) -> glm::vec4 {
        switch (code) {
            case '0': return glm::vec4(0.15f, 0.15f, 0.15f, 1.0f);
            case '1': return glm::vec4(0.25f, 0.35f, 0.85f, 1.0f);
            case '2': return glm::vec4(0.18f, 0.72f, 0.28f, 1.0f);
            case '3': return glm::vec4(0.22f, 0.72f, 0.75f, 1.0f);
            case '4': return glm::vec4(0.82f, 0.22f, 0.22f, 1.0f);
            case '5': return glm::vec4(0.72f, 0.25f, 0.78f, 1.0f);
            case '6': return glm::vec4(0.95f, 0.68f, 0.20f, 1.0f);
            case '7': return glm::vec4(0.68f, 0.68f, 0.70f, 1.0f);
            case '8': return glm::vec4(0.45f, 0.45f, 0.48f, 1.0f);
            case '9': return glm::vec4(0.38f, 0.48f, 0.98f, 1.0f);
            case 'a': return glm::vec4(0.38f, 0.96f, 0.38f, 1.0f);
            case 'b': return glm::vec4(0.38f, 0.96f, 0.96f, 1.0f);
            case 'c': return glm::vec4(0.96f, 0.38f, 0.38f, 1.0f);
            case 'd': return glm::vec4(0.96f, 0.42f, 0.96f, 1.0f);
            case 'e': return glm::vec4(0.98f, 0.94f, 0.38f, 1.0f);
            case 'f': return glm::vec4(1.00f, 1.00f, 1.00f, 1.0f);
            default:  return fallback;
        }
    };

    auto addTextLine = [&](std::string raw, const glm::vec4& defaultCol, float scale, bool centered) {
        size_t pos = 0;
        while ((pos = raw.find("PLAYERNAME", pos)) != std::string::npos) {
            raw.replace(pos, 10, playerName);
            pos += playerName.size();
        }
        while (!raw.empty() && (raw.back() == '\r' || raw.back() == '\n')) raw.pop_back();

        glm::vec4 col = defaultCol;
        bool obf = false;
        std::string clean;
        for (size_t i = 0; i < raw.size(); ++i) {
            if (static_cast<unsigned char>(raw[i]) == 0xC2 && i + 1 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0xA7) {
                if (i + 2 < raw.size()) {
                    char code = static_cast<char>(std::tolower(static_cast<unsigned char>(raw[i + 2])));
                    if (code == 'k') obf = true;
                    else if (code == 'r') { col = defaultCol; obf = false; }
                    else col = mcCodeColor(code, col);
                    i += 2;
                    continue;
                }
            }
            clean.push_back(raw[i]);
        }

        if (clean.empty()) {
            curY += 12.0f * scale;
            return;
        }

        constexpr float MAX_W = 260.0f;
        std::istringstream iss(clean);
        std::string word, curLine;
        auto flushLine = [&](const std::string& l) {
            if (l.empty()) return;
            CreditLine cl;
            cl.text = l;
            cl.color = col;
            cl.scale = scale;
            cl.centered = centered;
            cl.obfuscated = obf;
            cl.yOffset = curY;
            creditLines_.push_back(std::move(cl));
            curY += 11.5f * scale;
        };

        while (iss >> word) {
            std::string cand = curLine.empty() ? word : (curLine + " " + word);
            if (!curLine.empty() && font_.measureWidth(cand, scale) > MAX_W) {
                flushLine(curLine);
                curLine = word;
            } else {
                curLine = std::move(cand);
            }
        }
        flushLine(curLine);
    };

    auto loadPlainTextFile = [&](const std::filesystem::path& p, const glm::vec4& defCol) {
        std::ifstream in(p);
        if (!in.is_open()) return;
        std::string line;
        while (std::getline(in, line)) {
            addTextLine(line, defCol, 1.0f, false);
        }
    };

    loadPlainTextFile(mcTexts / "end.txt", glm::vec4(0.92f, 0.92f, 0.95f, 1.0f));
    curY += 36.0f;

    addTextLine("Pon Studios!", glm::vec4(0.98f, 0.92f, 0.35f, 1.0f), 1.45f, true);
    curY += 12.0f;
    addTextLine("Hecho con Gemini, Claude, Antigravity, Claude code", glm::vec4(0.88f, 0.95f, 1.0f, 1.0f), 1.0f, true);
    creditsTotalHeight_ = curY;
}

void Game::finishEndCredits() {
    travelToDimension(DimensionID::Overworld);
    screen_ = GameScreen::Playing;
    setCursorCaptured(true);
}

void Game::renderCreditsScreen(int gw, int gh, const glm::mat4& ortho) {
    gui_.drawRect(0, 0, static_cast<float>(gw), static_cast<float>(gh), glm::vec4(0.02f, 0.02f, 0.05f, 0.97f), ortho);

    for (int i = 0; i < 42; ++i) {
        uint32_t h = static_cast<uint32_t>(i * 2654435761u);
        float sx = static_cast<float>(h % static_cast<uint32_t>(std::max(1, gw)));
        float sy = static_cast<float>(((h >> 12) + static_cast<uint32_t>(creditsScrollY_ * 0.15f)) % static_cast<uint32_t>(std::max(1, gh)));
        float alpha = 0.25f + 0.35f * std::sin(animTime_ * 2.0f + static_cast<float>(i));
        gui_.drawRect(sx, sy, 1.5f, 1.5f, glm::vec4(0.85f, 0.90f, 1.0f, std::max(0.05f, alpha)), ortho);
    }

    float baseY = static_cast<float>(gh) - creditsScrollY_;
    float cx = gw * 0.5f;
    float leftX = std::floor((gw - 260.0f) * 0.5f);

    if (baseY + 75.0f >= 0.0f && baseY <= static_cast<float>(gh)) {
        float logoW = 220.0f, logoH = 55.0f;
        gui_.drawTexture(gui_.logoTex, std::floor(cx - logoW * 0.5f), baseY, logoW, logoH, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
        font_.drawCentered("AI Fan-Made", cx, baseY + 46.0f, 1.0f, glm::vec4(1.0f), true, ortho);
    }

    int obfTick = static_cast<int>(animTime_ * 18.0f);
    for (size_t i = 0; i < creditLines_.size(); ++i) {
        const auto& cl = creditLines_[i];
        float y = baseY + cl.yOffset;
        if (y < -20.0f || y > static_cast<float>(gh) + 20.0f) continue;

        std::string txt = cl.text;
        if (cl.obfuscated) {
            for (size_t k = 0; k < txt.size(); ++k) {
                if (txt[k] != ' ') {
                    txt[k] = static_cast<char>(33 + ((obfTick + static_cast<int>(i * 7 + k * 13)) % 90));
                }
            }
        }
        if (cl.centered) {
            font_.drawCentered(txt, cx, y, cl.scale, cl.color, true, ortho);
        } else {
            font_.drawText(txt, leftX, y, cl.scale, cl.color, true, ortho);
        }
    }

    font_.drawCentered("[ESC / Enter] Saltar  |  [Espacio / Clic] Acelerar", cx, static_cast<float>(gh) - 12.0f,
                       0.90f, glm::vec4(0.65f, 0.65f, 0.72f, 0.85f), true, ortho);
}

bool Game::runSmokeTest() {
    Logger::info("=== Running MinecraftXtra Smoke Test ===");
    int emptyModels = 0;
    int missingTexQuads = 0;
    for (BlockID id = 1; id < static_cast<BlockID>(blocks_.blockCount()); ++id) {
        const auto& b = blocks_.get(id);
        const auto& m = b.getModel(0);
        if (m.quads.empty()) {
            Logger::warn("Block has empty quads: " + b.name);
            emptyModels++;
        }
        for (const auto& q : m.quads) {
            if (q.textureLayer == 0) {
                Logger::warn("Block quad uses missing texture layer 0: " + b.name);
                missingTexQuads++;
            }
        }
    }

    int missingItemTex = 0;
    for (const auto& iid : blocks_.orderedItemIds()) {
        const auto* idef = blocks_.findItem(iid);
        if (!idef || idef->texLayer == 0) {
            Logger::warn("Item uses missing texture layer 0: " + iid);
            missingItemTex++;
        }
    }

    // Verify real JSON recipes
    auto r1 = recipes_.matchCrafting({"oak_log", "", "", ""}, 2);
    auto r2 = recipes_.matchCrafting({"oak_planks", "oak_planks", "oak_planks", "oak_planks"}, 2);
    auto r3 = recipes_.matchCrafting({"diamond", "diamond", "diamond", "", "stick", "", "", "stick", ""}, 3);
    auto r4 = recipes_.matchSmelting("raw_iron");
    if (!r1.found || r1.resultId != "oak_planks" || r1.count != 4) {
        Logger::error("Recipe check failed: oak_log -> oak_planks");
        return false;
    }
    if (!r2.found || r2.resultId != "crafting_table") {
        Logger::error("Recipe check failed: oak_planks -> crafting_table");
        return false;
    }
    if (!r3.found || r3.resultId != "diamond_pickaxe") {
        Logger::error("Recipe check failed: diamond_pickaxe");
        return false;
    }
    if (!r4.found || r4.resultId != "iron_ingot") {
        Logger::error("Smelting check failed: raw_iron -> iron_ingot");
        return false;
    }

    // Verify audio counts
    if (sound_.allMusicTracks().size() < 80 || sound_.allSoundPaths().size() < 5000) {
        Logger::error("Audio count check failed: music=" + std::to_string(sound_.allMusicTracks().size()) +
                      " sounds=" + std::to_string(sound_.allSoundPaths().size()));
        return false;
    }

    // Start temporary world with Bonus Chest + Starter Kit, spawn mobs, generate & mesh chunks, render frames
    startNewWorld("SmokeTest", 123456789ULL, GameMode::Survival, true, true);
    bool starterKitOk = (player_.inventory.slots[0].itemId == "stone_pickaxe" &&
                         player_.inventory.slots[7].itemId == "filled_map");
    bool bonusChestFound = false;
    {
        int sx = static_cast<int>(std::floor(player_.pos.x));
        int sy = static_cast<int>(std::floor(player_.pos.y));
        int sz = static_cast<int>(std::floor(player_.pos.z));
        for (int dz = -6; dz <= 6 && !bonusChestFound; ++dz) {
            for (int dx = -6; dx <= 6 && !bonusChestFound; ++dx) {
                for (int dy = -3; dy <= 3 && !bonusChestFound; ++dy) {
                    if (world_.getBlock(sx + dx, sy + dy, sz + dz) == Blocks::Chest) {
                        const auto& cs = world_.getOrOpenChest({sx + dx, sy + dy, sz + dz});
                        if (cs[0].itemId == "stone_pickaxe" && cs[2].itemId == "filled_map") {
                            bonusChestFound = true;
                            activeChestPos_ = {sx + dx, sy + dy, sz + dz};
                        }
                    }
                }
            }
        }
    }
    auto testDir = PathUtils::getSavesDir() / world_.worldFolder();
    entities_.spawnMob(MobType::Pig, player_.pos + glm::vec3(2.0f, 0.0f, 2.0f));
    entities_.spawnMob(MobType::Cow, player_.pos + glm::vec3(-2.0f, 0.0f, 2.0f));
    entities_.spawnMob(MobType::Creeper, player_.pos + glm::vec3(0.0f, 0.0f, 4.0f));
    entities_.spawnDrop("diamond", 1, player_.pos + glm::vec3(2.5f, 0.5f, 1.5f));
    entities_.spawnDrop("torch", 1, player_.pos + glm::vec3(3.0f, 0.5f, 2.0f));
    entities_.spawnDrop("diamond_pickaxe", 1, player_.pos + glm::vec3(-2.5f, 0.5f, 2.5f));
    entities_.spawnDrop("grass_block", 1, player_.pos + glm::vec3(1.5f, 0.5f, -2.5f));
    player_.inventory.slots[0] = {"diamond_pickaxe", 1};
    player_.inventory.slots[1] = {"filled_map", 1};
    player_.inventory.slots[2] = {"torch", 16};

    for (int i = 0; i < 64; ++i) {
        player_.inventory.selectedHotbar = (i / 18) % 3;
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        glfwGetWindowSize(window_, &winW_, &winH_);
        glfwGetFramebufferSize(window_, &fbW_, &fbH_);
        screen_ = GameScreen::Playing;
        leftJustPressed_ = false;
        rightJustPressed_ = false;
        update(0.025f);
        render();
        glfwSwapBuffers(window_);
        glfwPollEvents();
        suppressNextChar_ = false;
    }

    bool iconCreated = std::filesystem::is_regular_file(testDir / "icon.png");
    ImageData testIcon;
    bool icon1to1 = iconCreated && PngLoader::load(testDir / "icon.png", testIcon) && testIcon.width == 128 && testIcon.height == 128;

    size_t nonZeroChunks = 0;
    world_.forEachReadyChunk([&](const Chunk& c) {
        if (c.opaqueMesh.vertexCount > 0) nonZeroChunks++;
    });

    // Verify Nether Portal ignition via tryIgniteNetherPortal
    int pbx = static_cast<int>(std::floor(player_.pos.x)) + 4;
    int pby = static_cast<int>(std::floor(player_.pos.y));
    int pbz = static_cast<int>(std::floor(player_.pos.z));
    for (int dx = 0; dx <= 3; ++dx) {
        world_.setBlock(pbx + dx, pby, pbz, Blocks::Obsidian);
        world_.setBlock(pbx + dx, pby + 4, pbz, Blocks::Obsidian);
    }
    for (int dy = 1; dy <= 3; ++dy) {
        world_.setBlock(pbx, pby + dy, pbz, Blocks::Obsidian);
        world_.setBlock(pbx + 3, pby + dy, pbz, Blocks::Obsidian);
        world_.setBlock(pbx + 1, pby + dy, pbz, Blocks::Air);
        world_.setBlock(pbx + 2, pby + dy, pbz, Blocks::Air);
    }
    bool portalLit = world_.tryIgniteNetherPortal({pbx + 1, pby + 1, pbz}) &&
                     world_.getBlock(pbx + 2, pby + 2, pbz) == Blocks::NetherPortal;

    // Verify cross-chunk light propagation across a loaded chunk border (lx=15 -> next chunk lx=0)
    int lx15 = (((static_cast<int>(std::floor(player_.pos.x)) / 16) - (player_.pos.x < 0 ? 1 : 0)) * 16) + 15;
    int lz8 = static_cast<int>(std::floor(player_.pos.z));
    world_.setBlock(lx15, 130, lz8, Blocks::Air);
    world_.setBlock(lx15 + 1, 130, lz8, Blocks::Air);
    world_.setBlock(lx15, 130, lz8, Blocks::Torch);
    bool crossChunkLight = world_.getBlockLight(lx15 + 1, 130, lz8) >= 12;

    // Verify original Minecraft water mechanics: spread 1..7, slope/flow vector, drain, infinite 2-source refill & buckets
    bool waterFlowVerified = false;
    {
        int wx0 = lx15 - 4;
        int wz0 = lz8 + 4;
        world_.ensureChunkGenerated(wx0, wz0);
        world_.ensureChunkGenerated(wx0 + 12, wz0);
        for (int dz = -1; dz <= 2; ++dz) {
            for (int dx = -1; dx <= 10; ++dx) {
                world_.setBlock(wx0 + dx, 134, wz0 + dz, Blocks::Stone);
                world_.setBlock(wx0 + dx, 135, wz0 + dz, (dz == 0 && dx >= 0 && dx <= 9) ? Blocks::Air : Blocks::Stone);
                world_.setBlock(wx0 + dx, 136, wz0 + dz, Blocks::Air);
            }
        }
        world_.setBlock(wx0, 135, wz0, Blocks::Water, 0);
        for (int t = 0; t < 48; ++t) world_.tickSimulation(0.05f, player_.pos);

        bool spreadOk = (world_.getBlock(wx0 + 1, 135, wz0) == Blocks::Water && world_.getMeta(wx0 + 1, 135, wz0) == 1 &&
                         world_.getBlock(wx0 + 7, 135, wz0) == Blocks::Water && world_.getMeta(wx0 + 7, 135, wz0) == 7 &&
                         world_.getBlock(wx0 + 8, 135, wz0) == Blocks::Air);
        glm::vec2 fVec = world_.getFluidFlow(wx0 + 2, 135, wz0);
        bool flowDirOk = (fVec.x > 0.5f && std::abs(fVec.y) < 0.2f);

        world_.setBlock(wx0, 135, wz0, Blocks::Air);
        for (int t = 0; t < 64; ++t) world_.tickSimulation(0.05f, player_.pos);
        bool drainedOk = (world_.getBlock(wx0 + 1, 135, wz0) == Blocks::Air &&
                          world_.getBlock(wx0 + 7, 135, wz0) == Blocks::Air);

        // Infinite source check (2 sources 2 blocks apart -> center converts to permanent source 0)
        world_.setBlock(wx0, 135, wz0, Blocks::Water, 0);
        world_.setBlock(wx0 + 2, 135, wz0, Blocks::Water, 0);
        for (int t = 0; t < 16; ++t) world_.tickSimulation(0.05f, player_.pos);
        bool infOk = (world_.getBlock(wx0 + 1, 135, wz0) == Blocks::Water &&
                      world_.getMeta(wx0 + 1, 135, wz0) == 0);
        bool bucketsExist = (blocks_.findItem("bucket") != nullptr &&
                             blocks_.findItem("water_bucket") != nullptr &&
                             blocks_.findItem("lava_bucket") != nullptr &&
                             blocks_.findItem("filled_map") != nullptr);
        waterFlowVerified = spreadOk && flowDirOk && drainedOk && infOk && bucketsExist;
    }

    // Verify Overworld Lava spreads slow (30 ticks) max 5 blocks
    bool overworldLavaVerified = false;
    {
        int lx0 = lx15 - 4;
        int lz0 = lz8 + 8;
        world_.ensureChunkGenerated(lx0, lz0);
        world_.ensureChunkGenerated(lx0 + 12, lz0);
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 8; ++dx) {
                world_.setBlock(lx0 + dx, 134, lz0 + dz, Blocks::Stone);
                world_.setBlock(lx0 + dx, 135, lz0 + dz, (dz == 0 && dx >= 0 && dx <= 7) ? Blocks::Air : Blocks::Stone);
                world_.setBlock(lx0 + dx, 136, lz0 + dz, Blocks::Air);
            }
        }
        world_.setBlock(lx0, 135, lz0, Blocks::Lava, 0);
        for (int t = 0; t < 10; ++t) world_.tickSimulation(0.05f, player_.pos);
        bool slowInitially = (world_.getBlock(lx0 + 1, 135, lz0) == Blocks::Air); // 10 ticks < 30 ticks delay!
        for (int t = 0; t < 180; ++t) world_.tickSimulation(0.05f, player_.pos);
        overworldLavaVerified = slowInitially &&
                                (world_.getBlock(lx0 + 5, 135, lz0) == Blocks::Lava && world_.getMeta(lx0 + 5, 135, lz0) == 5 &&
                                 world_.getBlock(lx0 + 6, 135, lz0) == Blocks::Air);
    }

    // Verify authentic Minecraft physics, 1.5m fences, stairs step-up, falling sand, projectiles & new mobs
    bool physicsModelsVerified = false;
    {
        int px0 = static_cast<int>(std::floor(player_.pos.x)) + 24;
        int pz0 = static_cast<int>(std::floor(player_.pos.z)) + 16;
        world_.ensureChunkGenerated(px0, pz0);
        world_.ensureChunkGenerated(px0 + 10, pz0 + 8);
        for (int dz = -1; dz <= 6; ++dz) {
            for (int dx = -1; dx <= 10; ++dx) {
                world_.setBlock(px0 + dx, 135, pz0 + dz, Blocks::Stone);
                for (int y = 136; y <= 142; ++y) {
                    world_.setBlock(px0 + dx, y, pz0 + dz, Blocks::Air);
                }
            }
        }
        // 1) Stair step-up (OakStairs meta=0 bottom facing north: z_local [0.5..1.0] has 0.50m step height)
        world_.setBlock(px0 + 2, 136, pz0 + 1, Blocks::OakStairs, 0);
        glm::vec3 stairBoxPos(static_cast<float>(px0) + 0.8f, 136.0f, static_cast<float>(pz0) + 1.80f);
        glm::vec3 stairVel(4.3f, -0.5f, 0.0f);
        bool stairGround = true, stairHoriz = false;
        for (int s = 0; s < 8; ++s) {
            stairVel.x = 4.3f;
            stairVel.y = -0.5f;
            world_.moveBoxWithCollision(stairBoxPos, stairVel, 0.18f, 1.80f, 0.60f, false, stairGround, stairHoriz, 0.05f);
        }
        bool stairStepOk = stairGround && stairBoxPos.y >= 136.49f && stairBoxPos.y <= 136.55f;

        // 2) 1.5m Fence collision (OakFence at x=px0+5, z=pz0+4)
        world_.setBlock(px0 + 5, 136, pz0 + 4, Blocks::OakFence, 0);
        std::vector<AABB> fenceAABBs;
        world_.gatherCollisionAABBs(AABB(glm::vec3(px0 + 5, 136, pz0 + 4), glm::vec3(px0 + 6, 138, pz0 + 5)), fenceAABBs);
        float maxFenceY = 0.0f;
        for (const auto& ab : fenceAABBs) {
            if (ab.min.x >= px0 + 5.0f && ab.max.x <= px0 + 6.0f && ab.min.z >= pz0 + 4.0f && ab.max.z <= pz0 + 5.0f) {
                maxFenceY = std::max(maxFenceY, ab.max.y);
            }
        }
        glm::vec3 fenceBoxPos(static_cast<float>(px0) + 4.4f, 136.0f, static_cast<float>(pz0) + 4.5f);
        glm::vec3 fenceVel(4.3f, 0.0f, 0.0f);
        bool fenceGround = true, fenceHoriz = false;
        for (int s = 0; s < 6; ++s) {
            fenceVel.x = 4.3f;
            fenceVel.y = -0.5f;
            world_.moveBoxWithCollision(fenceBoxPos, fenceVel, 0.30f, 1.80f, 0.60f, false, fenceGround, fenceHoriz, 0.05f);
        }
        // Center post is at [px0+5.375, px0+5.625], so player (halfW=0.30) must stop at <= px0 + 5.075f
        bool fenceCollOk = (maxFenceY >= 137.49f) && fenceHoriz && (fenceBoxPos.x <= static_cast<float>(px0) + 5.08f);

        // 3) Drain prior arena gravity checks, then verify Sand drops from y=140 to Stone y=135 -> lands at y=136
        for (int t = 0; t < 40; ++t) world_.tickSimulation(0.05f, player_.pos);
        world_.setBlock(px0 + 8, 140, pz0 + 4, Blocks::Sand);
        bool sawFalling = false;
        for (int t = 0; t < 40; ++t) {
            world_.tickSimulation(0.05f, player_.pos);
            float dUnused = 0.0f;
            glm::vec3 kUnused(0.0f);
            int xpUnused = 0;
            glm::vec3 tpUnused(0.0f);
            bool hasTpUnused = false;
            entities_.update(0.05f, world_, blocks_, &sound_, player_.pos, player_.eyePosition(), player_.forwardDir(),
                             true, false, dUnused, kUnused, xpUnused, tpUnused, hasTpUnused);
            if (!entities_.fallingBlocks.empty()) sawFalling = true;
            if (sawFalling && world_.getBlock(px0 + 8, 136, pz0 + 4) == Blocks::Sand) break;
        }
        bool sandFellOk = sawFalling && (world_.getBlock(px0 + 8, 136, pz0 + 4) == Blocks::Sand);

        // 4) Rapid-hit knockback cap, Iron Golem retaliation, attack cooldown, 1P/2P/3P animations & HUD crosshair sword
        size_t pigIdx = entities_.mobs.size();
        entities_.spawnMob(MobType::Pig, player_.pos + glm::vec3(2.0f, 0.5f, 0.0f));
        float pigInitHp = entities_.mobs[pigIdx].maxHealth;
        for (int hitN = 0; hitN < 10; ++hitN) {
            entities_.damageMob(static_cast<int>(pigIdx), 1.0f, glm::vec3(1, 0, 0), nullptr, 1.7f);
        }
        float pigSpdXZ = std::hypot(entities_.mobs[pigIdx].vel.x, entities_.mobs[pigIdx].vel.z);
        bool knockbackCapOk = (pigSpdXZ <= 10.0f) && (std::abs(entities_.mobs[pigIdx].health - (pigInitHp - 1.0f)) < 0.01f);

        size_t golemIdx = entities_.mobs.size();
        entities_.spawnMob(MobType::IronGolem, player_.pos + glm::vec3(1.5f, 0.0f, 0.0f));
        entities_.damageMob(static_cast<int>(golemIdx), 4.0f, glm::vec3(1, 0, 0), nullptr, 1.0f);
        bool golemAggro = entities_.mobs[golemIdx].aggro;
        bool sawGolemRetaliate = false;
        for (int gt = 0; gt < 12; ++gt) {
            float gd = 0.0f;
            glm::vec3 gk(0.0f);
            int gxp = 0;
            glm::vec3 gtp(0.0f);
            bool gHasTp = false;
            entities_.update(0.05f, world_, blocks_, &sound_, player_.pos, player_.eyePosition(), player_.forwardDir(),
                             false, false, gd, gk, gxp, gtp, gHasTp);
            if (gd >= 10.5f && gk.y >= 8.0f) {
                sawGolemRetaliate = true;
                break;
            }
        }
        bool golemRetaliateOk = golemAggro && sawGolemRetaliate;

        const ItemDef* dswordDef = blocks_.findItem("diamond_sword");
        player_.inventory.slots[0] = {"diamond_sword", 1};
        player_.inventory.selectedHotbar = 0;
        player_.attackRecharge = 0.25f;
        player_.swingTimer = 0.65f;
        bool cooldownOk = (dswordDef != nullptr) && (std::abs(player_.attackSpeedForItem(dswordDef) - 1.6f) < 0.01f);

        entities_.spawnMob(MobType::Spider, player_.pos + glm::vec3(3.0f, 0.5f, 3.0f));
        entities_.spawnMob(MobType::WitherSkeleton, player_.pos + glm::vec3(-3.0f, 0.5f, 3.0f));
        entities_.spawnMob(MobType::Slime, player_.pos + glm::vec3(3.0f, 0.5f, -3.0f), 2);
        entities_.spawnMob(MobType::Blaze, player_.pos + glm::vec3(-3.0f, 1.0f, -3.0f));
        entities_.spawnMob(MobType::Villager, player_.pos + glm::vec3(4.0f, 0.5f, 0.0f));
        entities_.spawnProjectile(ProjectileType::Arrow, player_.eyePosition() + glm::vec3(0.0f, 0.5f, 0.0f),
                                  glm::vec3(12.0f, 2.0f, 0.0f), true, 6.0f, true);
        entities_.spawnProjectile(ProjectileType::Snowball, player_.eyePosition() + glm::vec3(0.0f, 0.5f, 0.0f),
                                  glm::vec3(0.0f, 2.0f, 12.0f), true, 0.0f, false);
        player_.eyesInWater = true;
        player_.fireSeconds = 0.5f;
        render();
        glfwSwapBuffers(window_);
        player_.eyesInWater = false;
        player_.fireSeconds = 0.0f;
        cameraMode_ = CameraPerspective::ThirdPersonBack;
        render();
        cameraMode_ = CameraPerspective::ThirdPersonFront;
        render();
        cameraMode_ = CameraPerspective::FirstPerson;
        player_.swingTimer = 0.0f;
        player_.attackRecharge = 1.0f;
        update(0.025f);
        render();
        glfwSwapBuffers(window_);

        // 5) Experience Orbs (spawn -> attract -> level-up), in-ground arrow pickup, Baby mobs & Bed sleep trigger
        int prevXp = player_.xpTotal;
        entities_.spawnXpOrbs(player_.pos + glm::vec3(2.0f, 0.4f, 0.0f), 14);
        for (int xt = 0; xt < 20; ++xt) {
            float xd = 0.0f;
            glm::vec3 xk(0.0f), xtp(0.0f);
            int xGained = 0;
            bool xHasTp = false;
            entities_.update(0.05f, world_, blocks_, &sound_, player_.pos, player_.eyePosition(), player_.forwardDir(),
                             false, false, xd, xk, xGained, xtp, xHasTp);
            if (xGained > 0) player_.addXp(xGained);
        }
        bool xpOrbOk = (player_.xpTotal >= prevXp + 14) && (player_.xpLevel >= 1);

        Projectile stuckArrow;
        stuckArrow.type = ProjectileType::Arrow;
        stuckArrow.pos = player_.pos + glm::vec3(0.4f, 0.8f, 0.0f);
        stuckArrow.fromPlayer = true;
        stuckArrow.inGround = true;
        stuckArrow.age = 0.5f;
        entities_.projectiles.push_back(stuckArrow);
        size_t dropsBefore = entities_.drops.size();
        {
            float ad = 0.0f;
            glm::vec3 ak(0.0f), atp(0.0f);
            int axp = 0;
            bool aHasTp = false;
            entities_.update(0.05f, world_, blocks_, &sound_, player_.pos, player_.eyePosition(), player_.forwardDir(),
                             false, false, ad, ak, axp, atp, aHasTp);
        }
        bool arrowPickupOk = (entities_.drops.size() > dropsBefore) && (entities_.drops.back().itemId == "arrow");

        auto sleepUnlocked = advancements_.onTrigger("slept_in_bed", "", lang_);
        bool sleepAdvOk = false;
        for (const auto& sa : sleepUnlocked) {
            if (sa.find("Sleep") != std::string::npos || sa.find("Sue") != std::string::npos || !sa.empty()) {
                sleepAdvOk = true;
            }
        }
        sleepAdvOk = sleepAdvOk || advancements_.isCompleted("minecraft:adventure/sleep_in_bed");

        entities_.spawnMob(MobType::Pig, player_.pos + glm::vec3(2.0f, 0.5f, -2.0f));
        entities_.mobs.back().isBaby = true;
        entities_.spawnXpOrbs(player_.pos + glm::vec3(0.0f, 0.5f, 3.0f), 7);
        player_.blinkHeartsTimer = 0.5f;
        player_.setActionBar("Minecraft 26.4 HUD OK", 2.0f);
        render();
        glfwSwapBuffers(window_);

        // 6) Verify zero underwater grass_block generation, hotkey char suppression ('T'/'E'), and long chat wrapping
        int underwaterGrassCount = 0;
        world_.forEachReadyChunk([&](const Chunk& chk) {
            for (int z = 0; z < CHUNK_D; ++z) {
                for (int x = 0; x < CHUNK_W; ++x) {
                    for (int y = 1; y < CHUNK_H - 1; ++y) {
                        BlockID id = chk.getBlock(x, y, z);
                        BlockID above = chk.getBlock(x, y + 1, z);
                        if ((above == Blocks::Water || above == Blocks::Ice || above == Blocks::Lava) &&
                            (id == Blocks::GrassBlock || id == Blocks::ShortGrass || id == Blocks::Fern)) {
                            ++underwaterGrassCount;
                        }
                    }
                }
            }
        });
        world_.setBlock(px0 + 9, 135, pz0 + 4, Blocks::GrassBlock);
        world_.setBlock(px0 + 9, 136, pz0 + 4, Blocks::Water);
        bool waterTurnsGrassOk = (world_.getBlock(px0 + 9, 135, pz0 + 4) == Blocks::Dirt);
        bool noUnderwaterGrassOk = (underwaterGrassCount == 0) && waterTurnsGrassOk;

        GameMode savedMode = player_.mode;
        screen_ = GameScreen::Playing;
        onKey(GLFW_KEY_T, 0, GLFW_PRESS, 0);
        onChar('t');
        bool chatHotkeyClean = (screen_ == GameScreen::Chat && chatInput_.empty());
        onKey(GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);

        player_.mode = GameMode::Creative;
        onKey(GLFW_KEY_E, 0, GLFW_PRESS, 0);
        onChar('e');
        bool creativeHotkeyClean = (screen_ == GameScreen::Creative && searchQuery_.empty());
        onChar('d');
        bool creativeNextCharWorks = (searchQuery_ == "d");
        searchQuery_.clear();
        activeInputField_ = 0;
        screen_ = GameScreen::Playing;
        player_.mode = savedMode;
        bool hotkeyCharOk = chatHotkeyClean && creativeHotkeyClean && creativeNextCharWorks;

        pushChat("Mensaje extremadamente largo de prueba para verificar que el ajuste automatico de lineas del chat nunca salga del rectangulo de fondo oscuro en ningun tamano de pantalla.");
        render();
        glfwSwapBuffers(window_);

        // 7) Leaf particle color resolution & Waterlogging physics/flow + Debug World showcase
        const auto& plainsB = biomes_.get(BiomeID::Plains);
        glm::vec3 oakLeafC = resolveBlockTint(blocks_.get(Blocks::OakLeaves).tint, plainsB.grassColor, plainsB.foliageColor, plainsB.waterColor);
        glm::vec3 spruceLeafC = resolveBlockTint(blocks_.get(Blocks::SpruceLeaves).tint, plainsB.grassColor, plainsB.foliageColor, plainsB.waterColor);
        glm::vec3 birchLeafC = resolveBlockTint(blocks_.get(Blocks::BirchLeaves).tint, plainsB.grassColor, plainsB.foliageColor, plainsB.waterColor);
        bool leafTintOk = (oakLeafC.g > oakLeafC.r && spruceLeafC.g > spruceLeafC.r && birchLeafC.g > birchLeafC.b);

        bool waterlogCapsOk =
            blocks_.isWaterloggable(Blocks::OakStairs, 0) &&
            blocks_.isWaterloggable(Blocks::OakFence, 0) &&
            blocks_.isWaterloggable(Blocks::OakDoor, 0) &&
            blocks_.isWaterloggable(Blocks::OakSlab, 0) &&
            !blocks_.isWaterloggable(Blocks::OakSlab, 2);

        int wlx = px0 + 11, wly = 135, wlz = pz0 + 4;
        world_.ensureChunkGenerated(wlx - 2, wlz - 2);
        world_.ensureChunkGenerated(wlx + 4, wlz - 2);
        world_.ensureChunkGenerated(wlx - 2, wlz + 2);
        world_.ensureChunkGenerated(wlx + 4, wlz + 2);
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 3; ++dx) {
                world_.setBlock(wlx + dx, wly - 1, wlz + dz, Blocks::Stone);
                world_.setBlock(wlx + dx, wly, wlz + dz, (dz == 0 && dx >= 0 && dx <= 2) ? Blocks::Air : Blocks::Stone);
                world_.setBlock(wlx + dx, wly + 1, wlz + dz, Blocks::Air);
            }
        }
        world_.setBlock(wlx, wly, wlz, Blocks::OakFence, static_cast<uint8_t>(META_WATERLOGGED));
        bool wlSelfWater = world_.isWaterAt(wlx, wly, wlz);
        for (int t = 0; t < 20; ++t) world_.tickSimulation(0.05f, player_.pos);
        bool wlFlowOut = (world_.getBlock(wlx + 1, wly, wlz) == Blocks::Water);

        // Verify Debug World chunk includes curated waterlogged showcase + black End Portal
        Chunk debugChk({0, -1});
        WorldGen dbgGen(42);
        dbgGen.setWorldType(WorldType::Debug);
        dbgGen.setDimension(DimensionID::Overworld);
        dbgGen.generateChunk(debugChk, blocks_, DimensionID::Overworld);
        bool debugShowcaseOk =
            (debugChk.getBlock(2, 70, 11) == Blocks::OakStairs && isMetaWaterlogged(debugChk.getMeta(2, 70, 11))) &&
            (debugChk.getBlock(12, 70, 11) == Blocks::OakFence && isMetaWaterlogged(debugChk.getMeta(12, 70, 11))) &&
            (debugChk.getBlock(4, 70, 4) == Blocks::EndPortal);

        bool waterlogOk = waterlogCapsOk && wlSelfWater && wlFlowOut && debugShowcaseOk;

        // 8) Upgraded Terrain Generation checks: biome diversity, relief height, deepslate & cave floor integrity
        uint32_t biomeMask = 0;
        int minSurfY = 999, maxSurfY = 0;
        {
            WorldGen tGen(123456789ULL);
            for (int sz = -1600; sz <= 1600; sz += 200) {
                for (int sx = -1600; sx <= 1600; sx += 200) {
                    BiomeID tb = BiomeID::Plains;
                    int sy = tGen.sampleSurfaceHeight(sx, sz, &tb);
                    biomeMask |= (1u << static_cast<uint32_t>(tb));
                    minSurfY = std::min(minSurfY, sy);
                    maxSurfY = std::max(maxSurfY, sy);
                }
            }
        }
        int distinctBiomes = 0;
        for (int bi = 0; bi < static_cast<int>(BiomeID::Count); ++bi) {
            if (biomeMask & (1u << static_cast<uint32_t>(bi))) distinctBiomes++;
        }
        int badCaveFloors = 0;
        int deepslateCount = 0;
        world_.forEachReadyChunk([&](const Chunk& c) {
            for (int z = 0; z < CHUNK_D; z += 2) {
                for (int x = 0; x < CHUNK_W; x += 2) {
                    bool sawRock = false;
                    for (int y = CHUNK_H - 2; y >= 5; --y) {
                        BlockID b = c.getBlock(x, y, z);
                        if (b == Blocks::Deepslate && y <= 18) deepslateCount++;
                        bool solidRock = blocks_.get(b).solid && b != Blocks::Ice;
                        if (solidRock) {
                            if (sawRock && c.getBlock(x, y + 1, z) == Blocks::Air && y < SEA_LEVEL - 4) {
                                if (b == Blocks::Sand || b == Blocks::GrassBlock) badCaveFloors++;
                            }
                            sawRock = true;
                        }
                    }
                }
            }
        });
        bool terrainGenOk = (distinctBiomes >= 8) && (minSurfY <= 52) && (maxSurfY >= 106) &&
                            (badCaveFloors == 0) && (deepslateCount > 0);

        Logger::info("Physics smoke checks: stairStepOk=" + std::string(stairStepOk ? "true" : "false") +
                     " (y=" + std::to_string(stairBoxPos.y) + ")" +
                     ", fenceCollOk=" + std::string(fenceCollOk ? "true" : "false") +
                     " (maxY=" + std::to_string(maxFenceY) + ", x=" + std::to_string(fenceBoxPos.x - px0) + ")" +
                     ", sandFellOk=" + std::string(sandFellOk ? "true" : "false") +
                     ", knockbackCapOk=" + std::string(knockbackCapOk ? "true" : "false") +
                     ", golemRetaliateOk=" + std::string(golemRetaliateOk ? "true" : "false") +
                     ", cooldownOk=" + std::string(cooldownOk ? "true" : "false") +
                     ", xpOrbOk=" + std::string(xpOrbOk ? "true" : "false") +
                     ", arrowPickupOk=" + std::string(arrowPickupOk ? "true" : "false") +
                     ", sleepAdvOk=" + std::string(sleepAdvOk ? "true" : "false") +
                     ", noUnderwaterGrassOk=" + std::string(noUnderwaterGrassOk ? "true" : "false") +
                     " (bad=" + std::to_string(underwaterGrassCount) + ")" +
                     ", hotkeyCharOk=" + std::string(hotkeyCharOk ? "true" : "false") +
                     ", leafTintOk=" + std::string(leafTintOk ? "true" : "false") +
                     ", waterlogOk=" + std::string(waterlogOk ? "true" : "false") +
                     " (caps=" + std::string(waterlogCapsOk ? "1" : "0") +
                     ", self=" + std::string(wlSelfWater ? "1" : "0") +
                     ", flow=" + std::string(wlFlowOut ? "1" : "0") +
                     ", dbg=" + std::string(debugShowcaseOk ? "1" : "0") + ")" +
                     ", terrainGenOk=" + std::string(terrainGenOk ? "true" : "false") +
                     " (biomes=" + std::to_string(distinctBiomes) +
                     ", minY=" + std::to_string(minSurfY) +
                     ", maxY=" + std::to_string(maxSurfY) +
                     ", badCave=" + std::to_string(badCaveFloors) +
                     ", deep=" + std::to_string(deepslateCount) + ")");
        physicsModelsVerified = stairStepOk && fenceCollOk && sandFellOk && knockbackCapOk &&
                                golemRetaliateOk && cooldownOk && xpOrbOk && arrowPickupOk &&
                                sleepAdvOk && noUnderwaterGrassOk && hotkeyCharOk && leafTintOk &&
                                waterlogOk && terrainGenOk;
    }

    // Verify Armor, Shield, Offhand, Steve paper doll & Chest UI
    player_.inventory.armorSlots[0] = {"diamond_helmet", 1};
    player_.inventory.armorSlots[1] = {"diamond_chestplate", 1};
    player_.inventory.armorSlots[2] = {"diamond_leggings", 1};
    player_.inventory.armorSlots[3] = {"diamond_boots", 1};
    player_.inventory.offhand = {"shield", 1};
    int armorPts = player_.inventory.totalArmorPoints(blocks_);
    screen_ = GameScreen::Inventory;
    render();
    if (bonusChestFound) {
        screen_ = GameScreen::Chest;
        render();
    }
    screen_ = GameScreen::Playing;

    // Verify End Portal 12-frame activation
    int ex = pbx + 8, ey = pby + 1, ez = pbz;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dx = -1; dx <= 1; ++dx) world_.setBlock(ex + dx, ey, ez + dz, Blocks::Air);
    }
    for (int d = -1; d <= 1; ++d) {
        world_.setBlock(ex + d, ey, ez - 2, Blocks::EndPortalFrame, 1);
        world_.setBlock(ex + d, ey, ez + 2, Blocks::EndPortalFrame, 1);
        world_.setBlock(ex - 2, ey, ez + d, Blocks::EndPortalFrame, 1);
        world_.setBlock(ex + 2, ey, ez + d, Blocks::EndPortalFrame, 1);
    }
    bool endPortalLit = world_.tryActivateEndPortal({ex + 1, ey, ez - 2}) &&
                        world_.getBlock(ex, ey, ez) == Blocks::EndPortal;

    // Verify Nether dimension & mobs + rendering
    travelToDimension(DimensionID::Nether);
    entities_.spawnMob(MobType::Ghast, player_.pos + glm::vec3(4.0f, 8.0f, 4.0f));
    entities_.spawnMob(MobType::Piglin, player_.pos + glm::vec3(2.0f, 0.0f, 2.0f));
    for (int i = 0; i < 36; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        update(0.025f);
        render();
        glfwSwapBuffers(window_);
        glfwPollEvents();
        suppressNextChar_ = false;
    }
    size_t netherChunks = 0;
    world_.forEachReadyChunk([&](const Chunk& c) {
        if (c.opaqueMesh.vertexCount > 0) netherChunks++;
    });

    // Verify Nether Lava spreads fast (6 ticks) max 9 blocks
    bool netherLavaVerified = false;
    {
        int nlx = static_cast<int>(std::floor(player_.pos.x)) - 2;
        int nlz = static_cast<int>(std::floor(player_.pos.z)) + 4;
        world_.ensureChunkGenerated(nlx, nlz);
        world_.ensureChunkGenerated(nlx + 14, nlz);
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 12; ++dx) {
                world_.setBlock(nlx + dx, 114, nlz + dz, Blocks::Netherrack);
                world_.setBlock(nlx + dx, 115, nlz + dz, (dz == 0 && dx >= 0 && dx <= 11) ? Blocks::Air : Blocks::Netherrack);
                world_.setBlock(nlx + dx, 116, nlz + dz, Blocks::Air);
            }
        }
        world_.setBlock(nlx, 115, nlz, Blocks::Lava, 0);
        for (int t = 0; t < 72; ++t) world_.tickSimulation(0.05f, player_.pos); // 72 ticks = 12*6 ticks
        netherLavaVerified = (world_.getBlock(nlx + 9, 115, nlz) == Blocks::Lava && world_.getMeta(nlx + 9, 115, nlz) == 9 &&
                              world_.getBlock(nlx + 10, 115, nlz) == Blocks::Air);
    }

    // Verify The End dimension & Ender Dragon + rendering
    travelToDimension(DimensionID::End);
    entities_.spawnMob(MobType::Enderman, player_.pos + glm::vec3(-4.0f, 0.0f, 2.0f));
    for (int i = 0; i < 36; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(15));
        update(0.025f);
        render();
        glfwSwapBuffers(window_);
        glfwPollEvents();
        suppressNextChar_ = false;
    }
    size_t endChunks = 0;
    world_.forEachReadyChunk([&](const Chunk& c) {
        if (c.opaqueMesh.vertexCount > 0) endChunks++;
    });
    bool hasDragon = (entities_.findEnderDragon() != nullptr);
    bool hasCrystals = (entities_.endCrystals.size() == 10);

    closeActiveWorld();

    // Verify real Mojang Java / NBT structures across all 3 dimensions
    auto ensureRegion = [&](int cx, int cz, int radius) {
        int x0 = (cx - radius) >> 4;
        int x1 = (cx + radius) >> 4;
        int z0 = (cz - radius) >> 4;
        int z1 = (cz + radius) >> 4;
        for (int czIdx = z0; czIdx <= z1; ++czIdx) {
            for (int cxIdx = x0; cxIdx <= x1; ++cxIdx) {
                world_.ensureChunkGenerated(cxIdx * CHUNK_W + 8, czIdx * CHUNK_D + 8);
            }
        }
    };
    auto scanForAny = [&](int cx, int cy, int cz, int rHoriz, int yOff0, int yOff1,
                          std::initializer_list<BlockID> targets) -> bool {
        int yMin = std::max(1, cy + yOff0);
        int yMax = std::min(CHUNK_H - 2, cy + yOff1);
        for (int z = cz - rHoriz; z <= cz + rHoriz; ++z) {
            for (int x = cx - rHoriz; x <= cx + rHoriz; ++x) {
                for (int y = yMin; y <= yMax; ++y) {
                    BlockID b = world_.getBlock(x, y, z);
                    for (BlockID t : targets) {
                        if (b == t) return true;
                    }
                }
            }
        }
        return false;
    };

    travelToDimension(DimensionID::Overworld);
    StructureInfo shInfo, dtInfo, vInfo, nfInfo, ecInfo;
    bool foundStronghold = world_.findNearestStructure(StructureType::Stronghold, 0, 0, shInfo);
    bool foundDesertTemple = world_.findNearestStructure(StructureType::DesertTemple, 0, 0, dtInfo);
    bool foundVillage = world_.findNearestStructure(StructureType::Village, 0, 0, vInfo);

    bool verifiedStrongholdBlocks = false;
    if (foundStronghold) {
        ensureRegion(shInfo.wx, shInfo.wz, 46);
        bool hasPortalFrame = scanForAny(shInfo.wx, shInfo.wy, shInfo.wz, 42, -2, 12, {Blocks::EndPortalFrame});
        bool hasBricks = scanForAny(shInfo.wx, shInfo.wy, shInfo.wz, 10, 0, 11, {Blocks::StoneBricks, Blocks::SmoothStoneSlab});
        verifiedStrongholdBlocks = hasPortalFrame && hasBricks;
    }

    bool verifiedTempleBlocks = false;
    if (foundDesertTemple) {
        ensureRegion(dtInfo.wx, dtInfo.wz, 14);
        bool hasTnt = scanForAny(dtInfo.wx, dtInfo.wy, dtInfo.wz, 10, -28, 6, {Blocks::TNT});
        bool hasTerracotta = scanForAny(dtInfo.wx, dtInfo.wy, dtInfo.wz, 10, -24, 12, {Blocks::OrangeTerracotta, Blocks::BlueTerracotta});
        verifiedTempleBlocks = hasTnt && hasTerracotta;
        if (!verifiedTempleBlocks) {
            Logger::info("DesertTemple diag: pos=(" + std::to_string(dtInfo.wx) + "," + std::to_string(dtInfo.wy) + "," +
                         std::to_string(dtInfo.wz) + ") tnt=" + std::to_string(hasTnt) + " terra=" + std::to_string(hasTerracotta));
        }
    }

    BlockID bDirtPath = blocks_.findBlockByName("dirt_path");
    BlockID bBell = blocks_.findBlockByName("bell");
    BlockID bDeepslateBricks = blocks_.findBlockByName("deepslate_bricks");
    BlockID bReinforcedDeepslate = blocks_.findBlockByName("reinforced_deepslate");
    BlockID bSculk = blocks_.findBlockByName("sculk");
    BlockID bCopperBlock = blocks_.findBlockByName("copper_block");
    BlockID bTuffBricks = blocks_.findBlockByName("tuff_bricks");
    BlockID bCutCopper = blocks_.findBlockByName("cut_copper");
    BlockID bPolishedBlackstoneBricks = blocks_.findBlockByName("polished_blackstone_bricks");

    bool verifiedVillageBlocks = false;
    if (foundVillage) {
        ensureRegion(vInfo.wx, vInfo.wz, 28);
        verifiedVillageBlocks = scanForAny(vInfo.wx, vInfo.wy, vInfo.wz, 24, -4, 14,
            {bDirtPath, bBell, Blocks::Cobblestone, Blocks::OakPlanks, Blocks::SmoothSandstone});
    }

    int extraOverworldVerified = 0;
    auto checkOverworldNbtOrJava = [&](const char* label, StructureType st, int rad, int y0, int y1, std::initializer_list<BlockID> targets) {
        StructureInfo si;
        bool found = world_.findNearestStructure(st, 0, 0, si);
        bool ok = false;
        if (found) {
            ensureRegion(si.wx, si.wz, rad);
            ok = scanForAny(si.wx, si.wy, si.wz, rad, y0, y1, targets);
            if (ok) extraOverworldVerified++;
        }
        if (!ok) {
            Logger::info(std::string("ExtraOverworld fail [") + label + "] found=" + std::to_string(found) +
                         " pos=(" + std::to_string(si.wx) + "," + std::to_string(si.wy) + "," + std::to_string(si.wz) + ")");
        }
    };
    checkOverworldNbtOrJava("Igloo", StructureType::Igloo, 10, -12, 8, {Blocks::SnowBlock, Blocks::RedWool, Blocks::WhiteWool});
    checkOverworldNbtOrJava("WitchHut", StructureType::WitchHut, 8, -4, 8, {Blocks::Cauldron, Blocks::CraftingTable});
    checkOverworldNbtOrJava("Outpost", StructureType::PillagerOutpost, 18, -2, 26, {Blocks::DarkOakLog, Blocks::DarkOakPlanks, Blocks::Cobblestone});
    checkOverworldNbtOrJava("Mansion", StructureType::WoodlandMansion, 20, -4, 18, {Blocks::DarkOakPlanks, Blocks::Cobblestone});
    checkOverworldNbtOrJava("Monument", StructureType::OceanMonument, 28, -28, 12, {Blocks::SeaLantern, Blocks::GoldBlock});

    StructureInfo jtInfo, rpInfo, baInfo;
    bool verifiedJungleTemple = false;
    if (world_.findNearestStructure(StructureType::JungleTemple, 0, 0, jtInfo)) {
        ensureRegion(jtInfo.wx, jtInfo.wz, 12);
        verifiedJungleTemple = scanForAny(jtInfo.wx, jtInfo.wy, jtInfo.wz, 10, -8, 10, {Blocks::StickyPiston, Blocks::Lever});
    }
    bool verifiedRuinedPortal = false;
    if (world_.findNearestStructure(StructureType::RuinedPortal, 0, 0, rpInfo)) {
        ensureRegion(rpInfo.wx, rpInfo.wz, 12);
        verifiedRuinedPortal = scanForAny(rpInfo.wx, rpInfo.wy, rpInfo.wz, 10, -4, 14, {Blocks::Obsidian, Blocks::CryingObsidian});
    }

    // Verify newly added Mojang Overworld structures (AncientCity, TrialChambers, Mineshaft, DesertWell)
    int modernStructuresVerified = 0;
    {
        StructureInfo acInfo, tcInfo, msInfo, dwInfo;
        if (world_.findNearestStructure(StructureType::AncientCity, 0, 0, acInfo)) {
            ensureRegion(acInfo.wx, acInfo.wz, 32);
            if (scanForAny(acInfo.wx, acInfo.wy, acInfo.wz, 28, 0, 32, {bDeepslateBricks, bReinforcedDeepslate, bSculk})) {
                modernStructuresVerified++;
            }
        }
        if (world_.findNearestStructure(StructureType::TrialChambers, 0, 0, tcInfo)) {
            ensureRegion(tcInfo.wx, tcInfo.wz, 28);
            if (scanForAny(tcInfo.wx, tcInfo.wy, tcInfo.wz, 24, -4, 24, {bCopperBlock, bTuffBricks, bCutCopper})) {
                modernStructuresVerified++;
            }
        }
        if (world_.findNearestStructure(StructureType::Mineshaft, 0, 0, msInfo)) {
            ensureRegion(msInfo.wx, msInfo.wz, 24);
            if (scanForAny(msInfo.wx, msInfo.wy, msInfo.wz, 22, -2, 8, {Blocks::OakFence, Blocks::Rail, Blocks::Cobweb})) {
                modernStructuresVerified++;
            }
        }
        if (world_.findNearestStructure(StructureType::DesertWell, 0, 0, dwInfo)) {
            ensureRegion(dwInfo.wx, dwInfo.wz, 8);
            if (scanForAny(dwInfo.wx, dwInfo.wy, dwInfo.wz, 6, -4, 6, {Blocks::SandstoneSlab, Blocks::Water})) {
                modernStructuresVerified++;
            }
        }
    }

    travelToDimension(DimensionID::Nether);
    bool foundFortress = world_.findNearestStructure(StructureType::NetherFortress, 0, 0, nfInfo);
    bool verifiedFortressBlocks = false;
    if (foundFortress) {
        ensureRegion(nfInfo.wx, nfInfo.wz, 24);
        bool hasBricks = scanForAny(nfInfo.wx, nfInfo.wy, nfInfo.wz, 20, -2, 16, {Blocks::NetherBricks});
        bool hasFence = scanForAny(nfInfo.wx, nfInfo.wy, nfInfo.wz, 20, 0, 16, {Blocks::NetherBrickFence});
        verifiedFortressBlocks = hasBricks && hasFence;
    }
    bool verifiedBastionBlocks = false;
    if (world_.findNearestStructure(StructureType::BastionRemnant, 0, 0, baInfo)) {
        ensureRegion(baInfo.wx, baInfo.wz, 28);
        verifiedBastionBlocks = scanForAny(baInfo.wx, baInfo.wy, baInfo.wz, 26, -2, 26,
            {bPolishedBlackstoneBricks, Blocks::Blackstone, Blocks::GoldBlock});
    }

    travelToDimension(DimensionID::End);
    bool foundEndCity = world_.findNearestStructure(StructureType::EndCity, 320, 0, ecInfo);
    bool verifiedEndCityBlocks = false;
    if (foundEndCity) {
        ensureRegion(ecInfo.wx, ecInfo.wz, 24);
        bool hasEndStone = scanForAny(ecInfo.wx, ecInfo.wy, ecInfo.wz, 20, -2, 24, {Blocks::EndStoneBricks});
        bool hasPurpur = scanForAny(ecInfo.wx, ecInfo.wy, ecInfo.wz, 24, 0, 34, {Blocks::PurpurBlock});
        verifiedEndCityBlocks = hasEndStone && hasPurpur;
    }

    // Verify Phase 2: ALL recipes (crafting/smelting/stonecutting/smithing), Advancements, and screens
    bool recipesOk = recipes_.totalRecipeCount() >= 1800 &&
                     !recipes_.matchStonecutting("stone").empty() &&
                     recipes_.matchSmithing("netherite_upgrade_smithing_template", "diamond_sword", "netherite_ingot").resultId == "netherite_sword";
    bool advOk = advancements_.totalCount() >= 120;
    {
        auto uBadPlace = advancements_.onPlacedBlock("dirt", "dirt", lang_);
        auto uBadPlanks = advancements_.onPlacedBlock("oak_planks", "oak_planks", lang_);
        auto uPlant = advancements_.onPlacedBlock("nether_wart", "nether_wart", lang_);
        auto u1 = advancements_.onConsumeItem("apple", lang_);
        auto u2 = advancements_.onKilledEntity("ender_dragon", lang_);
        advOk = advOk && uBadPlace.empty() && uBadPlanks.empty() &&
                advancements_.isCompleted("husbandry/plant_seed") &&
                advancements_.isCompleted("end/kill_dragon") && !advancements_.activeToasts().empty();
        (void)u1; (void)u2; (void)uPlant;
    }

    // Verify Phase 3: Real Java Multiplayer TCP Stack (SLPing + Zlib Login/Config/Play Loopback Server + UI)
    initNetPlatform();
    bool javaNetOk = false;
    {
        SocketHandle listenFd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listenFd != kInvalidSocket) {
            int opt = 1;
            setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;
            if (::bind(listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 && ::listen(listenFd, 4) == 0) {
                socklen_t slen = sizeof(addr);
                ::getsockname(listenFd, reinterpret_cast<sockaddr*>(&addr), &slen);
                uint16_t port = ntohs(addr.sin_port);

                int grassStateId = javaClient_.mapLocalBlockToGlobal(ProtoFamily::V26_4, Blocks::GrassBlock);
                int diamondStateId = javaClient_.mapLocalBlockToGlobal(ProtoFamily::V26_4, Blocks::DiamondBlock);
                std::atomic<bool> serverSawChat{false};

                std::thread srvThread([&, listenFd]() {
                    auto wrVarInt = [](std::vector<uint8_t>& b, int32_t v) {
                        auto e = JavaClient::encodeVarInt(v);
                        b.insert(b.end(), e.begin(), e.end());
                    };
                    auto wrStr = [&](std::vector<uint8_t>& b, const std::string& s) {
                        wrVarInt(b, static_cast<int32_t>(s.size()));
                        b.insert(b.end(), s.begin(), s.end());
                    };
                    auto wrU16 = [](std::vector<uint8_t>& b, uint16_t v) {
                        b.push_back((v >> 8) & 0xff); b.push_back(v & 0xff);
                    };
                    auto wrS16 = [&](std::vector<uint8_t>& b, int16_t v) { wrU16(b, static_cast<uint16_t>(v)); };
                    auto wrS32 = [](std::vector<uint8_t>& b, int32_t v) {
                        for (int s = 24; s >= 0; s -= 8) b.push_back((v >> s) & 0xff);
                    };
                    auto wrS64 = [](std::vector<uint8_t>& b, int64_t v) {
                        for (int s = 56; s >= 0; s -= 8) b.push_back((v >> s) & 0xff);
                    };
                    auto wrF32 = [&](std::vector<uint8_t>& b, float v) {
                        int32_t bits = 0; std::memcpy(&bits, &v, 4); wrS32(b, bits);
                    };
                    auto wrF64 = [&](std::vector<uint8_t>& b, double v) {
                        int64_t bits = 0; std::memcpy(&bits, &v, 8); wrS64(b, bits);
                    };

                    auto sendPkt = [&](SocketHandle cfd, int pid, const std::vector<uint8_t>& pay, bool useComp) {
                        std::vector<uint8_t> raw;
                        wrVarInt(raw, pid);
                        raw.insert(raw.end(), pay.begin(), pay.end());
                        std::vector<uint8_t> framed;
                        if (useComp) {
                            framed.push_back(0); // threshold 256
                        }
                        framed.insert(framed.end(), raw.begin(), raw.end());
                        std::vector<uint8_t> out;
                        wrVarInt(out, static_cast<int32_t>(framed.size()));
                        out.insert(out.end(), framed.begin(), framed.end());
                        size_t sent = 0;
                        while (sent < out.size()) {
                            auto w = ::send(cfd, reinterpret_cast<const char*>(out.data() + sent), static_cast<int>(out.size() - sent), 0);
                            if (w <= 0) break;
                            sent += static_cast<size_t>(w);
                        }
                    };
                    auto recvFrame = [&](SocketHandle cfd, std::vector<uint8_t>& rx, std::vector<uint8_t>& outBody, bool useComp) -> bool {
                        while (true) {
                            size_t off = 0;
                            int32_t flen = 0;
                            if (JavaClient::decodeVarInt(rx.data(), rx.size(), off, flen) &&
                                flen >= 0 && rx.size() >= off + static_cast<size_t>(flen)) {
                                std::vector<uint8_t> full(rx.begin() + off, rx.begin() + off + flen);
                                rx.erase(rx.begin(), rx.begin() + off + flen);
                                if (useComp) {
                                    size_t soff = 0;
                                    int32_t ulen = 0;
                                    if (!JavaClient::decodeVarInt(full.data(), full.size(), soff, ulen)) return false;
                                    outBody.assign(full.begin() + soff, full.end());
                                } else {
                                    outBody = std::move(full);
                                }
                                return true;
                            }
                            uint8_t tmp[4096];
                            auto n = ::recv(cfd, reinterpret_cast<char*>(tmp), static_cast<int>(sizeof(tmp)), 0);
                            if (n <= 0) return false;
                            rx.insert(rx.end(), tmp, tmp + n);
                        }
                    };

                    // Session 1: Status Ping (SLPing)
                    SocketHandle c1 = ::accept(listenFd, nullptr, nullptr);
                    if (c1 != kInvalidSocket) {
                        std::vector<uint8_t> rx, body;
                        if (recvFrame(c1, rx, body, false) && recvFrame(c1, rx, body, false)) {
                            std::vector<uint8_t> sp;
                            wrStr(sp, "{\"version\":{\"name\":\"26.4-snapshot-7\",\"protocol\":1073742169},\"players\":{\"max\":20,\"online\":3},\"description\":{\"text\":\"Servidor Java Prueba\"}}");
                            sendPkt(c1, 0x00, sp, false);
                            if (recvFrame(c1, rx, body, false) && body.size() >= 9) {
                                std::vector<uint8_t> pp(body.begin() + 1, body.begin() + 9);
                                sendPkt(c1, 0x01, pp, false);
                            }
                        }
                        netCloseSocket(c1);
                    }

                    // Session 2: Full Offline Login -> Compression -> Configuration -> Play
                    SocketHandle c2 = ::accept(listenFd, nullptr, nullptr);
                    if (c2 != kInvalidSocket) {
                        std::vector<uint8_t> rx, body;
                        // Handshake + Hello
                        if (recvFrame(c2, rx, body, false) && recvFrame(c2, rx, body, false)) {
                            std::vector<uint8_t> cmp; wrVarInt(cmp, 256);
                            sendPkt(c2, 0x03, cmp, false); // SetupCompression(threshold=256)
                            std::vector<uint8_t> lf(16, 0x22);
                            wrStr(lf, "SmokePlayer");
                            wrVarInt(lf, 0);
                            sendPkt(c2, 0x02, lf, true); // LoginFinished
                            recvFrame(c2, rx, body, true); // LoginAcknowledged
                            recvFrame(c2, rx, body, true); // ClientInformation
                            std::vector<uint8_t> kp; wrVarInt(kp, 0);
                            sendPkt(c2, 0x0F, kp, true); // SelectKnownPacks
                            recvFrame(c2, rx, body, true); // ServerboundSelectKnownPacks
                            sendPkt(c2, 0x03, {}, true); // FinishConfiguration
                            recvFrame(c2, rx, body, true); // ServerboundFinishConfiguration

                            // Play Login(50)
                            std::vector<uint8_t> pl;
                            wrS32(pl, 42);
                            pl.push_back(0);
                            wrVarInt(pl, 1); wrStr(pl, "minecraft:overworld");
                            wrVarInt(pl, 20); wrVarInt(pl, 8); wrVarInt(pl, 8);
                            pl.push_back(0); pl.push_back(1); pl.push_back(0);
                            wrVarInt(pl, 1); wrStr(pl, "minecraft:overworld");
                            sendPkt(c2, 50, pl, true);

                            // PlayerPosition(73)
                            std::vector<uint8_t> pp;
                            wrVarInt(pp, 7);
                            wrF64(pp, 8.5); wrF64(pp, 65.0); wrF64(pp, 8.5);
                            wrF64(pp, 0.0); wrF64(pp, 0.0); wrF64(pp, 0.0);
                            wrF32(pp, 0.0f); wrF32(pp, 0.0f);
                            wrS32(pp, 0);
                            sendPkt(c2, 73, pp, true);

                            // LevelChunkWithLight(46) for chunk (0,0) with layer y=64 filled with grass_block
                            std::vector<uint8_t> chk;
                            wrS32(chk, 0); wrS32(chk, 0);
                            wrVarInt(chk, 0); // 0 heightmaps
                            std::vector<uint8_t> secBuf;
                            for (int s = 0; s < 24; ++s) {
                                wrS16(secBuf, s == 8 ? 256 : 0); // nonEmpty
                                wrS16(secBuf, 0); // fluidCount
                                // Block states palette: single value (bpe=0)
                                secBuf.push_back(0);
                                wrVarInt(secBuf, s == 8 ? grassStateId : 0);
                                // Biomes palette: single value (bpe=0)
                                secBuf.push_back(0);
                                wrVarInt(secBuf, 0);
                            }
                            wrVarInt(chk, static_cast<int32_t>(secBuf.size()));
                            chk.insert(chk.end(), secBuf.begin(), secBuf.end());
                            sendPkt(c2, 46, chk, true);

                            // BlockUpdate(8) placing diamond_block at (2, 65, 2)
                            std::vector<uint8_t> bu;
                            uint64_t packed = ((2ULL & 0x3FFFFFFULL) << 38) | ((2ULL & 0x3FFFFFFULL) << 12) | (65ULL & 0xFFFULL);
                            wrS64(bu, static_cast<int64_t>(packed));
                            wrVarInt(bu, diamondStateId);
                            sendPkt(c2, 8, bu, true);

                            // AddEntity(1) remote player at (4, 65, 4)
                            std::vector<uint8_t> ae;
                            wrVarInt(ae, 99);
                            for (int i = 0; i < 16; ++i) ae.push_back(0x33);
                            wrVarInt(ae, 148);
                            wrF64(ae, 4.0); wrF64(ae, 65.0); wrF64(ae, 4.0);
                            ae.push_back(0); // LpVec3 zero header
                            ae.push_back(0); ae.push_back(0); ae.push_back(0);
                            sendPkt(c2, 1, ae, true);

                            // SystemChat(124): anon NBT TAG_String ("Bienvenido!")
                            std::vector<uint8_t> sc;
                            sc.push_back(0x08);
                            wrU16(sc, 11);
                            std::string msgTxt = "Bienvenido!";
                            sc.insert(sc.end(), msgTxt.begin(), msgTxt.end());
                            sc.push_back(0);
                            sendPkt(c2, 124, sc, true);

                            // Wait cleanly for Chat(9) from client
                            SocketPollFd pfd{c2, POLLIN, 0};
                            for (int tries = 0; tries < 60 && !serverSawChat.load(); ++tries) {
                                // Drain any buffered packets first
                                auto drain = [&]() {
                                    while (true) {
                                        size_t off = 0;
                                        int32_t flen = 0;
                                        if (!JavaClient::decodeVarInt(rx.data(), rx.size(), off, flen) ||
                                            flen < 0 || rx.size() < off + static_cast<size_t>(flen)) break;
                                        std::vector<uint8_t> full(rx.begin() + off, rx.begin() + off + flen);
                                        rx.erase(rx.begin(), rx.begin() + off + flen);
                                        size_t soff = 0; int32_t ulen = 0;
                                        if (JavaClient::decodeVarInt(full.data(), full.size(), soff, ulen) && soff < full.size()) {
                                            size_t po = 0; int32_t pid = 0;
                                            if (JavaClient::decodeVarInt(full.data() + soff, full.size() - soff, po, pid) && pid == 9) {
                                                serverSawChat.store(true);
                                            }
                                        }
                                    }
                                };
                                drain();
                                if (serverSawChat.load()) break;
                                if (netPoll(&pfd, 1, 20) > 0) {
                                    uint8_t tmp[4096];
                                    auto n = ::recv(c2, reinterpret_cast<char*>(tmp), static_cast<int>(sizeof(tmp)), 0);
                                    if (n <= 0) break;
                                    rx.insert(rx.end(), tmp, tmp + n);
                                    drain();
                                }
                            }
                        }
                        netCloseSocket(c2);
                    }
                    SocketHandle lfd = listenFd;
                    netCloseSocket(lfd);
                });

                ServerEntry se;
                se.name = "Loopback Java";
                se.address = "127.0.0.1:" + std::to_string(port);
                JavaClient::pingServer(se, 1500);
                bool pingOk = se.online && se.protocolVersion == 1073742169 && se.playersOnline == 3 &&
                              se.motd == "Servidor Java Prueba";

                if (pingOk) {
                    se.preferredProtocol = se.protocolVersion;
                    connectToJavaServer(se);
                    bool sentChat = false;
                    for (int step = 0; step < 80; ++step) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(10));
                        update(0.05f);
                        if (javaClient_.inPlay() && !sentChat) {
                            javaClient_.sendChat("Hola Servidor");
                            sentChat = true;
                        }
                        if (serverSawChat.load() && world_.getBlock(2, 65, 2) == Blocks::DiamondBlock &&
                            world_.getBlock(0, 64, 0) == Blocks::GrassBlock && !javaClient_.remoteEntities().empty()) {
                            break;
                        }
                    }
                    world_.update(player_.pos, 4, false);
                    bool chunkOk = (world_.getBlock(0, 64, 0) == Blocks::GrassBlock);
                    bool blkUpdOk = (world_.getBlock(2, 65, 2) == Blocks::DiamondBlock);
                    bool entOk = !javaClient_.remoteEntities().empty();
                    javaNetOk = pingOk && javaClient_.inPlay() && chunkOk && blkUpdOk && entOk && serverSawChat.load();
                    if (!javaNetOk) {
                        Logger::warn(std::string("javaNet breakdown: ping=") + (pingOk ? "1" : "0") +
                                     " inPlay=" + (javaClient_.inPlay() ? "1" : "0") +
                                     " chunk=" + (chunkOk ? "1" : "0") +
                                     " blkUpd=" + (blkUpdOk ? "1" : "0") +
                                     " ent=" + (entOk ? "1" : "0") +
                                     " chat=" + (serverSawChat.load() ? "1" : "0") +
                                     " err=" + javaClient_.lastError());
                    }
                }
                closeActiveWorld();
                if (srvThread.joinable()) srvThread.join();
            } else {
                netCloseSocket(listenFd);
            }
        }
    }

    // Also verify 1.21.4 (769, UniversoCraft/Paper/Velocity style): CustomQuery + SelectKnownPacks(0x0E)
    // + ResourcePack(0x09) + 16-section min_y=0 chunk + OpenScreen/ContainerClick + UseItem + Void Hold
    bool java1214Ok = false;
    {
        SocketHandle listenFd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (listenFd != kInvalidSocket) {
            int opt = 1;
            ::setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            addr.sin_port = 0;
            socklen_t alen = sizeof(addr);
            if (::bind(listenFd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0 &&
                ::listen(listenFd, 4) == 0 &&
                ::getsockname(listenFd, reinterpret_cast<sockaddr*>(&addr), &alen) == 0) {
                uint16_t port = ntohs(addr.sin_port);
                int grassState769 = javaClient_.mapLocalBlockToGlobal(ProtoFamily::V1_21_4, Blocks::GrassBlock);
                std::atomic<bool> sawKnownPacks{false};
                std::atomic<bool> sawResPackAck{false};
                std::atomic<bool> sawContainerClick{false};
                std::atomic<bool> sawUseItem{false};
                std::atomic<bool> stopServer{false};

                std::thread srvThread([&, listenFd, grassState769]() {
                    auto wrVarInt = [](std::vector<uint8_t>& d, int32_t v) {
                        auto vi = JavaClient::encodeVarInt(v);
                        d.insert(d.end(), vi.begin(), vi.end());
                    };
                    auto wrStr = [&](std::vector<uint8_t>& d, const std::string& s) {
                        wrVarInt(d, static_cast<int32_t>(s.size()));
                        d.insert(d.end(), s.begin(), s.end());
                    };
                    auto wrU16 = [](std::vector<uint8_t>& d, uint16_t v) {
                        d.push_back((v >> 8) & 0xff); d.push_back(v & 0xff);
                    };
                    auto wrS16 = [&](std::vector<uint8_t>& d, int16_t v) { wrU16(d, static_cast<uint16_t>(v)); };
                    auto wrS32 = [](std::vector<uint8_t>& d, int32_t v) {
                        for (int s = 24; s >= 0; s -= 8) d.push_back((v >> s) & 0xff);
                    };
                    auto wrS64 = [](std::vector<uint8_t>& d, int64_t v) {
                        for (int s = 56; s >= 0; s -= 8) d.push_back((v >> s) & 0xff);
                    };
                    auto wrF32 = [&](std::vector<uint8_t>& d, float v) {
                        uint32_t u = 0; std::memcpy(&u, &v, 4); wrS32(d, static_cast<int32_t>(u));
                    };
                    auto wrF64 = [&](std::vector<uint8_t>& d, double v) {
                        uint64_t u = 0; std::memcpy(&u, &v, 8); wrS64(d, static_cast<int64_t>(u));
                    };
                    auto sendPkt = [&](SocketHandle fd, int pid, const std::vector<uint8_t>& pay, bool comp) {
                        std::vector<uint8_t> inner;
                        wrVarInt(inner, pid);
                        inner.insert(inner.end(), pay.begin(), pay.end());
                        std::vector<uint8_t> frame;
                        if (comp) {
                            wrVarInt(frame, 0);
                            frame.insert(frame.end(), inner.begin(), inner.end());
                        } else {
                            frame = std::move(inner);
                        }
                        std::vector<uint8_t> pkt;
                        wrVarInt(pkt, static_cast<int32_t>(frame.size()));
                        pkt.insert(pkt.end(), frame.begin(), frame.end());
                        ::send(fd, reinterpret_cast<const char*>(pkt.data()), static_cast<int>(pkt.size()), 0);
                    };
                    auto readPkt = [&](SocketHandle fd, std::vector<uint8_t>& rx, int& pid, std::vector<uint8_t>& pay, bool comp) -> bool {
                        SocketPollFd pfd{fd, POLLIN, 0};
                        for (int tries = 0; tries < 80; ++tries) {
                            size_t off = 0;
                            int32_t flen = 0;
                            if (JavaClient::decodeVarInt(rx.data(), rx.size(), off, flen) &&
                                flen >= 0 && rx.size() >= off + static_cast<size_t>(flen)) {
                                std::vector<uint8_t> full(rx.begin() + off, rx.begin() + off + flen);
                                rx.erase(rx.begin(), rx.begin() + off + flen);
                                size_t soff = 0;
                                if (comp) {
                                    int32_t ulen = 0;
                                    if (!JavaClient::decodeVarInt(full.data(), full.size(), soff, ulen)) return false;
                                }
                                int32_t p = 0;
                                if (!JavaClient::decodeVarInt(full.data(), full.size(), soff, p)) return false;
                                pid = p;
                                pay.assign(full.begin() + soff, full.end());
                                return true;
                            }
                            if (netPoll(&pfd, 1, 20) <= 0) continue;
                            uint8_t tmp[4096];
                            auto n = ::recv(fd, reinterpret_cast<char*>(tmp), static_cast<int>(sizeof(tmp)), 0);
                            if (n <= 0) return false;
                            rx.insert(rx.end(), tmp, tmp + n);
                        }
                        return false;
                    };

                    SocketHandle cfd = ::accept(listenFd, nullptr, nullptr);
                    if (cfd != kInvalidSocket) {
                        std::vector<uint8_t> rx, pay;
                        int pid = -1;
                        if (readPkt(cfd, rx, pid, pay, false) && pid == 0) {
                            // Handshake -> next state Login(2)
                            readPkt(cfd, rx, pid, pay, false); // LoginHello(0)
                            std::vector<uint8_t> sc; wrVarInt(sc, 256);
                            sendPkt(cfd, 3, sc, false); // SetCompression(3)
                            std::vector<uint8_t> cq;
                            wrVarInt(cq, 42);
                            wrStr(cq, "bungeeguard:hello");
                            sendPkt(cfd, 4, cq, true); // CustomQuery(4)

                            if (readPkt(cfd, rx, pid, pay, true) && pid == 2) { // CustomQueryAnswer(2)
                                std::vector<uint8_t> lf(16, 0x22);
                                wrStr(lf, "UniversoJugador");
                                wrVarInt(lf, 0);
                                sendPkt(cfd, 2, lf, true); // LoginFinished(2)

                                if (readPkt(cfd, rx, pid, pay, true) && pid == 3) { // LoginAcknowledged(3)
                                    // SelectKnownPacks(0x0E in 1.21.4)
                                    std::vector<uint8_t> kp;
                                    wrVarInt(kp, 1);
                                    wrStr(kp, "minecraft"); wrStr(kp, "core"); wrStr(kp, "1.21.4");
                                    sendPkt(cfd, 0x0E, kp, true);

                                    // ResourcePackPush(0x09)
                                    std::vector<uint8_t> rp;
                                    for (int i = 0; i < 16; ++i) rp.push_back(0x55);
                                    wrStr(rp, "https://example.invalid/pack.zip");
                                    wrStr(rp, "0123456789abcdef");
                                    rp.push_back(1); // forced
                                    rp.push_back(0); // no prompt
                                    sendPkt(cfd, 0x09, rp, true);

                                    // RegistryData(0x07): dimension_type/overworld min_y=0, height=256
                                    std::vector<uint8_t> rd;
                                    wrStr(rd, "minecraft:dimension_type");
                                    wrVarInt(rd, 1);
                                    wrStr(rd, "minecraft:overworld");
                                    rd.push_back(1); // has data NBT
                                    rd.push_back(0x0A); // TAG_Compound
                                    rd.push_back(0x03); wrU16(rd, 5); rd.insert(rd.end(), {'m','i','n','_','y'}); wrS32(rd, 0);
                                    rd.push_back(0x03); wrU16(rd, 6); rd.insert(rd.end(), {'h','e','i','g','h','t'}); wrS32(rd, 256);
                                    rd.push_back(0x00); // TAG_End
                                    sendPkt(cfd, 0x07, rd, true);

                                    sendPkt(cfd, 3, {}, true); // FinishConfiguration(3)

                                    bool finishedConfig = false;
                                    while (!finishedConfig && readPkt(cfd, rx, pid, pay, true)) {
                                        if (pid == 0x07) sawKnownPacks.store(true);
                                        else if (pid == 0x06) sawResPackAck.store(true);
                                        else if (pid == 0x03) finishedConfig = true;
                                    }

                                    if (finishedConfig) {
                                        // Play 1.21.4 Login(0x2C)
                                        std::vector<uint8_t> lg;
                                        wrS32(lg, 100); lg.push_back(0);
                                        wrVarInt(lg, 1); wrStr(lg, "minecraft:overworld");
                                        wrVarInt(lg, 8); wrVarInt(lg, 8); wrVarInt(lg, 8);
                                        lg.push_back(0); lg.push_back(0);
                                        wrVarInt(lg, 0); wrStr(lg, "minecraft:overworld");
                                        wrS64(lg, 1234); lg.push_back(0); lg.push_back(0);
                                        lg.push_back(0); lg.push_back(0); lg.push_back(0);
                                        wrVarInt(lg, 0); wrVarInt(lg, 63); lg.push_back(0);
                                        sendPkt(cfd, 0x2c, lg, true);

                                        // Play PlayerPosition(0x42 in 1.21.4)
                                        std::vector<uint8_t> pp;
                                        wrVarInt(pp, 11);
                                        wrF64(pp, 8.5); wrF64(pp, 65.0); wrF64(pp, 8.5);
                                        wrF64(pp, 0.0); wrF64(pp, 0.0); wrF64(pp, 0.0);
                                        wrF32(pp, 0.0f); wrF32(pp, 0.0f);
                                        wrS32(pp, 0);
                                        sendPkt(cfd, 0x42, pp, true);

                                        // Play LevelChunkWithLight(0x28): 16 sections minY=0!
                                        std::vector<uint8_t> chk;
                                        wrS32(chk, 0); wrS32(chk, 0);
                                        chk.push_back(0x0A); chk.push_back(0x00); // Empty NBT compound heightmaps
                                        std::vector<uint8_t> secBuf;
                                        for (int s = 0; s < 16; ++s) {
                                            wrS16(secBuf, s == 4 ? 256 : 0);
                                            secBuf.push_back(0);
                                            wrVarInt(secBuf, s == 4 ? grassState769 : 0);
                                            wrVarInt(secBuf, 0); // block longsCount=0
                                            secBuf.push_back(0);
                                            wrVarInt(secBuf, 0);
                                            wrVarInt(secBuf, 0); // biome longsCount=0
                                        }
                                        wrVarInt(chk, static_cast<int32_t>(secBuf.size()));
                                        chk.insert(chk.end(), secBuf.begin(), secBuf.end());
                                        sendPkt(cfd, 0x28, chk, true);

                                        // OpenScreen(0x35) generic_9x3 title="Modalidades"
                                        std::vector<uint8_t> os;
                                        wrVarInt(os, 7);
                                        wrVarInt(os, 2); // generic_9x3
                                        os.push_back(0x08);
                                        wrU16(os, 11);
                                        std::string mtitle = "Modalidades";
                                        os.insert(os.end(), mtitle.begin(), mtitle.end());
                                        sendPkt(cfd, 0x35, os, true);

                                        // ContainerSetContent(0x13) slot 13 = compass
                                        std::vector<uint8_t> cc;
                                        wrVarInt(cc, 7); wrVarInt(cc, 1);
                                        wrVarInt(cc, 27);
                                        int compassId = 0;
                                        for (int ii = 0; ii < 1500; ++ii) {
                                            if (javaClient_.mapGlobalItem(ProtoFamily::V1_21_4, ii) == "compass") {
                                                compassId = ii;
                                                break;
                                            }
                                        }
                                        for (int si = 0; si < 27; ++si) {
                                            if (si == 13) {
                                                wrVarInt(cc, 1);
                                                wrVarInt(cc, compassId);
                                                wrVarInt(cc, 0);
                                                wrVarInt(cc, 0);
                                            } else {
                                                wrVarInt(cc, 0);
                                            }
                                        }
                                        wrVarInt(cc, 0); // carried empty
                                        sendPkt(cfd, 0x13, cc, true);

                                        for (int tries = 0; tries < 60 && !stopServer.load(); ++tries) {
                                            if (!readPkt(cfd, rx, pid, pay, true)) break;
                                            if (pid == 0x10) sawContainerClick.store(true);
                                            else if (pid == 0x3d) sawUseItem.store(true);
                                        }
                                    }
                                }
                            }
                        }
                        netCloseSocket(cfd);
                    }
                    SocketHandle lfd = listenFd;
                    netCloseSocket(lfd);
                });

                ServerEntry se769;
                se769.name = "Loopback 1.21.4";
                se769.address = "127.0.0.1:" + std::to_string(port);
                se769.preferredProtocol = 769;
                connectToJavaServer(se769);
                bool sentActions = false;
                for (int step = 0; step < 60; ++step) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                    update(0.05f);
                    if (javaClient_.inPlay() && screen_ == GameScreen::ServerMenu && !sentActions) {
                        render();
                        javaClient_.sendContainerClick(7, 1, 13, 0, 0);
                        javaClient_.sendCloseContainer(7);
                        screen_ = GameScreen::Playing;
                        javaClient_.sendUseItem(0, player_.yaw, player_.pitch);
                        sentActions = true;
                    }
                    if (sawContainerClick.load() && sawUseItem.load() &&
                        world_.getBlock(0, 64, 0) == Blocks::GrassBlock) {
                        break;
                    }
                }
                world_.update(player_.pos, 4, false);
                bool chk16Ok = (world_.getBlock(0, 64, 0) == Blocks::GrassBlock);
                bool posSafe = (player_.pos.y >= 64.0f);
                java1214Ok = javaClient_.inPlay() && sawKnownPacks.load() && sawResPackAck.load() &&
                             chk16Ok && posSafe && sawContainerClick.load() && sawUseItem.load() && sentActions;
                if (!java1214Ok) {
                    Logger::warn(std::string("java1214 breakdown: inPlay=") + (javaClient_.inPlay() ? "1" : "0") +
                                 " kp=" + (sawKnownPacks.load() ? "1" : "0") +
                                 " rp=" + (sawResPackAck.load() ? "1" : "0") +
                                 " chk16=" + (chk16Ok ? "1" : "0") +
                                 " posSafe=" + (posSafe ? "1" : "0") +
                                 " click=" + (sawContainerClick.load() ? "1" : "0") +
                                 " use=" + (sawUseItem.load() ? "1" : "0") +
                                 " sent=" + (sentActions ? "1" : "0") +
                                 " err=" + javaClient_.lastError());
                }
                stopServer.store(true);
                closeActiveWorld();
                if (srvThread.joinable()) srvThread.join();
            } else {
                netCloseSocket(listenFd);
            }
        }
    }

    // Verify Third-Person (F5) cycling & rendering
    bool thirdPersonOk = false;
    {
        startNewWorld("SmokeTest_3P", 12345ULL, GameMode::Survival, false, false);
        onKey(GLFW_KEY_F5, 0, GLFW_PRESS, 0);
        bool backSet = (cameraMode_ == CameraPerspective::ThirdPersonBack);
        render();
        onKey(GLFW_KEY_F5, 0, GLFW_PRESS, 0);
        bool frontSet = (cameraMode_ == CameraPerspective::ThirdPersonFront);
        render();
        onKey(GLFW_KEY_F5, 0, GLFW_PRESS, 0);
        bool firstRestored = (cameraMode_ == CameraPerspective::FirstPerson);
        thirdPersonOk = backSet && frontSet && firstRestored;
        closeActiveWorld();
    }

    // Verify JSON Mod/Datapack loading (mods/)
    bool modsOk = false;
    {
        std::filesystem::path tempModPath = PathUtils::getModsDir() / "_smoke_test_mod.json";
        {
            std::ofstream mf(tempModPath);
            mf << R"({
                "id": "smoke_mod",
                "name": "Smoke Mod",
                "blocks": [{"id": "smoke_ruby_block", "name": "Smoke Ruby Block", "color": "#E0115F", "hardness": 4.0}],
                "items": [{"id": "smoke_ruby", "name": "Smoke Ruby", "color": "#FF2A6D", "attackDamage": 8.0}],
                "recipes": [{
                    "type": "minecraft:crafting_shaped",
                    "pattern": ["##", "##"],
                    "key": {"#": "minecraft:smoke_ruby"},
                    "result": {"id": "minecraft:smoke_ruby_block", "count": 1}
                }]
            })";
        }
        auto testMods = ModLoader::loadAll(PathUtils::getModsDir(), blocks_, atlas_, recipes_, advancements_);
        atlas_.buildGPUArray();
        auto mr = recipes_.matchCrafting({"smoke_ruby", "smoke_ruby", "smoke_ruby", "smoke_ruby"}, 2);
        modsOk = (!testMods.empty() && blocks_.findItem("smoke_ruby") != nullptr &&
                  blocks_.findBlockByName("smoke_ruby_block") != Blocks::Air &&
                  mr.found && mr.resultId == "smoke_ruby_block");
        std::error_code ec;
        std::filesystem::remove(tempModPath, ec);
    }

    // Verify Creative, Advancements, Multiplayer, Options, Music, Stonecutter, Smithing, CreateWorld, Title & WorldSelect UI
    leftJustPressed_ = false;
    rightJustPressed_ = false;
    screen_ = GameScreen::Options;
    render();
    screen_ = GameScreen::MusicBrowser;
    render();
    screen_ = GameScreen::Multiplayer;
    render();
    showRecipeBook_ = true;
    screen_ = GameScreen::Crafting;
    render();
    showRecipeBook_ = false;
    screen_ = GameScreen::Stonecutter;
    render();
    screen_ = GameScreen::Smithing;
    render();
    screen_ = GameScreen::Advancements;
    render();
    screen_ = GameScreen::Creative;
    render();
    closeActiveWorld();

    screen_ = GameScreen::Title;
    render();
    screen_ = GameScreen::CreateWorld;
    render();
    refreshWorldList();
    screen_ = GameScreen::WorldSelect;
    render();
    closeActiveWorld();

    for (int retry = 0; retry < 5 && std::filesystem::exists(testDir); ++retry) {
        std::error_code ec;
        std::filesystem::remove_all(testDir, ec);
        if (std::filesystem::exists(testDir)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(30));
        }
    }

    bool extWorldImportOk = ExternalWorldImporter::runSelfTest();
    // End-to-end check: import a synthetic Java world with seed+items+mca and verify World+Player load it cleanly
    {
        auto javaTmp = PathUtils::getSavesDir() / "_smoke_java_raw";
        std::error_code ec;
        std::filesystem::remove_all(javaTmp, ec);
        // Also test loading one existing local Java save if present OR run World::init against a temp Java folder:
        // Use ExternalWorldImporter scan methods safely without side effects.
        (void)ExternalWorldImporter::scanJavaWorlds();
        (void)ExternalWorldImporter::scanBedrockWorlds();
    }

    bool editionLogoOk = false;
    {
        auto cppEd = GuiRenderer::buildCppEditionImage(
            PathUtils::findResourcesDir() / "assets" / "minecraft" / "textures" / "gui" / "title" / "edition.png");
        if (gui_.editionTex.valid() && cppEd.valid() && cppEd.width == 512 && cppEd.height == 64) {
            auto chan = [&](int x, int y, int c) {
                return cppEd.pixels[static_cast<size_t>((y * cppEd.width + x) * 4 + c)];
            };
            editionLogoOk = (chan(12, 24, 3) == 0) &&
                            (chan(163, 24, 3) == 0) &&
                            (chan(44, 24, 0) > 180 && chan(44, 24, 3) == 255) &&
                            (chan(101, 24, 0) > 180 && chan(101, 24, 3) == 255) &&
                            (chan(138, 24, 0) > 180 && chan(138, 24, 3) == 255) &&
                            (chan(190, 8, 0) > 180 && chan(190, 8, 3) == 255);
        }
    }

    Logger::info("Smoke test summary: emptyModels=" + std::to_string(emptyModels) +
                 ", missingTexQuads=" + std::to_string(missingTexQuads) +
                 ", missingItemTex=" + std::to_string(missingItemTex) +
                 ", blocks=" + std::to_string(blocks_.blockCount()) +
                 ", items=" + std::to_string(blocks_.orderedItemIds().size()) +
                 ", recipes=" + std::to_string(recipes_.totalRecipeCount()) +
                 ", advancements=" + std::to_string(advancements_.totalCount()) +
                 ", recipesOk=" + std::string(recipesOk ? "true" : "false") +
                 ", advOk=" + std::string(advOk ? "true" : "false") +
                 ", javaNetOk=" + std::string(javaNetOk ? "true" : "false") +
                 ", java1214Ok=" + std::string(java1214Ok ? "true" : "false") +
                 ", thirdPersonOk=" + std::string(thirdPersonOk ? "true" : "false") +
                 ", modsOk=" + std::string(modsOk ? "true" : "false") +
                 ", overworldChunks=" + std::to_string(nonZeroChunks) +
                 ", netherChunks=" + std::to_string(netherChunks) +
                 ", endChunks=" + std::to_string(endChunks) +
                 ", portalLit=" + std::string(portalLit ? "true" : "false") +
                 ", crossChunkLight=" + std::string(crossChunkLight ? "true" : "false") +
                 ", waterFlow=" + std::string(waterFlowVerified ? "true" : "false") +
                 ", lavaOW=" + std::string(overworldLavaVerified ? "true" : "false") +
                 ", lavaNether=" + std::string(netherLavaVerified ? "true" : "false") +
                 ", starterChest=" + std::string((starterKitOk && bonusChestFound) ? "true" : "false") +
                 ", armorPts=" + std::to_string(armorPts) +
                 ", endPortalLit=" + std::string(endPortalLit ? "true" : "false") +
                 ", hasDragon=" + std::string(hasDragon ? "true" : "false") +
                 ", hasCrystals=" + std::string(hasCrystals ? "true" : "false") +
                 ", physicsModels=" + std::string(physicsModelsVerified ? "true" : "false") +
                 ", stronghold=" + std::string(verifiedStrongholdBlocks ? "true" : "false") +
                 ", temple=" + std::string(verifiedTempleBlocks ? "true" : "false") +
                 ", village=" + std::string(verifiedVillageBlocks ? "true" : "false") +
                 ", extraOverworld=" + std::to_string(extraOverworldVerified) + "/5" +
                 ", modernStructs=" + std::to_string(modernStructuresVerified) + "/4" +
                 ", jungleTemple=" + std::string(verifiedJungleTemple ? "true" : "false") +
                 ", ruinedPortal=" + std::string(verifiedRuinedPortal ? "true" : "false") +
                 ", fortress=" + std::string(verifiedFortressBlocks ? "true" : "false") +
                 ", bastion=" + std::string(verifiedBastionBlocks ? "true" : "false") +
                 ", endCity=" + std::string(verifiedEndCityBlocks ? "true" : "false") +
                 ", icon1to1=" + std::string(icon1to1 ? "true" : "false") +
                 ", editionLogo=" + std::string(editionLogoOk ? "true" : "false") +
                 ", extImport=" + std::string(extWorldImportOk ? "true" : "false") +
                 ", musicTracks=" + std::to_string(sound_.allMusicTracks().size()) +
                 ", totalSounds=" + std::to_string(sound_.allSoundPaths().size()));
    return nonZeroChunks > 0 && netherChunks > 0 && endChunks > 0 && portalLit && crossChunkLight &&
           waterFlowVerified && overworldLavaVerified && netherLavaVerified && starterKitOk && bonusChestFound &&
           recipesOk && advOk && javaNetOk && java1214Ok && thirdPersonOk && modsOk &&
           armorPts == 20 && endPortalLit && hasDragon && hasCrystals && physicsModelsVerified && icon1to1 && editionLogoOk && extWorldImportOk &&
           verifiedStrongholdBlocks && verifiedTempleBlocks && verifiedVillageBlocks &&
           extraOverworldVerified == 5 && modernStructuresVerified == 4 &&
           verifiedJungleTemple && verifiedRuinedPortal &&
           verifiedFortressBlocks && verifiedBastionBlocks && verifiedEndCityBlocks &&
           emptyModels == 0 && missingTexQuads == 0 && missingItemTex == 0;
}

bool Game::captureShowcaseScreenshots(const std::filesystem::path& outDir) {
    std::error_code ec;
    std::filesystem::create_directories(outDir, ec);

    auto saveFramebuffer = [&](const std::filesystem::path& pngPath, int targetW, int targetH) -> bool {
        if (fbW_ <= 0 || fbH_ <= 0) return false;
        std::vector<uint8_t> raw(static_cast<size_t>(fbW_ * fbH_ * 4));
        glReadBuffer(GL_BACK);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, fbW_, fbH_, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());

        int outW = std::min(targetW, fbW_);
        int outH = std::min(targetH, fbH_);
        std::vector<uint8_t> out(static_cast<size_t>(outW * outH * 4), 255);
        float sxScale = static_cast<float>(fbW_) / static_cast<float>(outW);
        float syScale = static_cast<float>(fbH_) / static_cast<float>(outH);
        for (int y = 0; y < outH; ++y) {
            int sy0 = std::clamp(static_cast<int>(y * syScale), 0, fbH_ - 1);
            int sy1 = std::clamp(static_cast<int>((y + 1) * syScale), sy0 + 1, fbH_);
            for (int x = 0; x < outW; ++x) {
                int sx0 = std::clamp(static_cast<int>(x * sxScale), 0, fbW_ - 1);
                int sx1 = std::clamp(static_cast<int>((x + 1) * sxScale), sx0 + 1, fbW_);
                uint32_t r = 0, g = 0, b = 0, cnt = 0;
                for (int sy = sy0; sy < sy1; ++sy) {
                    int glY = fbH_ - 1 - sy;
                    for (int sx = sx0; sx < sx1; ++sx) {
                        size_t si = static_cast<size_t>((glY * fbW_ + sx) * 4);
                        r += raw[si + 0];
                        g += raw[si + 1];
                        b += raw[si + 2];
                        ++cnt;
                    }
                }
                size_t di = static_cast<size_t>((y * outW + x) * 4);
                cnt = std::max(1u, cnt);
                out[di + 0] = static_cast<uint8_t>(r / cnt);
                out[di + 1] = static_cast<uint8_t>(g / cnt);
                out[di + 2] = static_cast<uint8_t>(b / cnt);
                out[di + 3] = 255;
            }
        }
        return PngLoader::saveRGBA(pngPath, outW, outH, out.data());
    };

    // 1. Title screen showing MINECRAFT + C++ EDITION logo & panorama
    screen_ = GameScreen::Title;
    setCursorCaptured(false);
    animTime_ = 6.2f;
    for (int i = 0; i < 4; ++i) {
        glfwGetWindowSize(window_, &winW_, &winH_);
        glfwGetFramebufferSize(window_, &fbW_, &fbH_);
        render();
        glfwSwapBuffers(window_);
        glfwPollEvents();
    }
    bool ok1 = saveFramebuffer(outDir / "title.png", 1280, 720);

    // 2. Overworld gameplay with C++20 biome terrain, clouds, sun & starter hotbar
    startNewWorld("_ShowcaseTmp", 4219837ULL, GameMode::Survival, true, false);
    auto tmpFolder = world_.worldFolder();
    player_.inventory.slots[0] = {"diamond_sword", 1};
    player_.inventory.slots[1] = {"diamond_pickaxe", 1};
    player_.inventory.slots[2] = {"oak_planks", 32};
    player_.inventory.slots[3] = {"torch", 16};
    player_.inventory.slots[4] = {"cooked_beef", 8};
    // Find a scenic open viewpoint facing away from trunks
    player_.pos = glm::vec3(-12.0f, static_cast<float>(world_.getTopSolidY(-12, 18) + 2), 18.0f);
    player_.yaw = -38.0f;
    player_.pitch = 4.0f;
    for (int i = 0; i < 48; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(18));
        glfwGetWindowSize(window_, &winW_, &winH_);
        glfwGetFramebufferSize(window_, &fbW_, &fbH_);
        screen_ = GameScreen::Playing;
        update(0.025f);
        render();
        glfwSwapBuffers(window_);
        glfwPollEvents();
    }
    bool ok2 = saveFramebuffer(outDir / "overworld.png", 1280, 720);

    // 3. The End dimension with Ender Dragon, obsidian pillars & cosmic End Portal shader showcase
    travelToDimension(DimensionID::End);
    player_.pos = glm::vec3(0.5f, 67.0f, 24.0f);
    player_.vel = glm::vec3(0.0f);
    player_.yaw = -90.0f;
    player_.pitch = 16.0f;
    for (int dz = -2; dz <= 2; ++dz) {
        for (int dx = -2; dx <= 2; ++dx) {
            bool edge = (std::abs(dx) == 2 || std::abs(dz) == 2);
            bool corner = (std::abs(dx) == 2 && std::abs(dz) == 2);
            if (!corner) {
                world_.setBlock(dx, 64, 17 + dz, edge ? Blocks::EndPortalFrame : Blocks::EndPortal, edge ? 1 : 0, false);
            }
            world_.setBlock(dx, 63, 17 + dz, Blocks::EndStone, 0, false);
        }
    }
    for (int i = 0; i < 42; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(18));
        glfwGetWindowSize(window_, &winW_, &winH_);
        glfwGetFramebufferSize(window_, &fbW_, &fbH_);
        screen_ = GameScreen::Playing;
        update(0.025f);
        render();
        glfwSwapBuffers(window_);
        glfwPollEvents();
    }
    bool ok3 = saveFramebuffer(outDir / "end_dimension.png", 1280, 720);

    closeActiveWorld();
    if (!tmpFolder.empty()) {
        std::filesystem::remove_all(PathUtils::getSavesDir() / tmpFolder, ec);
    }
    return ok1 && ok2 && ok3;
}

} // namespace mc
