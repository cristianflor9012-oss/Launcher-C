#pragma once

#include "assets/AdvancementManager.hpp"
#include "assets/LanguageManager.hpp"
#include "assets/ModLoader.hpp"
#include "assets/ModelLoader.hpp"
#include "assets/RecipeManager.hpp"
#include "assets/SoundEngine.hpp"
#include "assets/TextureAtlas.hpp"
#include "core/Config.hpp"
#include "entity/Mob.hpp"
#include "entity/Player.hpp"
#include "net/JavaClient.hpp"
#include "render/FontRenderer.hpp"
#include "render/GuiRenderer.hpp"
#include "render/SkyRenderer.hpp"
#include "render/WorldRenderer.hpp"
#include "world/Biome.hpp"
#include "world/Block.hpp"
#include "world/World.hpp"
#include <GLFW/glfw3.h>
#include <string>
#include <unordered_map>
#include <vector>

namespace mc {

enum class GameScreen {
    Title = 0,
    WorldSelect,
    CreateWorld,
    Playing,
    Pause,
    Inventory,
    Crafting,
    Furnace,
    Chest,
    Stonecutter,
    Smithing,
    Creative,
    Advancements,
    Multiplayer,
    ServerMenu,
    Options,
    MusicBrowser,
    Chat,
    Dead,
    Credits
};

enum class CameraPerspective : uint8_t {
    FirstPerson = 0,
    ThirdPersonBack = 1,
    ThirdPersonFront = 2
};

class Game {
public:
    struct LaunchOptions {
        std::string username;
        int worldType = -1;
        std::string autoServer;
    };

    void setLaunchOptions(const LaunchOptions& opts) { launchOpts_ = opts; }
    bool init();
    bool runSmokeTest();
    bool captureShowcaseScreenshots(const std::filesystem::path& outDir);
    void run();
    void shutdown();

    // GLFW callbacks forwarders
    void onKey(int key, int scancode, int action, int mods);
    void onChar(unsigned int codepoint);
    void onMouseButton(int button, int action, int mods);
    void onCursorPos(double x, double y);
    void onScroll(double xoff, double yoff);

private:
    GLFWwindow* window_ = nullptr;
    int winW_ = 1280;
    int winH_ = 760;
    int fbW_ = 1280;
    int fbH_ = 760;

    GameConfig config_;
    TextureAtlas atlas_;
    ModelLoader modelLoader_;
    BlockRegistry blocks_;
    BiomeRegistry biomes_;
    LanguageManager lang_;
    RecipeManager recipes_;
    AdvancementManager advancements_;
    JavaClient javaClient_;
    SoundEngine sound_;

    FontRenderer font_;
    SkyRenderer skyRenderer_;
    WorldRenderer worldRenderer_;
    GuiRenderer gui_;

    World world_;
    Player player_;
    EntityManager entities_;
    bool worldLoaded_ = false;
    bool dragonDefeated_ = false;

    GameScreen screen_ = GameScreen::Title;
    GameScreen returnScreen_ = GameScreen::Title;

    std::string splashText_;
    float animTime_ = 0.0f;
    float fpsTimer_ = 0.0f;
    int frameCount_ = 0;
    int currentFps_ = 60;
    bool showF3_ = false;
    bool isFullscreen_ = false;
    int savedWinX_ = 80;
    int savedWinY_ = 80;
    int savedWinW_ = 1280;
    int savedWinH_ = 760;

    // Input state
    double mouseX_ = 0.0;
    double mouseY_ = 0.0;
    double lastMouseX_ = 0.0;
    double lastMouseY_ = 0.0;
    bool firstMouse_ = true;
    bool leftDown_ = false;
    bool rightDown_ = false;
    bool leftJustPressed_ = false;
    bool rightJustPressed_ = false;
    bool shiftDown_ = false;
    bool doubleTapSprint_ = false;
    float lastWTapTime_ = -10.0f;

    // UI text fields & scroll states
    std::vector<WorldSaveMeta> savedWorlds_;
    std::unordered_map<std::string, Texture2D> worldIcons_;
    int selectedWorldIdx_ = -1;
    int worldScroll_ = 0;
    float lastWorldClickTime_ = -10.0f;
    int lastClickedWorldIdx_ = -1;
    float worldLoadedTimer_ = 0.0f;
    bool worldIconCaptured_ = false;
    bool requestIconCapture_ = false;

    std::string newWorldName_ = "Nuevo Mundo";
    std::string newWorldSeed_ = "";
    GameMode newWorldMode_ = GameMode::Survival;
    WorldType newWorldType_ = WorldType::Normal;
    bool createKeepInventory_ = false;
    bool createBonusChest_ = true;
    bool createStarterItems_ = true;
    bool keepInventory_ = false;
    glm::ivec3 activeChestPos_{0};
    int activeInputField_ = 0; // 0=none, 1=worldName, 2=seed, 3=search, 4=chat
    bool suppressNextChar_ = false;

    std::string searchQuery_;
    bool showRecipeBook_ = false;
    int recipeBookTab_ = 0; // 0=All, 1=Crafting, 2=Furnace/Cut/Smith
    int recipeBookPage_ = 0;
    int selectedRecipePreview_ = -1;
    int advTab_ = 0;
    float advPanX_ = 0.0f;
    float advPanY_ = 0.0f;
    float advCheckTimer_ = 0.0f;
    std::vector<ServerEntry> serverList_;
    int selectedServerIdx_ = 0;
    int serverScroll_ = 0;
    std::string mpServerName_ = "Servidor Java";
    std::string mpServerAddr_ = "127.0.0.1:25565";
    std::string mpNick_ = "JugadorXtra";
    LaunchOptions launchOpts_;
    int mpProtoChoice_ = 0; // 0=Auto, 1=26.4, 2=1.21.4(769), 3=1.21.1(767)
    int musicTab_ = 0; // 0 = Music & Discs (93), 1 = All Sounds (5231)
    int musicScroll_ = 0;
    int creativeTab_ = 0; // 0=All, 1=Building, 2=Nature, 3=Tools, 4=Resources, 5=Food, 6=Discs
    int creativeScroll_ = 0;
    CameraPerspective cameraMode_ = CameraPerspective::FirstPerson;
    GameScreen optionsReturnScreen_ = GameScreen::Title;
    int lastSentHotbar_ = -1;
    std::vector<LoadedMod> loadedMods_;

    std::string chatInput_;
    std::vector<ChatLine> chatLines_;
    std::vector<std::string> chatHistory_;
    int chatHistoryIdx_ = -1;

    struct CreditLine {
        std::string text;
        glm::vec4 color{1.0f};
        float scale = 1.0f;
        bool centered = false;
        bool obfuscated = false;
        float yOffset = 0.0f;
    };
    std::vector<CreditLine> creditLines_;
    float creditsScrollY_ = 0.0f;
    float creditsTotalHeight_ = 0.0f;

    void setCursorCaptured(bool captured);
    void toggleFullscreen();
    int computeGuiScale() const;
    void refreshWorldList();
    void captureWorldIcon(const std::string& folderName);
    void startNewWorld(const std::string& name, uint64_t seed, GameMode mode,
                       bool bonusChest = false, bool starterItems = false,
                       WorldType worldType = WorldType::Normal, bool keepInventory = false);
    void loadSavedWorld(const WorldSaveMeta& meta);
    void saveCurrentWorldMeta() const;
    void closeActiveWorld();
    void handlePlayerDeath();
    void travelToDimension(DimensionID targetDim);
    void startEndCredits();
    void finishEndCredits();
    void loadServerList();
    void saveServerList() const;
    void connectToJavaServer(const ServerEntry& srv);

    void pushChat(const std::string& msg);
    void notifyAdvancements(const std::vector<std::string>& unlocked);
    void executeCommand(const std::string& cmd);

    void update(float dt);
    void render();

    // UI Screen renderers (using gui coords)
    void renderTitleScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderWorldSelectScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderCreateWorldScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderPauseScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderOptionsScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderMusicBrowserScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderContainerScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderCreativeScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderAdvancementsScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderMultiplayerScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderServerMenuScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderChatScreen(int gw, int gh, const glm::mat4& ortho);
    void renderDeathScreen(int gw, int gh, float gmx, float gmy, const glm::mat4& ortho);
    void renderCreditsScreen(int gw, int gh, const glm::mat4& ortho);

    void handleSlotInteraction(ItemStack& slot, bool leftClick, bool rightClick, bool shiftClick);
};

} // namespace mc
