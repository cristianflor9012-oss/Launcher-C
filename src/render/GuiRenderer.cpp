#include "render/GuiRenderer.hpp"
#include "assets/PngLoader.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <glm/gtc/matrix_transform.hpp>

namespace mc {

namespace {

const char* GUI_COL_VERT = R"(#version 410 core
layout(location = 0) in vec2 aPos;
uniform mat4 uMVP;
void main() {
    gl_Position = uMVP * vec4(aPos, 0.0, 1.0);
}
)";

const char* GUI_COL_FRAG = R"(#version 410 core
uniform vec4 uColor;
out vec4 FragColor;
void main() {
    FragColor = uColor;
}
)";

const char* GUI_TEX_VERT = R"(#version 410 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
uniform mat4 uMVP;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 0.0, 1.0);
}
)";

const char* GUI_TEX_FRAG = R"(#version 410 core
in vec2 vUV;
uniform sampler2D uTex;
uniform vec4 uTint;
out vec4 FragColor;
void main() {
    vec4 t = texture(uTex, vUV) * uTint;
    if (t.a < 0.01) discard;
    FragColor = t;
}
)";

const char* GUI_ATLAS_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in float aLayer;
layout(location = 3) in vec4 aColor;
uniform mat4 uOrtho;
out vec2 vUV;
out float vLayer;
out vec4 vColor;
void main() {
    vUV = aUV;
    vLayer = aLayer;
    vColor = aColor;
    gl_Position = uOrtho * vec4(aPos, 1.0);
}
)";

const char* GUI_ATLAS_FRAG = R"(#version 410 core
in vec2 vUV;
in float vLayer;
in vec4 vColor;
uniform sampler2DArray uAtlas;
uniform sampler2DArray uAtlas2;
uniform int uAtlasSplit;
out vec4 FragColor;
void main() {
    float layer = floor(vLayer + 0.5);
    vec4 tex = (layer >= float(uAtlasSplit))
        ? texture(uAtlas2, vec3(vUV, layer - float(uAtlasSplit)))
        : texture(uAtlas, vec3(vUV, layer));
    vec4 t = tex * vColor;
    if (t.a < 0.05) discard;
    FragColor = t;
}
)";

const char* PANO_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
uniform mat4 uMVP;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* PANO_FRAG = R"(#version 410 core
in vec2 vUV;
uniform sampler2D uTex;
out vec4 FragColor;
void main() {
    FragColor = texture(uTex, vUV);
}
)";

float sdMiterBox(float px, float py, float x0, float y0, float x1, float y1) {
    float dx = std::abs(px - 0.5f * (x0 + x1)) - 0.5f * (x1 - x0);
    float dy = std::abs(py - 0.5f * (y0 + y1)) - 0.5f * (y1 - y0);
    return std::max(dx, dy);
}

float sdPlusGlyph(float px, float py, float x0) {
    float vBar = sdMiterBox(px, py, x0 + 10.0f, 9.0f, x0 + 19.5f, 38.0f);
    float hBar = sdMiterBox(px, py, x0, 19.0f, x0 + 29.5f, 28.5f);
    return std::min(vBar, hBar);
}

// Signed L-inf distance to crisp Mojang-style "C++" front faces (including subtle perspective lean).
float cppPrefixSDF(float px, float py) {
    float s = std::clamp(43.5f - py, 0.0f, 40.0f) * 0.00018f;
    float gx = (px - 256.0f * s) / (1.0f - s);
    float gy = py;

    constexpr float cX0 = 38.5f;
    constexpr float cX1 = 78.5f;
    float cLeftLeg  = sdMiterBox(gx, gy, cX0,        11.0f, cX0 + 10.0f, 36.0f);
    float cTopCap   = sdMiterBox(gx, gy, cX0 + 6.0f,  4.0f, cX1 -  4.0f, 14.0f);
    float cTopRight = sdMiterBox(gx, gy, cX0 + 6.0f,  8.0f, cX1,         14.0f);
    float cBotRight = sdMiterBox(gx, gy, cX0 + 6.0f, 33.0f, cX1,         39.5f);
    float cBotCap   = sdMiterBox(gx, gy, cX0 + 6.0f, 33.0f, cX1 -  4.0f, 43.55f);
    float dC = std::min({cLeftLeg, cTopCap, cTopRight, cBotRight, cBotCap});
    return std::min(dC, std::min(sdPlusGlyph(gx, gy, 86.5f), sdPlusGlyph(gx, gy, 123.5f)));
}

void renderCppPrefix(ImageData& out) {
    constexpr int xMin = 30;
    constexpr int xMax = 162;
    constexpr int yMin = 0;
    constexpr int yMax = 56;
    const glm::vec3 faceBase(208.0f, 197.0f, 192.0f);
    const glm::vec3 faceTopRim(188.0f, 178.0f, 174.0f);
    const glm::vec3 faceBotRim(224.0f, 214.0f, 211.0f);
    const glm::vec3 extTopCol(61.0f, 57.0f, 56.0f);
    const glm::vec3 extBotCol(50.0f, 47.0f, 46.0f);

    for (int y = yMin; y < yMax; ++y) {
        float cy = static_cast<float>(y) + 0.5f;
        for (int x = xMin; x < xMax; ++x) {
            float cx = static_cast<float>(x) + 0.5f;
            float dFace = cppPrefixSDF(cx, cy);
            float dSil = dFace;
            float extDepth = 0.0f;
            for (int step = 1; step <= 29; ++step) {
                float t = static_cast<float>(step) * 0.25f;
                float d = cppPrefixSDF(cx, cy - t);
                if (d < dSil) {
                    dSil = d;
                    extDepth = t;
                }
            }

            float covOut = std::clamp(4.45f - dSil, 0.0f, 1.0f);
            if (covOut <= 0.0f) continue;

            float covExt = std::clamp(0.5f - dSil, 0.0f, 1.0f);
            float covFace = std::clamp(0.5f - dFace, 0.0f, 1.0f);

            float topRim = std::clamp(cppPrefixSDF(cx, cy - 1.0f) + 0.45f, 0.0f, 1.0f);
            float botRim = std::clamp(cppPrefixSDF(cx, cy + 1.0f) + 0.45f, 0.0f, 1.0f);
            glm::vec3 faceCol = glm::mix(faceBase, faceTopRim, topRim * (1.0f - botRim));
            faceCol = glm::mix(faceCol, faceBotRim, botRim * (1.0f - topRim));

            float extT = std::clamp((extDepth - 5.75f) / 1.5f, 0.0f, 1.0f);
            glm::vec3 extCol = glm::mix(extTopCol, extBotCol, extT);

            glm::vec3 premul = faceCol * covFace + extCol * std::max(covExt - covFace, 0.0f);
            glm::vec3 rgb = premul / std::max(covOut, 1e-4f);

            size_t idx = static_cast<size_t>((y * out.width + x) * 4);
            out.pixels[idx + 0] = static_cast<uint8_t>(std::clamp(std::lround(rgb.r), 0L, 255L));
            out.pixels[idx + 1] = static_cast<uint8_t>(std::clamp(std::lround(rgb.g), 0L, 255L));
            out.pixels[idx + 2] = static_cast<uint8_t>(std::clamp(std::lround(rgb.b), 0L, 255L));
            out.pixels[idx + 3] = static_cast<uint8_t>(std::clamp(std::lround(covOut * 255.0f), 0L, 255L));
        }
    }
}

} // namespace

ImageData GuiRenderer::buildCppEditionImage(const std::filesystem::path& editionPngPath) {
    ImageData edImg;
    if (!PngLoader::load(editionPngPath, edImg) || !edImg.valid()) {
        return {};
    }

    ImageData out;
    out.width = 512;
    out.height = 64;
    out.pixels.assign(static_cast<size_t>(out.width * out.height * 4), 0);

    renderCppPrefix(out);

    // Copy Mojang's "EDITION" slice (x = 204..511 in 512x64 layout) centered alongside "C++".
    constexpr int srcBaseX = 204;
    constexpr int sliceW = 512 - srcBaseX;
    constexpr int dstBaseX = 169;
    bool exactRes = (edImg.width == 512 && edImg.height == 64);
    for (int y = 0; y < out.height; ++y) {
        int sy = exactRes ? y : std::clamp(y * edImg.height / out.height, 0, edImg.height - 1);
        for (int dx = 0; dx < sliceW; ++dx) {
            int sx = exactRes
                ? (srcBaseX + dx)
                : std::clamp((srcBaseX + dx) * edImg.width / out.width, 0, edImg.width - 1);
            size_t sIdx = static_cast<size_t>((sy * edImg.width + sx) * 4);
            size_t dIdx = static_cast<size_t>((y * out.width + (dstBaseX + dx)) * 4);
            for (int c = 0; c < 4; ++c) {
                out.pixels[dIdx + c] = edImg.pixels[sIdx + c];
            }
        }
    }

    return out;
}

void GuiRenderer::init(const std::filesystem::path& mcAssetsDir) {
    destroy();

    colorShader_.compile(GUI_COL_VERT, GUI_COL_FRAG, "gui_col");
    texShader_.compile(GUI_TEX_VERT, GUI_TEX_FRAG, "gui_tex");
    atlasShader_.compile(GUI_ATLAS_VERT, GUI_ATLAS_FRAG, "gui_atlas");
    panoShader_.compile(PANO_VERT, PANO_FRAG, "pano");

    auto gui = mcAssetsDir / "textures" / "gui";
    for (int i = 0; i < 6; ++i) {
        panoramaTex_[i].loadFromFile(gui / "title" / "background" / ("panorama_" + std::to_string(i) + ".png"), true, false);
    }
    logoTex.loadFromFile(gui / "title" / "minecraft.png", false, false);
    {
        auto edPath = gui / "title" / "edition.png";
        ImageData cppEd = buildCppEditionImage(edPath);
        if (cppEd.valid()) {
            editionTex.loadFromImage(cppEd, false, false);
        } else {
            editionTex.loadFromFile(edPath, false, false);
        }
    }

    btnTex.loadFromFile(gui / "sprites" / "widget" / "button.png");
    btnHoverTex.loadFromFile(gui / "sprites" / "widget" / "button_highlighted.png");
    btnDisTex.loadFromFile(gui / "sprites" / "widget" / "button_disabled.png");

    auto hud = gui / "sprites" / "hud";
    hotbarTex_.loadFromFile(hud / "hotbar.png");
    hotbarSelTex_.loadFromFile(hud / "hotbar_selection.png");
    crosshairTex_.loadFromFile(hud / "crosshair.png");
    crosshairAttackBgTex_.loadFromFile(hud / "crosshair_attack_indicator_background.png");
    crosshairAttackProgTex_.loadFromFile(hud / "crosshair_attack_indicator_progress.png");
    crosshairAttackFullTex_.loadFromFile(hud / "crosshair_attack_indicator_full.png");
    heartContTex_.loadFromFile(hud / "heart" / "container.png");
    heartFullTex_.loadFromFile(hud / "heart" / "full.png");
    heartHalfTex_.loadFromFile(hud / "heart" / "half.png");
    heartContBlinkTex_.loadFromFile(hud / "heart" / "container_blinking.png");
    heartFullBlinkTex_.loadFromFile(hud / "heart" / "full_blinking.png");
    heartHalfBlinkTex_.loadFromFile(hud / "heart" / "half_blinking.png");
    foodEmptyTex_.loadFromFile(hud / "food_empty.png");
    foodFullTex_.loadFromFile(hud / "food_full.png");
    foodHalfTex_.loadFromFile(hud / "food_half.png");
    airTex_.loadFromFile(hud / "air.png");
    airEmptyTex_.loadFromFile(hud / "air_empty.png");
    xpBgTex_.loadFromFile(hud / "experience_bar_background.png");
    xpProgTex_.loadFromFile(hud / "experience_bar_progress.png");
    bossBarBgTex_.loadFromFile(gui / "sprites" / "boss_bar" / "purple_background.png");
    bossBarProgTex_.loadFromFile(gui / "sprites" / "boss_bar" / "purple_progress.png");
    armorEmptyTex_.loadFromFile(hud / "armor_empty.png");
    armorFullTex_.loadFromFile(hud / "armor_full.png");
    armorHalfTex_.loadFromFile(hud / "armor_half.png");
    offhandLeftTex_.loadFromFile(hud / "hotbar_offhand_left.png");
    vignetteTex_.loadFromFile(mcAssetsDir / "textures" / "misc" / "vignette.png", true, false);

    auto slotDir = gui / "sprites" / "container" / "slot";
    armorHintTex[0].loadFromFile(slotDir / "helmet.png");
    armorHintTex[1].loadFromFile(slotDir / "chestplate.png");
    armorHintTex[2].loadFromFile(slotDir / "leggings.png");
    armorHintTex[3].loadFromFile(slotDir / "boots.png");
    shieldHintTex.loadFromFile(slotDir / "shield.png");

    invBgTex.loadFromFile(gui / "container" / "inventory.png");
    craftBgTex.loadFromFile(gui / "container" / "crafting_table.png");
    furnaceBgTex.loadFromFile(gui / "container" / "furnace.png");
    chestBgTex.loadFromFile(gui / "container" / "generic_54.png");
    stonecutterBgTex.loadFromFile(gui / "container" / "stonecutter.png");
    smithingBgTex.loadFromFile(gui / "container" / "smithing.png");
    mapBgTex.loadFromFile(mcAssetsDir / "textures" / "map" / "map_background.png");
    advWindowTex.loadFromFile(gui / "advancements" / "window.png");
    advToastTex.loadFromFile(gui / "sprites" / "toast" / "advancement.png");
    advBgTex[0].loadFromFile(gui / "advancements" / "backgrounds" / "stone.png", false, true);
    advBgTex[1].loadFromFile(gui / "advancements" / "backgrounds" / "nether.png", false, true);
    advBgTex[2].loadFromFile(gui / "advancements" / "backgrounds" / "end.png", false, true);
    advBgTex[3].loadFromFile(gui / "advancements" / "backgrounds" / "adventure.png", false, true);
    advBgTex[4].loadFromFile(gui / "advancements" / "backgrounds" / "husbandry.png", false, true);
    burnProgTex.loadFromFile(gui / "sprites" / "container" / "furnace" / "burn_progress.png");
    litProgTex.loadFromFile(gui / "sprites" / "container" / "furnace" / "lit_progress.png");

    menuBgTex.loadFromFile(gui / "menu_background.png", false, true);
    menuListBgTex.loadFromFile(gui / "menu_list_background.png", false, true);
    headerSepTex.loadFromFile(gui / "header_separator.png", false, true);
    footerSepTex.loadFromFile(gui / "footer_separator.png", false, true);
    worldJoinTex.loadFromFile(gui / "sprites" / "world_list" / "join.png");
    worldJoinHoverTex.loadFromFile(gui / "sprites" / "world_list" / "join_highlighted.png");
    unknownWorldTex.loadFromFile(mcAssetsDir / "textures" / "misc" / "unknown_server.png");
    portalOverlayTex_.loadFromFile(mcAssetsDir / "textures" / "block" / "nether_portal.png", false, true);
    underwaterOverlayTex_.loadFromFile(mcAssetsDir / "textures" / "misc" / "underwater.png", false, true);
    pumpkinBlurTex_.loadFromFile(mcAssetsDir / "textures" / "misc" / "pumpkinblur.png", true, false);
    fireOverlayTex_.loadFromFile(mcAssetsDir / "textures" / "block" / "fire_0.png", false, false);

    const float qv[] = {
        0, 0, 0, 0,
        0, 1, 0, 1,
        1, 1, 1, 1,
        0, 0, 0, 0,
        1, 1, 1, 1,
        1, 0, 1, 0,
    };
    glGenVertexArrays(1, &quadVao_);
    glGenBuffers(1, &quadVbo_);
    glBindVertexArray(quadVao_);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(qv), qv, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));

    // Panorama 6-face skybox cube (6 faces * 6 verts * 5 floats)
    const float pv[] = {
        // 0: Front (-Z)
        -1,  1, -1, 0, 0,  -1, -1, -1, 0, 1,   1, -1, -1, 1, 1,
        -1,  1, -1, 0, 0,   1, -1, -1, 1, 1,   1,  1, -1, 1, 0,
        // 1: Right (+X)
         1,  1, -1, 0, 0,   1, -1, -1, 0, 1,   1, -1,  1, 1, 1,
         1,  1, -1, 0, 0,   1, -1,  1, 1, 1,   1,  1,  1, 1, 0,
        // 2: Back (+Z)
         1,  1,  1, 0, 0,   1, -1,  1, 0, 1,  -1, -1,  1, 1, 1,
         1,  1,  1, 0, 0,  -1, -1,  1, 1, 1,  -1,  1,  1, 1, 0,
        // 3: Left (-X)
        -1,  1,  1, 0, 0,  -1, -1,  1, 0, 1,  -1, -1, -1, 1, 1,
        -1,  1,  1, 0, 0,  -1, -1, -1, 1, 1,  -1,  1, -1, 1, 0,
        // 4: Top (+Y)
        -1,  1,  1, 0, 0,  -1,  1, -1, 0, 1,   1,  1, -1, 1, 1,
        -1,  1,  1, 0, 0,   1,  1, -1, 1, 1,   1,  1,  1, 1, 0,
        // 5: Bottom (-Y)
        -1, -1, -1, 0, 0,  -1, -1,  1, 0, 1,   1, -1,  1, 1, 1,
        -1, -1, -1, 0, 0,   1, -1,  1, 1, 1,   1, -1, -1, 1, 0,
    };
    glGenVertexArrays(1, &panoVao_);
    glGenBuffers(1, &panoVbo_);
    glBindVertexArray(panoVao_);
    glBindBuffer(GL_ARRAY_BUFFER, panoVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(pv), pv, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));

    glGenVertexArrays(1, &isoVao_);
    glGenBuffers(1, &isoVbo_);
    glBindVertexArray(isoVao_);
    glBindBuffer(GL_ARRAY_BUFFER, isoVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 10 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 10 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 10 * sizeof(float), reinterpret_cast<void*>(5 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 10 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));

    glGenVertexArrays(1, &dynTexVao_);
    glGenBuffers(1, &dynTexVbo_);
    glBindVertexArray(dynTexVao_);
    glBindBuffer(GL_ARRAY_BUFFER, dynTexVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));

    glBindVertexArray(0);
}

void GuiRenderer::destroy() {
    colorShader_.destroy();
    texShader_.destroy();
    atlasShader_.destroy();
    panoShader_.destroy();
    for (auto& t : panoramaTex_) t.destroy();
    logoTex.destroy();
    editionTex.destroy();
    btnTex.destroy();
    btnHoverTex.destroy();
    btnDisTex.destroy();
    hotbarTex_.destroy();
    hotbarSelTex_.destroy();
    crosshairTex_.destroy();
    crosshairAttackBgTex_.destroy();
    crosshairAttackProgTex_.destroy();
    crosshairAttackFullTex_.destroy();
    heartContTex_.destroy();
    heartFullTex_.destroy();
    heartHalfTex_.destroy();
    heartContBlinkTex_.destroy();
    heartFullBlinkTex_.destroy();
    heartHalfBlinkTex_.destroy();
    foodEmptyTex_.destroy();
    foodFullTex_.destroy();
    foodHalfTex_.destroy();
    airTex_.destroy();
    airEmptyTex_.destroy();
    xpBgTex_.destroy();
    xpProgTex_.destroy();
    bossBarBgTex_.destroy();
    bossBarProgTex_.destroy();
    armorEmptyTex_.destroy();
    armorFullTex_.destroy();
    armorHalfTex_.destroy();
    vignetteTex_.destroy();
    liveMapTex_.destroy();
    chestBgTex.destroy();
    mapBgTex.destroy();
    advWindowTex.destroy();
    advToastTex.destroy();
    for (auto& t : advBgTex) t.destroy();
    offhandLeftTex_.destroy();
    for (auto& t : armorHintTex) t.destroy();
    shieldHintTex.destroy();
    portalOverlayTex_.destroy();
    underwaterOverlayTex_.destroy();
    pumpkinBlurTex_.destroy();
    fireOverlayTex_.destroy();
    invBgTex.destroy();
    craftBgTex.destroy();
    furnaceBgTex.destroy();
    stonecutterBgTex.destroy();
    smithingBgTex.destroy();
    burnProgTex.destroy();
    litProgTex.destroy();
    menuBgTex.destroy();
    menuListBgTex.destroy();
    headerSepTex.destroy();
    footerSepTex.destroy();
    worldJoinTex.destroy();
    worldJoinHoverTex.destroy();
    unknownWorldTex.destroy();

    if (quadVbo_) glDeleteBuffers(1, &quadVbo_);
    if (quadVao_) glDeleteVertexArrays(1, &quadVao_);
    if (dynTexVbo_) glDeleteBuffers(1, &dynTexVbo_);
    if (dynTexVao_) glDeleteVertexArrays(1, &dynTexVao_);
    if (panoVbo_) glDeleteBuffers(1, &panoVbo_);
    if (panoVao_) glDeleteVertexArrays(1, &panoVao_);
    if (isoVbo_) glDeleteBuffers(1, &isoVbo_);
    if (isoVao_) glDeleteVertexArrays(1, &isoVao_);
    quadVao_ = quadVbo_ = dynTexVao_ = dynTexVbo_ = panoVao_ = panoVbo_ = isoVao_ = isoVbo_ = 0;
}

void GuiRenderer::renderPanorama(int winW, int winH, float timeSec) {
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    float aspect = static_cast<float>(std::max(1, winW)) / static_cast<float>(std::max(1, winH));
    glm::mat4 proj = glm::perspective(glm::radians(82.0f), aspect, 0.05f, 50.0f);
    float yaw = timeSec * 4.5f;
    float pitch = std::sin(timeSec * 0.2f) * 8.0f - 4.0f;
    glm::mat4 view = glm::rotate(glm::mat4(1.0f), glm::radians(pitch), glm::vec3(1, 0, 0)) *
                     glm::rotate(glm::mat4(1.0f), glm::radians(yaw), glm::vec3(0, 1, 0));

    panoShader_.use();
    panoShader_.setMat4("uMVP", proj * view);
    panoShader_.setInt("uTex", 0);
    glBindVertexArray(panoVao_);
    for (int i = 0; i < 6; ++i) {
        if (!panoramaTex_[i].valid()) continue;
        panoramaTex_[i].bind(0);
        glDrawArrays(GL_TRIANGLES, i * 6, 6);
    }
    glBindVertexArray(0);
}

void GuiRenderer::drawRect(float x, float y, float w, float h, const glm::vec4& color, const glm::mat4& ortho) {
    glm::mat4 mvp = ortho * glm::translate(glm::mat4(1.0f), glm::vec3(x, y, 0.0f)) *
                    glm::scale(glm::mat4(1.0f), glm::vec3(w, h, 1.0f));
    colorShader_.use();
    colorShader_.setMat4("uMVP", mvp);
    colorShader_.setVec4("uColor", color);
    glBindVertexArray(quadVao_);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

void GuiRenderer::drawTexture(const Texture2D& tex, float x, float y, float w, float h,
                              float u0, float v0, float u1, float v1,
                              const glm::vec4& tint, const glm::mat4& ortho) {
    if (!tex.valid()) return;
    float verts[] = {
        x,     y,     u0, v0,
        x,     y + h, u0, v1,
        x + w, y + h, u1, v1,
        x,     y,     u0, v0,
        x + w, y + h, u1, v1,
        x + w, y,     u1, v0,
    };
    texShader_.use();
    texShader_.setMat4("uMVP", ortho);
    texShader_.setVec4("uTint", tint);
    texShader_.setInt("uTex", 0);
    tex.bind(0);

    glBindVertexArray(dynTexVao_);
    glBindBuffer(GL_ARRAY_BUFFER, dynTexVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
}

void GuiRenderer::drawNineSlice(const Texture2D& tex, float x, float y, float w, float h,
                                const glm::vec4& tint, const glm::mat4& ortho) {
    if (!tex.valid()) {
        drawRect(x, y, w, h, glm::vec4(0.35f, 0.35f, 0.35f, 0.9f), ortho);
        return;
    }
    const auto& ns = tex.nineSlice();
    if (!ns.valid || tex.width() <= 0 || tex.height() <= 0) {
        drawTexture(tex, x, y, w, h, 0, 0, 1, 1, tint, ortho);
        return;
    }

    float bl = static_cast<float>(ns.borderLeft);
    float br = static_cast<float>(ns.borderRight);
    float bt = static_cast<float>(ns.borderTop);
    float bb = static_cast<float>(ns.borderBottom);

    float tw = static_cast<float>(tex.width());
    float th = static_cast<float>(tex.height());
    float u0 = 0.0f, u1 = bl / tw, u2 = (tw - br) / tw, u3 = 1.0f;
    float v0 = 0.0f, v1 = bt / th, v2 = (th - bb) / th, v3 = 1.0f;

    float xs[4] = {x, x + bl, x + w - br, x + w};
    float ys[4] = {y, y + bt, y + h - bb, y + h};
    float us[4] = {u0, u1, u2, u3};
    float vs[4] = {v0, v1, v2, v3};

    std::vector<float> verts;
    verts.reserve(9 * 6 * 4);
    for (int ry = 0; ry < 3; ++ry) {
        for (int rx = 0; rx < 3; ++rx) {
            float x0 = xs[rx], x1 = xs[rx + 1];
            float y0 = ys[ry], y1 = ys[ry + 1];
            float su0 = us[rx], su1 = us[rx + 1];
            float sv0 = vs[ry], sv1 = vs[ry + 1];
            float q[] = {
                x0, y0, su0, sv0,
                x0, y1, su0, sv1,
                x1, y1, su1, sv1,
                x0, y0, su0, sv0,
                x1, y1, su1, sv1,
                x1, y0, su1, sv0,
            };
            verts.insert(verts.end(), std::begin(q), std::end(q));
        }
    }

    texShader_.use();
    texShader_.setMat4("uMVP", ortho);
    texShader_.setVec4("uTint", tint);
    texShader_.setInt("uTex", 0);
    tex.bind(0);

    glBindVertexArray(dynTexVao_);
    glBindBuffer(GL_ARRAY_BUFFER, dynTexVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size() / 4));
    glBindVertexArray(0);
}

void GuiRenderer::drawTiledTexture(const Texture2D& tex, float x, float y, float w, float h,
                                   float tileW, float tileH, const glm::vec4& tint, const glm::mat4& ortho) {
    if (!tex.valid() || w <= 0.0f || h <= 0.0f) return;
    float u0 = x / std::max(1.0f, tileW);
    float v0 = y / std::max(1.0f, tileH);
    float u1 = (x + w) / std::max(1.0f, tileW);
    float v1 = (y + h) / std::max(1.0f, tileH);
    drawTexture(tex, x, y, w, h, u0, v0, u1, v1, tint, ortho);
}

bool GuiRenderer::drawButton(float x, float y, float w, float h, const std::string& label,
                             float mx, float my, bool mouseJustPressed, FontRenderer& font,
                             const glm::mat4& ortho, SoundEngine* sound, bool disabled) {
    bool hovered = !disabled && (mx >= x && mx <= x + w && my >= y && my <= y + h);
    const Texture2D& tex = disabled ? btnDisTex : (hovered ? btnHoverTex : btnTex);
    drawNineSlice(tex, x, y, w, h, glm::vec4(1.0f), ortho);

    glm::vec4 textCol = disabled ? glm::vec4(0.62f, 0.62f, 0.62f, 1.0f)
                                 : (hovered ? glm::vec4(1.0f, 1.0f, 0.63f, 1.0f) : glm::vec4(1.0f));
    float maxTextW = std::max(4.0f, w - 6.0f);
    float rawTextW = std::max(1.0f, font.measureWidth(label, 1.0f));
    float textScale = std::min(1.0f, maxTextW / rawTextW);
    float textY = y + (h - 8.0f * textScale) * 0.5f;
    font.drawCentered(label, x + w * 0.5f, textY, textScale, textCol, true, ortho);

    if (hovered && mouseJustPressed) {
        if (sound) sound->playEvent("ui.button.click", glm::vec3(0.0f), false, 0.7f, 1.0f);
        return true;
    }
    return false;
}

void GuiRenderer::drawInputFrame(float x, float y, float w, float h, const glm::vec4& bg,
                                 const glm::vec4& border, const glm::mat4& ortho) {
    drawRect(x, y, w, h, bg, ortho);
    drawRect(x, y, w, 1.0f, border, ortho);
    drawRect(x, y + h - 1.0f, w, 1.0f, border, ortho);
    float innerH = std::max(0.0f, h - 2.0f);
    if (innerH > 0.0f) {
        drawRect(x, y + 1.0f, 1.0f, innerH, border, ortho);
        drawRect(x + w - 1.0f, y + 1.0f, 1.0f, innerH, border, ortho);
    }
}

bool GuiRenderer::drawSlider(float x, float y, float w, float h, const std::string& label,
                             float& normVal, float mx, float my, bool mouseDown,
                             FontRenderer& font, const glm::mat4& ortho) {
    normVal = std::clamp(normVal, 0.0f, 1.0f);
    bool hovered = (mx >= x && mx <= x + w && my >= y && my <= y + h);
    bool changed = false;
    if (hovered && mouseDown) {
        float newVal = std::clamp((mx - x - 4.0f) / std::max(1.0f, w - 8.0f), 0.0f, 1.0f);
        if (std::abs(newVal - normVal) > 0.001f) {
            normVal = newVal;
            changed = true;
        }
    }

    drawNineSlice(btnDisTex, x, y, w, h, glm::vec4(1.0f), ortho);
    float knobW = 8.0f;
    float knobX = x + normVal * (w - knobW);
    drawNineSlice(hovered ? btnHoverTex : btnTex, knobX, y, knobW, h, glm::vec4(1.0f), ortho);
    font.drawCentered(label, x + w * 0.5f, y + (h - 8.0f) * 0.5f, 1.0f,
                      hovered ? glm::vec4(1.0f, 1.0f, 0.65f, 1.0f) : glm::vec4(1.0f), true, ortho);
    return changed;
}

void GuiRenderer::drawItemIcon(const ItemStack& stack, float x, float y, float size,
                               const TextureAtlas& atlas, const BlockRegistry& blocks,
                               const BiomeRegistry& biomes, FontRenderer& font, const glm::mat4& ortho, bool showCount) {
    if (stack.empty()) return;
    const ItemDef* idef = blocks.findItem(stack.itemId);
    if (!idef) return;

    std::vector<float> v;
    bool use3DModel = (idef->placesBlock != Blocks::Air && !blocks.get(idef->placesBlock).useFlatItemIcon);

    std::vector<BakedQuad> multipartQuads;
    const std::vector<BakedQuad>* modelQuads = nullptr;
    const BlockDef* bdefPtr = nullptr;

    if (use3DModel) {
        bdefPtr = &blocks.get(idef->placesBlock);
        if (!bdefPtr->getModel(0).quads.empty()) {
            modelQuads = &bdefPtr->getModel(0).quads;
        } else if (blocks.hasMultipart(idef->placesBlock)) {
            const auto& mp = blocks.getMultipart(idef->placesBlock);
            for (const auto& cl : mp.clauses) {
                if (cl.matches(0, 0, 1, 1, 1)) {
                    multipartQuads.insert(multipartQuads.end(), cl.model.quads.begin(), cl.model.quads.end());
                }
            }
            if (!multipartQuads.empty()) modelQuads = &multipartQuads;
        }
        if (!modelQuads || modelQuads->empty()) {
            use3DModel = false;
        }
    }

    auto pushVert = [&](float px, float py, float pz, float u, float vv, int layer, const glm::vec3& col, float a = 1.0f) {
        v.push_back(px);
        v.push_back(py);
        v.push_back(pz);
        v.push_back(u);
        v.push_back(vv);
        v.push_back(static_cast<float>(layer));
        v.push_back(col.r);
        v.push_back(col.g);
        v.push_back(col.b);
        v.push_back(a);
    };

    if (use3DModel && bdefPtr && modelQuads) {
        iconZBase_ += 40.0f;
        if (iconZBase_ > 18000.0f) {
            glClear(GL_DEPTH_BUFFER_BIT);
            iconZBase_ = 40.0f;
        }
        float zCenter = iconZBase_;

        glm::vec3 biomeTint(1.0f);
        const auto& plains = biomes.get(BiomeID::Plains);
        if (bdefPtr->tint == TintType::Grass) biomeTint = plains.grassColor;
        else if (bdefPtr->tint == TintType::Foliage) biomeTint = plains.foliageColor;
        else if (bdefPtr->tint == TintType::Spruce) biomeTint = {0.38f, 0.60f, 0.38f};
        else if (bdefPtr->tint == TintType::Birch) biomeTint = {0.50f, 0.68f, 0.33f};
        else if (bdefPtr->tint == TintType::Water) biomeTint = plains.waterColor;

        const DisplayTransform& disp = bdefPtr->guiDisplay;
        glm::mat4 rm(1.0f);
        rm = glm::rotate(rm, glm::radians(disp.rotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
        rm = glm::rotate(rm, glm::radians(disp.rotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
        rm = glm::rotate(rm, glm::radians(disp.rotation.z), glm::vec3(0.0f, 0.0f, 1.0f));
        glm::mat3 rm3(rm);
        glm::vec3 trans = disp.translation / 16.0f;
        float cx = x + size * 0.5f;
        float cy = y + size * 0.5f;

        v.reserve(modelQuads->size() * 6 * 10);
        for (const BakedQuad& q : *modelQuads) {
            glm::vec3 rn = glm::normalize(rm3 * q.normal);
            if (rn.z < -0.15f && bdefPtr->opaque && bdefPtr->getModel(0).isFullCube) continue;

            float shade = 1.0f;
            if (q.shade) {
                shade = std::clamp(0.55f + 0.35f * std::max(0.0f, rn.y) + 0.25f * std::max(0.0f, rn.z) - 0.12f * rn.x, 0.48f, 1.0f);
                if (std::abs(rn.y) > 0.7f) shade = (rn.y > 0.0f) ? 1.0f : 0.50f;
            }
            glm::vec3 tint = (q.tintIndex >= 0 && bdefPtr->tint != TintType::None) ? biomeTint : glm::vec3(1.0f);
            glm::vec3 col = tint * shade;

            std::array<glm::vec3, 4> sp{};
            for (int k = 0; k < 4; ++k) {
                glm::vec3 lp = (q.pos[k] - glm::vec3(0.5f)) * disp.scale;
                glm::vec3 tp = rm3 * lp + trans;
                sp[k] = glm::vec3(cx + tp.x * size, cy - tp.y * size, zCenter + tp.z * 16.0f);
            }

            static constexpr int kIdx[6] = {0, 1, 2, 0, 2, 3};
            for (int ii : kIdx) {
                pushVert(sp[ii].x, sp[ii].y, sp[ii].z, q.uv[ii].x, q.uv[ii].y, q.textureLayer, col);
            }
        }
    } else {
        glm::vec3 tint(1.0f);
        if (idef->placesBlock != Blocks::Air) {
            const auto& pb = blocks.get(idef->placesBlock);
            const auto& pl = biomes.get(BiomeID::Plains);
            tint = resolveBlockTint(pb.tint, pl.grassColor, pl.foliageColor, pl.waterColor);
        }
        pushVert(x, y, 0.0f, 0, 0, idef->texLayer, tint);
        pushVert(x, y + size, 0.0f, 0, 1, idef->texLayer, tint);
        pushVert(x + size, y + size, 0.0f, 1, 1, idef->texLayer, tint);
        pushVert(x, y, 0.0f, 0, 0, idef->texLayer, tint);
        pushVert(x + size, y + size, 0.0f, 1, 1, idef->texLayer, tint);
        pushVert(x + size, y, 0.0f, 1, 0, idef->texLayer, tint);
    }

    atlas.bind(0);
    atlasShader_.use();
    atlasShader_.setMat4("uOrtho", ortho);
    atlasShader_.setInt("uAtlas", 0);
    atlasShader_.setInt("uAtlas2", 1);
    atlasShader_.setInt("uAtlasSplit", atlas.splitLayer());

    if (use3DModel) {
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
    }

    glBindVertexArray(isoVao_);
    glBindBuffer(GL_ARRAY_BUFFER, isoVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(v.size() / 10));
    glBindVertexArray(0);

    if (use3DModel) {
        glDisable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
    }

    if (showCount && stack.count > 1) {
        std::string cnt = std::to_string(stack.count);
        float cw = font.measureWidth(cnt, 1.0f);
        font.drawText(cnt, x + size - cw + 1.0f, y + size - 7.0f, 1.0f, glm::vec4(1.0f), true, ortho);
    }
}

void GuiRenderer::drawHUD(int guiW, int guiH, float guiScale, const Player& player, const World& world,
                          const BlockRegistry& blocks, const BiomeRegistry& biomes, const TextureAtlas& atlas,
                          FontRenderer& font, SoundEngine& sound, const LanguageManager& lang,
                          const std::vector<ChatLine>& chatLines, bool showF3, int fps, const RaycastHit& hit,
                          const glm::mat4& ortho, float bossRatio, bool targetMobInReach, bool chatOpen) {
    (void)guiScale;
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Pumpkin blur / Light Vignette / Water / Lava / Fire / Nether Portal / Hurt screen overlay
    if (player.mode == GameMode::Survival && vignetteTex_.valid()) {
        glm::vec3 eyePos = player.eyePosition();
        int ex = static_cast<int>(std::floor(eyePos.x));
        int ey = static_cast<int>(std::floor(eyePos.y));
        int ez = static_cast<int>(std::floor(eyePos.z));
        float eyeBright = std::max(
            (world.getSkyLight(ex, ey, ez) / 15.0f) * world.getDaylightFactor(),
            world.getBlockLight(ex, ey, ez) / 15.0f);
        float vigStr = std::clamp(0.14f + (1.0f - eyeBright) * 0.56f, 0.10f, 0.72f);
        glBlendFunc(GL_ZERO, GL_ONE_MINUS_SRC_COLOR);
        drawTexture(vignetteTex_, 0, 0, static_cast<float>(guiW), static_cast<float>(guiH),
                    0.0f, 0.0f, 1.0f, 1.0f, glm::vec4(vigStr, vigStr, vigStr, 1.0f), ortho);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    }
    if (player.inventory.armorSlots[0].itemId == "carved_pumpkin" && pumpkinBlurTex_.valid()) {
        drawTexture(pumpkinBlurTex_, 0, 0, static_cast<float>(guiW), static_cast<float>(guiH),
                    0.0f, 0.0f, 1.0f, 1.0f, glm::vec4(1.0f, 1.0f, 1.0f, 0.96f), ortho);
    }
    if (player.portalProgress > 0.01f) {
        float a = std::clamp(player.portalProgress, 0.0f, 1.0f) * 0.72f;
        if (portalOverlayTex_.valid()) {
            drawTexture(portalOverlayTex_, 0, 0, static_cast<float>(guiW), static_cast<float>(guiH),
                        0.0f, 0.0f, 1.0f, 1.0f, glm::vec4(0.95f, 0.55f, 1.0f, a), ortho);
        }
        drawRect(0, 0, static_cast<float>(guiW), static_cast<float>(guiH),
                 glm::vec4(0.45f, 0.05f, 0.72f, a * 0.55f), ortho);
    }
    if (player.eyesInWater) {
        if (underwaterOverlayTex_.valid()) {
            drawTiledTexture(underwaterOverlayTex_, 0, 0, static_cast<float>(guiW), static_cast<float>(guiH),
                             256.0f, 256.0f, glm::vec4(0.55f, 0.78f, 1.0f, 0.35f), ortho);
        }
        drawRect(0, 0, static_cast<float>(guiW), static_cast<float>(guiH), glm::vec4(0.08f, 0.25f, 0.65f, 0.25f), ortho);
    } else if (player.eyesInLava) {
        drawRect(0, 0, static_cast<float>(guiW), static_cast<float>(guiH), glm::vec4(0.85f, 0.22f, 0.04f, 0.55f), ortho);
    }
    if (player.fireSeconds > 0.0f && fireOverlayTex_.valid()) {
        int frames = std::max(1, fireOverlayTex_.height() / std::max(1, fireOverlayTex_.width()));
        int frame = static_cast<int>(world.totalTicks() % static_cast<uint64_t>(frames));
        float v0 = static_cast<float>(frame) / static_cast<float>(frames);
        float v1 = static_cast<float>(frame + 1) / static_cast<float>(frames);
        float flameH = static_cast<float>(guiH) * 0.38f;
        float flameW = static_cast<float>(guiW) * 0.52f;
        drawTexture(fireOverlayTex_, -10.0f, static_cast<float>(guiH) - flameH, flameW, flameH + 8.0f,
                    0.0f, v0, 1.0f, v1, glm::vec4(1.0f, 1.0f, 1.0f, 0.85f), ortho);
        drawTexture(fireOverlayTex_, static_cast<float>(guiW) - flameW + 10.0f, static_cast<float>(guiH) - flameH,
                    flameW, flameH + 8.0f, 1.0f, v0, 0.0f, v1, glm::vec4(1.0f, 1.0f, 1.0f, 0.85f), ortho);
    }
    if (player.hurtTimer > 0.0f) {
        drawRect(0, 0, static_cast<float>(guiW), static_cast<float>(guiH),
                 glm::vec4(0.85f, 0.05f, 0.05f, player.hurtTimer * 0.8f), ortho);
    }

    // 1. Crosshair + Mojang 1.9+ Attack Cooldown Indicator
    glBlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ONE_MINUS_SRC_COLOR);
    drawTexture(crosshairTex_, std::floor(guiW * 0.5f - 7.5f), std::floor(guiH * 0.5f - 7.5f), 15.0f, 15.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
    float cd = player.attackCooldown();
    float atkX = std::floor(guiW * 0.5f) - 8.0f;
    float atkY = std::floor(guiH * 0.5f) + 9.0f;
    if (cd < 0.999f) {
        if (crosshairAttackBgTex_.valid()) {
            drawTexture(crosshairAttackBgTex_, atkX, atkY, 16.0f, 4.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
        }
        float fillPx = std::clamp(std::floor(cd * 17.0f), 0.0f, 16.0f);
        if (fillPx > 0.0f && crosshairAttackProgTex_.valid()) {
            drawTexture(crosshairAttackProgTex_, atkX, atkY, fillPx, 4.0f, 0, 0, fillPx / 16.0f, 1, glm::vec4(1.0f), ortho);
        }
    } else if (targetMobInReach && crosshairAttackFullTex_.valid()) {
        drawTexture(crosshairAttackFullTex_, atkX, atkY, 16.0f, 16.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
    }
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // 2. Hotbar
    float hbW = 182.0f;
    float hbH = 22.0f;
    float hbX = std::floor((guiW - hbW) * 0.5f);
    float hbY = static_cast<float>(guiH) - hbH;
    drawTexture(hotbarTex_, hbX, hbY, hbW, hbH, 0, 0, 1, 1, glm::vec4(1.0f), ortho);

    float selX = hbX - 1.0f + static_cast<float>(player.inventory.selectedHotbar) * 20.0f;
    drawTexture(hotbarSelTex_, selX, hbY - 1.0f, 24.0f, 23.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);

    for (int i = 0; i < 9; ++i) {
        drawItemIcon(player.inventory.slots[i], hbX + 3.0f + i * 20.0f, hbY + 3.0f, 16.0f, atlas, blocks, biomes, font, ortho);
    }

    if (!player.inventory.offhand.empty()) {
        drawTexture(offhandLeftTex_, hbX - 29.0f, hbY - 1.0f, 29.0f, 24.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
        drawItemIcon(player.inventory.offhand, hbX - 26.0f, hbY + 3.0f, 16.0f, atlas, blocks, biomes, font, ortho);
    }

    // 3. Survival Vitals (Hearts, Armor, Hunger, Air, XP)
    if (player.mode == GameMode::Survival) {
        float xpY = hbY - 7.0f;
        drawTexture(xpBgTex_, hbX, xpY, 182.0f, 5.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
        if (player.xpProgress > 0.01f) {
            drawTexture(xpProgTex_, hbX, xpY, 182.0f * player.xpProgress, 5.0f, 0, 0, player.xpProgress, 1, glm::vec4(1.0f), ortho);
        }

        float rowY = hbY - 17.0f;
        int hp = static_cast<int>(std::ceil(player.health));
        bool blinkHearts = (player.blinkHeartsTimer > 0.0f) && ((static_cast<int>(player.blinkHeartsTimer * 14.0f) % 2) == 0);
        const Texture2D& hcTex = (blinkHearts && heartContBlinkTex_.valid()) ? heartContBlinkTex_ : heartContTex_;
        const Texture2D& hfTex = (blinkHearts && heartFullBlinkTex_.valid()) ? heartFullBlinkTex_ : heartFullTex_;
        const Texture2D& hhTex = (blinkHearts && heartHalfBlinkTex_.valid()) ? heartHalfBlinkTex_ : heartHalfTex_;
        for (int i = 0; i < 10; ++i) {
            float hx = hbX + i * 8.0f;
            float hy = rowY;
            if (hp <= 4) {
                uint64_t hHash = (world.totalTicks() * 13 + static_cast<uint64_t>(i) * 7) % 3;
                if (hHash == 0) hy -= 1.0f;
                else if (hHash == 1) hy += 1.0f;
            }
            drawTexture(hcTex, hx, hy, 9.0f, 9.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
            if (hp >= (i + 1) * 2) {
                drawTexture(hfTex, hx, hy, 9.0f, 9.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
            } else if (hp == i * 2 + 1) {
                drawTexture(hhTex, hx, hy, 9.0f, 9.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
            }
        }

        if (player.xpLevel > 0) {
            std::string lvlStr = std::to_string(player.xpLevel);
            float lx = hbX + 91.0f;
            float ly = hbY - 14.0f;
            const glm::vec4 black(0.0f, 0.0f, 0.0f, 1.0f);
            font.drawCentered(lvlStr, lx - 1.0f, ly, 1.0f, black, false, ortho);
            font.drawCentered(lvlStr, lx + 1.0f, ly, 1.0f, black, false, ortho);
            font.drawCentered(lvlStr, lx, ly - 1.0f, 1.0f, black, false, ortho);
            font.drawCentered(lvlStr, lx, ly + 1.0f, 1.0f, black, false, ortho);
            font.drawCentered(lvlStr, lx, ly, 1.0f, glm::vec4(0.50f, 1.0f, 0.125f, 1.0f), false, ortho);
        }

        if (player.armorPoints > 0) {
            float armY = rowY - 10.0f;
            int ap = std::min(20, player.armorPoints);
            for (int i = 0; i < 10; ++i) {
                float ax = hbX + i * 8.0f;
                const Texture2D& atex = (ap >= (i + 1) * 2) ? armorFullTex_
                                     : ((ap == i * 2 + 1) ? armorHalfTex_ : armorEmptyTex_);
                drawTexture(atex, ax, armY, 9.0f, 9.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
            }
        }

        int hun = static_cast<int>(std::ceil(player.hunger));
        for (int i = 0; i < 10; ++i) {
            float fx = hbX + 182.0f - 9.0f - i * 8.0f;
            drawTexture(foodEmptyTex_, fx, rowY, 9.0f, 9.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
            if (hun >= (i + 1) * 2) {
                drawTexture(foodFullTex_, fx, rowY, 9.0f, 9.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
            } else if (hun == i * 2 + 1) {
                drawTexture(foodHalfTex_, fx, rowY, 9.0f, 9.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
            }
        }

        if (player.eyesInWater || player.airBubbles < 20.0f) {
            float airY = rowY - 10.0f;
            int bubbles = static_cast<int>(std::ceil(player.airBubbles * 0.5f));
            for (int i = 0; i < 10; ++i) {
                float ax = hbX + 182.0f - 9.0f - i * 8.0f;
                drawTexture(i < bubbles ? airTex_ : airEmptyTex_, ax, airY, 9.0f, 9.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
            }
        }
    }

    // 4. Held item name & ActionBar popup above hotbar
    float topOff = (player.mode == GameMode::Survival) ? (player.armorPoints > 0 ? 44.0f : 34.0f) : 18.0f;
    const auto& held = player.inventory.heldStack();
    if (!held.empty() && player.hotbarFadeTimer > 0.01f) {
        const ItemDef* idef = blocks.findItem(held.itemId);
        if (idef) {
            float fadeA = std::clamp(player.hotbarFadeTimer / 0.65f, 0.0f, 1.0f);
            std::string itemName = lang.translate(idef->langKey, held.itemId);
            font.drawCentered(itemName, guiW * 0.5f, hbY - topOff,
                              1.0f, glm::vec4(1.0f, 1.0f, 1.0f, fadeA), true, ortho);
        }
    }
    if (player.actionBarTimer > 0.01f && !player.actionBarMsg.empty()) {
        float actA = std::clamp(player.actionBarTimer / 0.55f, 0.0f, 1.0f);
        font.drawCentered(player.actionBarMsg, guiW * 0.5f, hbY - topOff - 14.0f,
                          1.0f, glm::vec4(1.0f, 1.0f, 1.0f, actA), true, ortho);
    }

    // 5. "Now Playing" Music Toast
    float toastA = sound.nowPlayingToastAlpha();
    std::string nowPlaying = sound.currentMusicTitle();
    if (toastA > 0.01f && !nowPlaying.empty()) {
        std::string msg = "\xE2\x99\xAA " + nowPlaying; // ♪ Note
        float tw = font.measureWidth(msg, 1.0f) + 18.0f;
        float tx = guiW - tw - 8.0f;
        float ty = 8.0f;
        drawRect(tx, ty, tw, 20.0f, glm::vec4(0.08f, 0.08f, 0.12f, 0.78f * toastA), ortho);
        drawRect(tx, ty, tw, 1.0f, glm::vec4(0.35f, 0.85f, 0.45f, 0.85f * toastA), ortho);
        font.drawText(msg, tx + 9.0f, ty + 6.0f, 1.0f, glm::vec4(0.65f, 1.0f, 0.65f, toastA), true, ortho);
    }

    // 5.5 Boss Health Bar (Ender Dragon - official Mojang sprites)
    if (bossRatio >= 0.0f) {
        float ratio = std::clamp(bossRatio, 0.0f, 1.0f);
        float bw = 182.0f;
        float bx = std::floor((guiW - bw) * 0.5f);
        float by = 14.0f;
        font.drawCentered("Ender Dragon", guiW * 0.5f, 3.0f, 1.0f, glm::vec4(1.0f, 1.0f, 1.0f, 1.0f), true, ortho);
        if (bossBarBgTex_.valid() && bossBarProgTex_.valid()) {
            drawTexture(bossBarBgTex_, bx, by, bw, 5.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
            if (ratio > 0.002f) {
                drawTexture(bossBarProgTex_, bx, by, bw * ratio, 5.0f, 0, 0, ratio, 1, glm::vec4(1.0f), ortho);
            }
        } else {
            drawRect(bx - 1.0f, by - 1.0f, bw + 2.0f, 7.0f, glm::vec4(0.05f, 0.02f, 0.08f, 0.85f), ortho);
            drawRect(bx, by, bw, 5.0f, glm::vec4(0.22f, 0.08f, 0.28f, 0.90f), ortho);
            if (ratio > 0.001f) {
                drawRect(bx, by, bw * ratio, 5.0f, glm::vec4(0.84f, 0.16f, 0.88f, 1.0f), ortho);
            }
        }
    }

    // 6. Recent Chat lines
    // 5.8 Live Filled Map HUD minimap when holding filled_map in mainhand or offhand
    if (player.inventory.heldStack().itemId == "filled_map" || player.inventory.offhand.itemId == "filled_map") {
        int px = static_cast<int>(std::floor(player.pos.x));
        int pz = static_cast<int>(std::floor(player.pos.z));
        // 128-block Mojang map grid region (2 blocks per pixel -> 64x64 pixels)
        auto fdiv128 = [](int a) { int q = a / 128; if (a < 0 && (a % 128) != 0) --q; return q; };
        int regX = fdiv128(px + 64) * 128;
        int regZ = fdiv128(pz + 64) * 128;
        int curDim = static_cast<int>(world.dimension());
        if (!liveMapTex_.valid() || lastMapX_ != regX || lastMapZ_ != regZ ||
            lastMapDim_ != curDim || lastMapSeed_ != world.seed() ||
            std::abs(px - lastMapX_) > 120 || std::abs(pz - lastMapZ_) > 120) {
            lastMapX_ = regX;
            lastMapZ_ = regZ;
            lastMapDim_ = curDim;
            lastMapSeed_ = world.seed();

            ImageData mapImg;
            mapImg.width = 64;
            mapImg.height = 64;
            mapImg.pixels.resize(64 * 64 * 4, 255);
            for (int mz = 0; mz < 64; ++mz) {
                int wz = regZ - 64 + mz * 2;
                int prevH = 64;
                for (int mx = 0; mx < 64; ++mx) {
                    int wx = regX - 64 + mx * 2;
                    int sy = world.getTopSolidY(wx, wz);
                    BlockID topB = world.getBlock(wx, std::max(1, sy), wz);
                    BlockID abv = world.getBlock(wx, std::min(CHUNK_H - 1, sy + 1), wz);
                    BiomeID bId = world.getBiome(wx, wz);
                    glm::vec3 c = biomes.get(bId).grassColor * 0.92f;
                    if (curDim == 1) {
                        c = glm::vec3(0.58f, 0.24f, 0.20f);
                    } else if (curDim == 2) {
                        c = (sy > 10) ? glm::vec3(0.84f, 0.82f, 0.62f) : glm::vec3(0.10f, 0.08f, 0.14f);
                    } else if (abv == Blocks::Water || topB == Blocks::Water) {
                        c = biomes.get(bId).waterColor * 0.90f;
                    } else if (topB == Blocks::Sand || topB == Blocks::RedSand || topB == Blocks::Sandstone) {
                        c = glm::vec3(0.88f, 0.82f, 0.56f);
                    } else if (topB == Blocks::SnowBlock || topB == Blocks::SnowLayer || topB == Blocks::Ice) {
                        c = glm::vec3(0.92f, 0.95f, 0.98f);
                    } else if (topB == Blocks::Stone || topB == Blocks::Cobblestone || topB == Blocks::Deepslate) {
                        c = glm::vec3(0.55f, 0.56f, 0.58f);
                    }
                    int dh = sy - prevH;
                    prevH = sy;
                    float shade = (dh > 0) ? 1.10f : (dh < 0 ? 0.86f : 1.0f);
                    size_t idx = static_cast<size_t>((mz * 64 + mx) * 4);
                    mapImg.pixels[idx + 0] = static_cast<uint8_t>(std::clamp(c.r * shade * 255.0f, 0.0f, 255.0f));
                    mapImg.pixels[idx + 1] = static_cast<uint8_t>(std::clamp(c.g * shade * 255.0f, 0.0f, 255.0f));
                    mapImg.pixels[idx + 2] = static_cast<uint8_t>(std::clamp(c.b * shade * 255.0f, 0.0f, 255.0f));
                    mapImg.pixels[idx + 3] = 255;
                }
            }
            liveMapTex_.loadFromImage(mapImg, false, false);
        }

        float mSize = 76.0f;
        float mxPos = static_cast<float>(guiW) - mSize - 8.0f;
        float myPos = static_cast<float>(guiH) - mSize - 28.0f;
        if (mapBgTex.valid()) {
            drawTexture(mapBgTex, mxPos, myPos, mSize, mSize, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
        } else {
            drawRect(mxPos, myPos, mSize, mSize, glm::vec4(0.84f, 0.78f, 0.62f, 0.95f), ortho);
        }
        if (liveMapTex_.valid()) {
            drawTexture(liveMapTex_, mxPos + 5.0f, myPos + 5.0f, mSize - 10.0f, mSize - 10.0f, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
        }
        float normX = std::clamp((player.pos.x - static_cast<float>(lastMapX_ - 64)) / 128.0f, 0.0f, 1.0f);
        float normZ = std::clamp((player.pos.z - static_cast<float>(lastMapZ_ - 64)) / 128.0f, 0.0f, 1.0f);
        float curX = mxPos + 5.0f + normX * (mSize - 10.0f);
        float curZ = myPos + 5.0f + normZ * (mSize - 10.0f);
        drawRect(curX - 2.0f, curZ - 2.0f, 4.0f, 4.0f, glm::vec4(0.95f, 0.12f, 0.12f, 1.0f), ortho);
        float yr = glm::radians(player.yaw);
        drawRect(curX + std::cos(yr) * 3.0f - 1.0f, curZ + std::sin(yr) * 3.0f - 1.0f, 2.0f, 2.0f,
                 glm::vec4(1.0f, 1.0f, 1.0f, 1.0f), ortho);
    }

    // 6. Recent Chat lines (word-wrapped cleanly inside chat box so long text never overflows)
    auto wrapChatLine = [&](const std::string& raw, float maxTextW) -> std::vector<std::string> {
        std::vector<std::string> out;
        if (raw.empty()) return out;
        std::string cur;
        std::string word;
        std::string activeFmt;
        size_t i = 0;

        auto flushCur = [&]() {
            if (!cur.empty()) {
                out.push_back(cur);
                cur = activeFmt;
            }
        };

        auto pushToken = [&](const std::string& tok) {
            if (tok.empty()) return;
            std::string candidate = cur + tok;
            if (!cur.empty() && font.measureWidth(candidate, 1.0f) > maxTextW) {
                flushCur();
                // Strip leading space on a wrapped line
                size_t start = (!tok.empty() && tok[0] == ' ') ? 1 : 0;
                std::string trimmed = cur + tok.substr(start);
                if (font.measureWidth(trimmed, 1.0f) <= maxTextW) {
                    cur = trimmed;
                    return;
                }
            }
            if (font.measureWidth(cur + tok, 1.0f) <= maxTextW) {
                cur += tok;
                return;
            }
            // Split single overly long token by UTF-8 characters
            size_t p = 0;
            while (p < tok.size()) {
                if (static_cast<unsigned char>(tok[p]) == 0xC2 && p + 2 < tok.size() &&
                    static_cast<unsigned char>(tok[p + 1]) == 0xA7) {
                    cur += tok.substr(p, 3);
                    activeFmt = tok.substr(p, 3);
                    p += 3;
                    continue;
                }
                size_t adv = 1;
                unsigned char c = static_cast<unsigned char>(tok[p]);
                if ((c & 0xE0) == 0xC0) adv = 2;
                else if ((c & 0xF0) == 0xE0) adv = 3;
                else if ((c & 0xF8) == 0xF0) adv = 4;
                adv = std::min(adv, tok.size() - p);
                std::string ch = tok.substr(p, adv);
                if (!cur.empty() && font.measureWidth(cur + ch, 1.0f) > maxTextW) {
                    flushCur();
                }
                cur += ch;
                p += adv;
            }
        };

        while (i < raw.size()) {
            if (static_cast<unsigned char>(raw[i]) == 0xC2 && i + 2 < raw.size() &&
                static_cast<unsigned char>(raw[i + 1]) == 0xA7) {
                activeFmt = raw.substr(i, 3);
                word += activeFmt;
                i += 3;
                continue;
            }
            if (raw[i] == ' ') {
                pushToken(word);
                word.clear();
                pushToken(" ");
                ++i;
            } else {
                size_t adv = 1;
                unsigned char c = static_cast<unsigned char>(raw[i]);
                if ((c & 0xE0) == 0xC0) adv = 2;
                else if ((c & 0xF0) == 0xE0) adv = 3;
                else if ((c & 0xF8) == 0xF0) adv = 4;
                adv = std::min(adv, raw.size() - i);
                word += raw.substr(i, adv);
                i += adv;
            }
        }
        pushToken(word);
        if (!cur.empty() && cur != activeFmt) out.push_back(cur);
        if (out.empty()) out.push_back(raw);
        return out;
    };

    float maxChatBoxW = std::clamp(static_cast<float>(guiW) * 0.58f, 160.0f, 320.0f);
    float maxTextW = maxChatBoxW - 8.0f;
    float chatY = static_cast<float>(guiH) - 62.0f;
    int renderedRows = 0;
    const int maxRows = chatOpen ? 16 : 9;
    for (int i = static_cast<int>(chatLines.size()) - 1; i >= 0 && renderedRows < maxRows; --i) {
        if (!chatOpen && chatLines[i].age > 9.0f) continue;
        float alpha = chatOpen ? 1.0f : std::clamp(1.0f - (chatLines[i].age - 7.5f) / 1.5f, 0.0f, 1.0f);
        auto wrapped = wrapChatLine(chatLines[i].text, maxTextW);
        for (int wi = static_cast<int>(wrapped.size()) - 1; wi >= 0 && renderedRows < maxRows; --wi) {
            const std::string& wline = wrapped[static_cast<size_t>(wi)];
            float cw = std::min(maxChatBoxW, font.measureWidth(wline, 1.0f) + 8.0f);
            drawRect(6.0f, chatY - 1.0f, cw, 11.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.45f * alpha), ortho);
            font.drawText(wline, 9.0f, chatY, 1.0f, glm::vec4(1.0f, 1.0f, 1.0f, alpha), true, ortho);
            chatY -= 11.0f;
            ++renderedRows;
        }
    }

    // 7. F3 Debug Screen
    if (showF3) {
        int bx = static_cast<int>(std::floor(player.pos.x));
        int by = static_cast<int>(std::floor(player.pos.y));
        int bz = static_cast<int>(std::floor(player.pos.z));
        const auto& biomeInfo = biomes.get(world.getBiome(bx, bz));
        char buf[256];
        std::vector<std::string> lines;
        lines.push_back("MinecraftXtra C++ (26.4-snapshot-7 Assets) | FPS: " + std::to_string(fps));
        std::snprintf(buf, sizeof(buf), "XYZ: %.2f / %.2f / %.2f  (Chunk: %d, %d)",
                      player.pos.x, player.pos.y, player.pos.z, bx >> 4, bz >> 4);
        lines.push_back(buf);
        std::snprintf(buf, sizeof(buf), "Yaw: %.1f  Pitch: %.1f  Biome: %s  Dim: %s  Seed: %llu",
                      player.yaw, player.pitch, biomeInfo.name.c_str(), dimensionName(world.dimension()),
                      static_cast<unsigned long long>(world.seed()));
        lines.push_back(buf);
        std::snprintf(buf, sizeof(buf), "Light: Sky %d / Block %d  Time: %lld/24000  Chunks: %zu",
                      world.getSkyLight(bx, by, bz), world.getBlockLight(bx, by, bz),
                      static_cast<long long>(world.worldTime()), world.loadedChunkCount());
        lines.push_back(buf);
        if (hit.hit) {
            lines.push_back("Target: minecraft:" + blocks.get(hit.blockId).name + " [" +
                            std::to_string(hit.blockPos.x) + ", " + std::to_string(hit.blockPos.y) + ", " +
                            std::to_string(hit.blockPos.z) + "]");
        }
        if (!nowPlaying.empty()) {
            lines.push_back("Music: " + nowPlaying + " (" + sound.currentMusicPath() + ")");
        }

        float ly = 6.0f;
        for (const auto& l : lines) {
            float lw = font.measureWidth(l, 1.0f) + 6.0f;
            drawRect(4.0f, ly - 1.0f, lw, 10.0f, glm::vec4(0.18f, 0.18f, 0.18f, 0.55f), ortho);
            font.drawText(l, 7.0f, ly, 1.0f, glm::vec4(0.92f, 0.92f, 0.92f, 1.0f), true, ortho);
            ly += 11.0f;
        }
    }
}

void GuiRenderer::drawAdvancementToast(
    int guiW, const std::string& header, const std::string& title,
    const std::string& iconItem, const std::string& frame,
    float timer, float duration,
    const TextureAtlas& atlas, const BlockRegistry& blocks,
    const BiomeRegistry& biomes, FontRenderer& font, const glm::mat4& ortho) {
    float slide = 1.0f;
    if (timer < 0.35f) slide = timer / 0.35f;
    else if (timer > duration - 0.35f) slide = std::max(0.0f, (duration - timer) / 0.35f);
    float ease = 1.0f - (1.0f - slide) * (1.0f - slide);

    float tw = 160.0f, th = 32.0f;
    float tx = static_cast<float>(guiW) - tw * ease;
    float ty = 6.0f;

    if (advToastTex.valid()) {
        drawTexture(advToastTex, tx, ty, tw, th, 0, 0, 1, 1, glm::vec4(1.0f), ortho);
    } else {
        drawRect(tx, ty, tw, th, glm::vec4(0.14f, 0.14f, 0.16f, 0.94f), ortho);
    }

    if (!iconItem.empty()) {
        drawItemIcon({iconItem, 1}, tx + 8.0f, ty + 8.0f, 16.0f, atlas, blocks, biomes, font, ortho, false);
    }

    glm::vec4 hCol = (frame == "challenge") ? glm::vec4(0.76f, 0.38f, 1.0f, 1.0f)
                   : (frame == "goal" ? glm::vec4(0.42f, 1.0f, 0.55f, 1.0f)
                                      : glm::vec4(1.0f, 1.0f, 0.0f, 1.0f));
    font.drawText(header, tx + 30.0f, ty + 6.0f, 1.0f, hCol, true, ortho);

    std::string clippedTitle = title;
    while (clippedTitle.size() > 3 && font.measureWidth(clippedTitle, 1.0f) > 122.0f) {
        clippedTitle.pop_back();
    }
    font.drawText(clippedTitle, tx + 30.0f, ty + 18.0f, 1.0f, glm::vec4(1.0f), true, ortho);
}

} // namespace mc
