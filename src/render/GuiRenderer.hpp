#pragma once

#include "assets/LanguageManager.hpp"
#include "assets/SoundEngine.hpp"
#include "assets/Texture.hpp"
#include "assets/TextureAtlas.hpp"
#include "entity/Inventory.hpp"
#include "entity/Player.hpp"
#include "render/FontRenderer.hpp"
#include "render/Shader.hpp"
#include "world/Block.hpp"
#include "world/World.hpp"
#include "render/GLPlatform.hpp"
#include <array>
#include <filesystem>
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace mc {

struct ChatLine {
    std::string text;
    float age = 0.0f;
};

class GuiRenderer {
public:
    static ImageData buildCppEditionImage(const std::filesystem::path& editionPngPath);

    void init(const std::filesystem::path& mcAssetsDir);
    void destroy();

    void renderPanorama(int winW, int winH, float timeSec);

    void drawRect(float x, float y, float w, float h, const glm::vec4& color, const glm::mat4& ortho);
    void drawInputFrame(float x, float y, float w, float h, const glm::vec4& bg,
                        const glm::vec4& border, const glm::mat4& ortho);
    void drawTexture(const Texture2D& tex, float x, float y, float w, float h,
                     float u0 = 0.0f, float v0 = 0.0f, float u1 = 1.0f, float v1 = 1.0f,
                     const glm::vec4& tint = glm::vec4(1.0f), const glm::mat4& ortho = glm::mat4(1.0f));
    void drawNineSlice(const Texture2D& tex, float x, float y, float w, float h,
                       const glm::vec4& tint, const glm::mat4& ortho);
    void drawTiledTexture(const Texture2D& tex, float x, float y, float w, float h,
                          float tileW, float tileH, const glm::vec4& tint, const glm::mat4& ortho);

    bool drawButton(float x, float y, float w, float h, const std::string& label,
                    float mx, float my, bool mouseJustPressed, FontRenderer& font,
                    const glm::mat4& ortho, SoundEngine* sound = nullptr, bool disabled = false);

    bool drawSlider(float x, float y, float w, float h, const std::string& label,
                    float& normVal, float mx, float my, bool mouseDown,
                    FontRenderer& font, const glm::mat4& ortho);

    void drawItemIcon(const ItemStack& stack, float x, float y, float size,
                      const TextureAtlas& atlas, const BlockRegistry& blocks,
                      const BiomeRegistry& biomes, FontRenderer& font, const glm::mat4& ortho, bool showCount = true);
    void resetIconDepth() { iconZBase_ = 0.0f; }

    void drawHUD(int guiW, int guiH, float guiScale, const Player& player, const World& world,
                 const BlockRegistry& blocks, const BiomeRegistry& biomes, const TextureAtlas& atlas,
                 FontRenderer& font, SoundEngine& sound, const LanguageManager& lang,
                 const std::vector<ChatLine>& chatLines, bool showF3, int fps, const RaycastHit& hit,
                 const glm::mat4& ortho, float bossRatio = -1.0f, bool targetMobInReach = false, bool chatOpen = false);

    void drawAdvancementToast(int guiW, const std::string& header, const std::string& title,
                              const std::string& iconItem, const std::string& frame,
                              float timer, float duration,
                              const TextureAtlas& atlas, const BlockRegistry& blocks,
                              const BiomeRegistry& biomes, FontRenderer& font, const glm::mat4& ortho);

    // Public textures used by screens
    Texture2D logoTex;
    Texture2D editionTex;
    Texture2D invBgTex;
    Texture2D craftBgTex;
    Texture2D furnaceBgTex;
    Texture2D chestBgTex;
    Texture2D stonecutterBgTex;
    Texture2D smithingBgTex;
    Texture2D mapBgTex;
    Texture2D advWindowTex;
    Texture2D advToastTex;
    std::array<Texture2D, 5> advBgTex{}; // story, nether, end, adventure, husbandry
    Texture2D burnProgTex;
    Texture2D litProgTex;
    Texture2D btnTex;
    Texture2D btnHoverTex;
    Texture2D btnDisTex;
    Texture2D menuBgTex;
    Texture2D menuListBgTex;
    Texture2D headerSepTex;
    Texture2D footerSepTex;
    Texture2D worldJoinTex;
    Texture2D worldJoinHoverTex;
    Texture2D unknownWorldTex;
    std::array<Texture2D, 4> armorHintTex{};
    Texture2D shieldHintTex;

private:
    Shader colorShader_;
    Shader texShader_;
    Shader atlasShader_;
    Shader panoShader_;

    std::array<Texture2D, 6> panoramaTex_{};
    Texture2D hotbarTex_;
    Texture2D hotbarSelTex_;
    Texture2D crosshairTex_;
    Texture2D crosshairAttackBgTex_;
    Texture2D crosshairAttackProgTex_;
    Texture2D crosshairAttackFullTex_;
    Texture2D heartContTex_;
    Texture2D heartFullTex_;
    Texture2D heartHalfTex_;
    Texture2D heartContBlinkTex_;
    Texture2D heartFullBlinkTex_;
    Texture2D heartHalfBlinkTex_;
    Texture2D foodEmptyTex_;
    Texture2D foodFullTex_;
    Texture2D foodHalfTex_;
    Texture2D airTex_;
    Texture2D airEmptyTex_;
    Texture2D xpBgTex_;
    Texture2D xpProgTex_;
    Texture2D bossBarBgTex_;
    Texture2D bossBarProgTex_;
    Texture2D armorEmptyTex_;
    Texture2D armorFullTex_;
    Texture2D armorHalfTex_;
    Texture2D offhandLeftTex_;
    Texture2D vignetteTex_;
    Texture2D portalOverlayTex_;
    Texture2D underwaterOverlayTex_;
    Texture2D pumpkinBlurTex_;
    Texture2D fireOverlayTex_;
    Texture2D liveMapTex_;
    int lastMapX_ = 999999;
    int lastMapZ_ = 999999;
    int lastMapDim_ = -1;
    uint64_t lastMapSeed_ = 0;
    float iconZBase_ = 0.0f;

    GLuint quadVao_ = 0, quadVbo_ = 0;
    GLuint dynTexVao_ = 0, dynTexVbo_ = 0;
    GLuint panoVao_ = 0, panoVbo_ = 0;
    GLuint isoVao_ = 0, isoVbo_ = 0;
};

} // namespace mc
