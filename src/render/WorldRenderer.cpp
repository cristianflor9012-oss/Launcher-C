#include "render/WorldRenderer.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>

namespace mc {

namespace {

const char* CHUNK_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in float aLayer;
layout(location = 3) in vec4 aColor;
layout(location = 4) in vec4 aLight;

uniform mat4 uVP;
uniform vec3 uCamPos;
uniform float uTime;
uniform int uWaterPass;

out vec2 vUV;
out float vLayer;
out vec4 vColor;
out vec4 vLight;
out float vDist;

invariant gl_Position;

void main() {
    vec3 p = aPos;
    vUV = aUV;
    vLayer = aLayer;
    vColor = aColor;
    vLight = aLight;
    vDist = length(p - uCamPos);
    gl_Position = uVP * vec4(p, 1.0);
}
)";

const char* CHUNK_FRAG = R"(#version 410 core
in vec2 vUV;
in float vLayer;
in vec4 vColor;
in vec4 vLight;
in float vDist;

uniform sampler2DArray uAtlas;
uniform sampler2DArray uAtlas2;
uniform int uAtlasSplit;
uniform int uGrassDirtLayer;
uniform vec3 uDaylightColor;
uniform vec3 uMinAmbient;
uniform vec3 uFogColor;
uniform float uFogStart;
uniform float uFogEnd;
uniform int uWaterPass;
uniform float uGamma;

out vec4 FragColor;

vec4 sampleAtlas(vec2 uv, float l) {
    float layer = floor(l + 0.5);
    return (layer >= float(uAtlasSplit))
        ? texture(uAtlas2, vec3(uv, layer - float(uAtlasSplit)))
        : texture(uAtlas, vec3(uv, layer));
}

void main() {
    float sky = vLight.r;
    float blk = vLight.g;
    int flags = int(floor(vLight.b * 255.0 + 0.5));

    vec3 texLitRgb;
    float alpha = 1.0;
    if ((flags & 4) != 0 && uGrassDirtLayer >= 0) {
        vec4 ov = sampleAtlas(vUV, vLayer);
        vec4 dirt = sampleAtlas(vUV, float(uGrassDirtLayer));
        texLitRgb = (ov.a >= 0.1) ? (ov.rgb * vColor.rgb) : (dirt.rgb * vLight.a);
    } else {
        vec4 tex = sampleAtlas(vUV, vLayer);
        if (uWaterPass == 0) {
            if (tex.a < 0.5) discard;
        } else {
            if (tex.a < 0.02) discard;
        }
        texLitRgb = tex.rgb * vColor.rgb;
        alpha = (uWaterPass == 1) ? (tex.a * vColor.a) : 1.0;
    }

    // Authentic Minecraft Java lightmap curve: non-linear cave contrast + warm torchlight shift
    float skyCurve = mix(sky, sky / max(0.25, 4.0 - 3.0 * sky), 0.35);
    float blkCurve = blk / max(0.25, 4.0 - 3.0 * blk);
    vec3 skyContrib = uDaylightColor * skyCurve;
    vec3 blkHue = mix(vec3(1.0, 0.68, 0.34), vec3(1.0, 0.90, 0.68), blk);
    vec3 blkContrib = blkHue * (blkCurve * 1.04);
    vec3 lit = max(max(skyContrib, blkContrib), uMinAmbient);
    float gammaPow = mix(1.0, 0.72, clamp(uGamma, 0.0, 1.0));
    lit = max(pow(max(lit, vec3(0.0001)), vec3(gammaPow)), uMinAmbient);
    if ((flags & 1) != 0) {
        lit = max(lit, vec3(0.95));
    }

    vec3 rgb = texLitRgb * lit;

    float fogF = clamp((vDist - uFogStart) / max(1.0, uFogEnd - uFogStart), 0.0, 1.0);
    fogF = fogF * fogF;
    rgb = mix(rgb, uFogColor, fogF);

    FragColor = vec4(rgb, alpha);
}
)";

const char* LINE_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
uniform mat4 uMVP;
void main() {
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* LINE_FRAG = R"(#version 410 core
uniform vec4 uColor;
out vec4 FragColor;
void main() {
    FragColor = uColor;
}
)";

const char* ENT_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in float aShade;
uniform mat4 uMVP;
out vec2 vUV;
out float vShade;
void main() {
    vUV = aUV;
    vShade = aShade;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* ENT_FRAG = R"(#version 410 core
in vec2 vUV;
in float vShade;
uniform sampler2D uTex;
uniform vec4 uTint;
out vec4 FragColor;
void main() {
    vec4 t = texture(uTex, vUV);
    if (t.a < 0.06) discard;
    FragColor = vec4(t.rgb * vShade * uTint.rgb, t.a * uTint.a);
}
)";

const char* ATLAS_BOX_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in float aLayer;
layout(location = 3) in vec4 aColor;
uniform mat4 uMVP;
out vec2 vUV;
out float vLayer;
out vec4 vColor;
invariant gl_Position;
void main() {
    vUV = aUV;
    vLayer = aLayer;
    vColor = aColor;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* ATLAS_BOX_FRAG = R"(#version 410 core
in vec2 vUV;
in float vLayer;
in vec4 vColor;
uniform sampler2DArray uAtlas;
uniform sampler2DArray uAtlas2;
uniform int uAtlasSplit;
out vec4 FragColor;
void main() {
    float layer = floor(vLayer + 0.5);
    vec4 t = (layer >= float(uAtlasSplit))
        ? texture(uAtlas2, vec3(vUV, layer - float(uAtlasSplit)))
        : texture(uAtlas, vec3(vUV, layer));
    if (t.a < 0.05) discard;
    FragColor = t * vColor;
}
)";

const char* END_PORTAL_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in float aShade;
uniform mat4 uMVP;
out vec3 vWorldPos;
void main() {
    vWorldPos = aPos;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* END_PORTAL_FRAG = R"(#version 410 core
in vec3 vWorldPos;
uniform sampler2D uEndSky;
uniform sampler2D uEndPortal;
uniform vec3 uCamPos;
uniform float uTime;
uniform vec3 uFogColor;
uniform float uFogStart;
uniform float uFogEnd;
out vec4 FragColor;

vec2 rot2D(vec2 p, float a) {
    float c = cos(a), s = sin(a);
    return vec2(c * p.x - s * p.y, s * p.x + c * p.y);
}

void main() {
    vec3 ray = vWorldPos - uCamPos;
    float dist = length(ray);
    vec3 dir = ray / max(0.0001, dist);
    float denom = max(0.16, abs(dir.y));

    // Mojang End Portal shader: deep pitch-black abyss + 15 counter-rotating starfield parallax layers
    vec2 skyUV = (vWorldPos.xz + dir.xz / denom * 0.42) * 0.18 + vec2(uTime * 0.0025, -uTime * 0.0020);
    vec3 col = texture(uEndSky, skyUV).rgb * vec3(0.010, 0.013, 0.022);

    const vec3 kPalette[8] = vec3[8](
        vec3(0.02, 0.25, 0.30),
        vec3(0.05, 0.48, 0.52),
        vec3(0.11, 0.65, 0.62),
        vec3(0.18, 0.45, 0.78),
        vec3(0.36, 0.26, 0.72),
        vec3(0.09, 0.56, 0.50),
        vec3(0.24, 0.38, 0.80),
        vec3(0.45, 0.28, 0.76)
    );

    for (int i = 0; i < 15; ++i) {
        float fi = float(i + 1);
        float inv = 16.0 - float(i);
        float depth = 0.45 + fi * 0.65;
        float scale = 0.14 + fi * 0.055;
        float ang = fi * 1.13 + uTime * 0.014 * ((i % 2 == 0) ? 1.0 : -1.0);
        vec2 drift = vec2(uTime * 0.0045 * (1.0 + mod(fi, 4.0)), -uTime * 0.0038 * (1.0 + mod(fi + 1.0, 3.0)));
        vec2 pUV = rot2D((vWorldPos.xz + dir.xz / denom * depth) * scale, ang) + drift;
        vec3 stars = texture(uEndPortal, pUV).rgb;
        float lum = dot(stars, vec3(0.333));
        stars = smoothstep(0.02, 0.55, stars) * (0.85 + lum * 1.8);
        vec3 tint = kPalette[i & 7];
        float weight = 1.65 / (0.45 + inv * 0.22);
        col += stars * tint * weight;
    }

    float fogF = clamp((dist - max(24.0, uFogStart)) / max(1.0, uFogEnd - uFogStart), 0.0, 1.0);
    col = mix(col, uFogColor, fogF * fogF);
    FragColor = vec4(col, 1.0);
}
)";

void pushBoxUV(std::vector<float>& out, const glm::vec3& minP, const glm::vec3& maxP,
               int texU, int texV, int boxW, int boxH, int boxD, int texW, int texH,
               const glm::mat4& xform = glm::mat4(1.0f)) {
    auto addQuad = [&](glm::vec3 p0, glm::vec3 p1, glm::vec3 p2, glm::vec3 p3,
                       int u0, int v0, int uw, int vh, float shade) {
        float fu0 = static_cast<float>(u0) / static_cast<float>(texW);
        float fv0 = static_cast<float>(v0) / static_cast<float>(texH);
        float fu1 = static_cast<float>(u0 + uw) / static_cast<float>(texW);
        float fv1 = static_cast<float>(v0 + vh) / static_cast<float>(texH);

        auto emit = [&](const glm::vec3& p, float u, float v) {
            glm::vec3 tp = glm::vec3(xform * glm::vec4(p, 1.0f));
            out.push_back(tp.x); out.push_back(tp.y); out.push_back(tp.z);
            out.push_back(u); out.push_back(v);
            out.push_back(shade);
        };
        emit(p0, fu0, fv0); emit(p1, fu0, fv1); emit(p2, fu1, fv1);
        emit(p0, fu0, fv0); emit(p2, fu1, fv1); emit(p3, fu1, fv0);
    };

    float x0 = minP.x, y0 = minP.y, z0 = minP.z;
    float x1 = maxP.x, y1 = maxP.y, z1 = maxP.z;

    // Front (+Z)
    addQuad({x0,y1,z1}, {x0,y0,z1}, {x1,y0,z1}, {x1,y1,z1}, texU + boxD, texV + boxD, boxW, boxH, 0.92f);
    // Back (-Z)
    addQuad({x1,y1,z0}, {x1,y0,z0}, {x0,y0,z0}, {x0,y1,z0}, texU + boxD + boxW + boxD, texV + boxD, boxW, boxH, 0.85f);
    // Left (-X)
    addQuad({x0,y1,z0}, {x0,y0,z0}, {x0,y0,z1}, {x0,y1,z1}, texU, texV + boxD, boxD, boxH, 0.78f);
    // Right (+X)
    addQuad({x1,y1,z1}, {x1,y0,z1}, {x1,y0,z0}, {x1,y1,z0}, texU + boxD + boxW, texV + boxD, boxD, boxH, 0.78f);
    // Top (+Y)
    addQuad({x0,y1,z0}, {x0,y1,z1}, {x1,y1,z1}, {x1,y1,z0}, texU + boxD, texV, boxW, boxD, 1.00f);
    // Bottom (-Y)
    addQuad({x0,y0,z1}, {x0,y0,z0}, {x1,y0,z0}, {x1,y0,z1}, texU + boxD + boxW, texV, boxW, boxD, 0.62f);
}

} // namespace

void WorldRenderer::init(const std::filesystem::path& mcAssetsDir) {
    destroy();

    chunkShader_.compile(CHUNK_VERT, CHUNK_FRAG, "chunk");
    lineShader_.compile(LINE_VERT, LINE_FRAG, "line");
    entityShader_.compile(ENT_VERT, ENT_FRAG, "entity");
    atlasBoxShader_.compile(ATLAS_BOX_VERT, ATLAS_BOX_FRAG, "atlas_box");
    endPortalShader_.compile(END_PORTAL_VERT, END_PORTAL_FRAG, "end_portal");

    auto entDir = mcAssetsDir / "textures" / "entity";
    steveTex_.loadFromFile(entDir / "player" / "wide" / "steve.png");
    pigTex_.loadFromFile(entDir / "pig" / "pig_temperate.png");
    cowTex_.loadFromFile(entDir / "cow" / "cow_temperate.png");
    sheepTex_.loadFromFile(entDir / "sheep" / "sheep.png");
    sheepWoolTex_.loadFromFile(entDir / "sheep" / "sheep_wool.png");
    chickenTex_.loadFromFile(entDir / "chicken" / "chicken_temperate.png");
    zombieTex_.loadFromFile(entDir / "zombie" / "zombie.png");
    creeperTex_.loadFromFile(entDir / "creeper" / "creeper.png");
    skeletonTex_.loadFromFile(entDir / "skeleton" / "skeleton.png");
    witherSkeletonTex_.loadFromFile(entDir / "skeleton" / "wither_skeleton.png");
    spiderTex_.loadFromFile(entDir / "spider" / "spider.png");
    spiderEyesTex_.loadFromFile(entDir / "spider" / "spider_eyes.png");
    slimeTex_.loadFromFile(entDir / "slime" / "slime.png");
    blazeTex_.loadFromFile(entDir / "blaze" / "blaze.png");
    villagerTex_.loadFromFile(entDir / "villager" / "villager.png");
    ironGolemTex_.loadFromFile(entDir / "iron_golem" / "iron_golem.png");
    endermanTex_.loadFromFile(entDir / "enderman" / "enderman.png");
    endermanEyesTex_.loadFromFile(entDir / "enderman" / "enderman_eyes.png");
    ghastTex_.loadFromFile(entDir / "ghast" / "ghast.png");
    ghastShootTex_.loadFromFile(entDir / "ghast" / "ghast_shooting.png");
    piglinTex_.loadFromFile(entDir / "piglin" / "piglin.png");
    dragonTex_.loadFromFile(entDir / "enderdragon" / "dragon.png");
    dragonEyesTex_.loadFromFile(entDir / "enderdragon" / "dragon_eyes.png");
    endCrystalTex_.loadFromFile(entDir / "end_crystal" / "end_crystal.png");
    endCrystalBeamTex_.loadFromFile(entDir / "end_crystal" / "end_crystal_beam.png", false, true);
    arrowTex_.loadFromFile(entDir / "projectiles" / "arrow.png");
    xpOrbTex_.loadFromFile(entDir / "experience" / "experience_orb.png");
    shadowTex_.loadFromFile(mcAssetsDir / "textures" / "misc" / "shadow.png");
    shieldTex_.loadFromFile(entDir / "shield" / "shield_base_nopattern.png");
    endSkyTex_.loadFromFile(mcAssetsDir / "textures" / "environment" / "end_sky.png", false, true);
    endPortalTex_.loadFromFile(entDir / "end_portal" / "end_portal.png", false, true);
    for (const char* mat : {"leather", "chainmail", "copper", "iron", "gold", "diamond", "netherite"}) {
        armorTex_[mat].loadFromFile(entDir / "equipment" / "humanoid" / (std::string(mat) + ".png"));
        armorLegTex_[mat].loadFromFile(entDir / "equipment" / "humanoid_leggings" / (std::string(mat) + ".png"));
    }

    glGenVertexArrays(1, &lineVao_);
    glGenBuffers(1, &lineVbo_);
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), reinterpret_cast<void*>(0));

    // Dynamic entity mesh VAO (x,y,z, u,v, shade)
    glGenVertexArrays(1, &dynVao_);
    glGenBuffers(1, &dynVbo_);
    glBindVertexArray(dynVao_);
    glBindBuffer(GL_ARRAY_BUFFER, dynVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 6 * sizeof(float), reinterpret_cast<void*>(5 * sizeof(float)));

    // Dynamic atlas-textured mesh VAO (x,y,z, u,v, layer, r,g,b,a)
    glGenVertexArrays(1, &atlasDynVao_);
    glGenBuffers(1, &atlasDynVbo_);
    glBindVertexArray(atlasDynVao_);
    glBindBuffer(GL_ARRAY_BUFFER, atlasDynVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 10 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 10 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 10 * sizeof(float), reinterpret_cast<void*>(5 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 10 * sizeof(float), reinterpret_cast<void*>(6 * sizeof(float)));

    glBindVertexArray(0);
}

void WorldRenderer::destroy() {
    chunkShader_.destroy();
    lineShader_.destroy();
    entityShader_.destroy();
    atlasBoxShader_.destroy();
    endPortalShader_.destroy();
    endSkyTex_.destroy();
    endPortalTex_.destroy();

    steveTex_.destroy();
    pigTex_.destroy();
    cowTex_.destroy();
    sheepTex_.destroy();
    sheepWoolTex_.destroy();
    chickenTex_.destroy();
    zombieTex_.destroy();
    creeperTex_.destroy();
    skeletonTex_.destroy();
    witherSkeletonTex_.destroy();
    spiderTex_.destroy();
    spiderEyesTex_.destroy();
    slimeTex_.destroy();
    blazeTex_.destroy();
    villagerTex_.destroy();
    ironGolemTex_.destroy();
    endermanTex_.destroy();
    endermanEyesTex_.destroy();
    ghastTex_.destroy();
    ghastShootTex_.destroy();
    piglinTex_.destroy();
    dragonTex_.destroy();
    dragonEyesTex_.destroy();
    endCrystalTex_.destroy();
    endCrystalBeamTex_.destroy();
    arrowTex_.destroy();
    xpOrbTex_.destroy();
    shadowTex_.destroy();
    shieldTex_.destroy();
    armorTex_.clear();
    armorLegTex_.clear();

    if (lineVbo_) glDeleteBuffers(1, &lineVbo_);
    if (lineVao_) glDeleteVertexArrays(1, &lineVao_);
    if (dynVbo_) glDeleteBuffers(1, &dynVbo_);
    if (dynVao_) glDeleteVertexArrays(1, &dynVao_);
    if (atlasDynVbo_) glDeleteBuffers(1, &atlasDynVbo_);
    if (atlasDynVao_) glDeleteVertexArrays(1, &atlasDynVao_);
    lineVao_ = lineVbo_ = dynVao_ = dynVbo_ = atlasDynVao_ = atlasDynVbo_ = 0;
    extrudedItemCache_.clear();
}

void WorldRenderer::renderWorld(const World& world, const BlockRegistry& blocks, const TextureAtlas& atlas,
                                const BiomeRegistry& biomes, const Player& player, const EntityManager& entities,
                                const glm::mat4& view, const glm::mat4& proj, const Frustum& frustum,
                                const glm::vec3& fogColor, const glm::vec3& daylightColor,
                                int renderDistance, float animTime, const RaycastHit& hit,
                                bool renderPlayerShadow, float gamma) {
    glm::mat4 vp = proj * view;
    glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);

    if (grassDirtLayer_ < 0) {
        for (const auto& q : blocks.get(Blocks::GrassBlock).getModel(0).quads) {
            if (q.tintIndex < 0 && q.shadeDir == FaceDir::North) {
                grassDirtLayer_ = q.textureLayer;
                break;
            }
        }
        if (grassDirtLayer_ < 0) grassDirtLayer_ = 0;
    }

    float fogEnd = static_cast<float>(renderDistance) * 16.0f - 8.0f;
    float fogStart = fogEnd * 0.58f;
    if (world.dimension() == DimensionID::Nether) {
        fogStart = 12.0f;
        fogEnd = std::min(88.0f, fogEnd * 0.75f);
    } else if (world.dimension() == DimensionID::End) {
        fogStart = fogEnd * 0.48f;
    }
    if (player.eyesInWater) { fogStart = 2.0f; fogEnd = 22.0f; }
    else if (player.eyesInLava) { fogStart = 1.0f; fogEnd = 9.0f; }

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);

    atlas.bind(0);
    chunkShader_.use();
    chunkShader_.setMat4("uVP", vp);
    chunkShader_.setVec3("uCamPos", camPos);
    chunkShader_.setFloat("uTime", animTime);
    chunkShader_.setInt("uAtlas", 0);
    chunkShader_.setInt("uAtlas2", 1);
    chunkShader_.setInt("uAtlasSplit", atlas.splitLayer());
    chunkShader_.setInt("uGrassDirtLayer", grassDirtLayer_);
    chunkShader_.setVec3("uDaylightColor", daylightColor);
    chunkShader_.setFloat("uGamma", gamma);
    glm::vec3 minAmb(0.045f + gamma * 0.085f);
    if (world.dimension() == DimensionID::Nether) minAmb = glm::vec3(0.27f, 0.23f, 0.22f) + glm::vec3(gamma * 0.06f);
    else if (world.dimension() == DimensionID::End) minAmb = glm::vec3(0.36f, 0.34f, 0.40f) + glm::vec3(gamma * 0.06f);
    chunkShader_.setVec3("uMinAmbient", minAmb);
    chunkShader_.setVec3("uFogColor", fogColor);
    chunkShader_.setFloat("uFogStart", fogStart);
    chunkShader_.setFloat("uFogEnd", fogEnd);

    // 1. Opaque + cutout pass
    chunkShader_.setInt("uWaterPass", 0);
    glDisable(GL_BLEND);

    std::vector<const Chunk*> visibleChunks;
    world.forEachReadyChunk([&](const Chunk& c) {
        glm::vec3 mn(c.coord().x * CHUNK_W, 0.0f, c.coord().z * CHUNK_D);
        glm::vec3 mx = mn + glm::vec3(CHUNK_W, CHUNK_H, CHUNK_D);
        if (frustum.intersectsAABB(mn, mx)) {
            visibleChunks.push_back(&c);
            c.opaqueMesh.draw();
        }
    });

    // 1.5 End Portal parallax depth layers
    drawEndPortals(visibleChunks, camPos, vp, animTime, fogColor, fogStart, fogEnd);

    // 2. Entity ground shadows + Mobs, Drops, Projectiles, FallingBlocks, Crystals, TNT, ExpOrbs
    drawEntityShadows(player, entities, world, blocks, vp, renderPlayerShadow);
    drawMobs(entities, blocks, atlas, biomes, world, vp, daylightColor, animTime);
    drawDropsAndEntities(entities, blocks, atlas, biomes, world, view, vp, daylightColor, animTime);

    // 3. Exact block-shape selection outline & breaking crack overlay
    if (hit.hit) {
        drawSelectionBox(world, hit.blockPos, vp);
        if (player.isMining && player.miningBlock == hit.blockPos && player.miningProgress > 0.02f) {
            drawMiningOverlay(world, hit.blockPos, player.miningProgress, blocks, atlas, vp);
        }
    }

    // 4. Water / translucent pass
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    if (player.eyesInWater) glDisable(GL_CULL_FACE);
    else glEnable(GL_CULL_FACE);

    atlas.bind(0);
    chunkShader_.use();
    chunkShader_.setInt("uWaterPass", 1);
    for (const Chunk* c : visibleChunks) {
        if (c->waterMesh.vertexCount > 0) {
            c->waterMesh.draw();
        }
    }

    // 5. Particles
    drawParticles(entities, blocks, atlas, view, vp, daylightColor);

    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
}

void WorldRenderer::drawSelectionBox(const World& world, const glm::ivec3& pos, const glm::mat4& vp) {
    std::vector<AABB> boxes;
    world.getBlockOutlineBoxes(pos.x, pos.y, pos.z, boxes);
    if (boxes.empty()) {
        boxes.emplace_back(glm::vec3(pos), glm::vec3(pos) + glm::vec3(1.0f));
    }

    std::vector<float> lines;
    lines.reserve(boxes.size() * 24 * 3);
    constexpr float e = 0.0025f;
    for (const AABB& b : boxes) {
        float x0 = b.min.x - e, y0 = b.min.y - e, z0 = b.min.z - e;
        float x1 = b.max.x + e, y1 = b.max.y + e, z1 = b.max.z + e;
        const float segs[] = {
            x0,y0,z0, x1,y0,z0,  x1,y0,z0, x1,y0,z1,  x1,y0,z1, x0,y0,z1,  x0,y0,z1, x0,y0,z0,
            x0,y1,z0, x1,y1,z0,  x1,y1,z0, x1,y1,z1,  x1,y1,z1, x0,y1,z1,  x0,y1,z1, x0,y1,z0,
            x0,y0,z0, x0,y1,z0,  x1,y0,z0, x1,y1,z0,  x1,y0,z1, x1,y1,z1,  x0,y0,z1, x0,y1,z1,
        };
        lines.insert(lines.end(), std::begin(segs), std::end(segs));
    }

    lineShader_.use();
    lineShader_.setMat4("uMVP", vp);
    lineShader_.setVec4("uColor", glm::vec4(0.04f, 0.04f, 0.04f, 0.72f));
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glLineWidth(2.0f);
    glBindVertexArray(lineVao_);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(lines.size() * sizeof(float)), lines.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_LINES, 0, static_cast<GLsizei>(lines.size() / 3));
    glBindVertexArray(0);
}

void WorldRenderer::drawMiningOverlay(const World& world, const glm::ivec3& pos, float progress, const BlockRegistry& blocks,
                                      const TextureAtlas& atlas, const glm::mat4& vp) {
    int stage = std::clamp(static_cast<int>(progress * 10.0f), 0, 9);
    int layer = blocks.destroyStageLayers()[stage];
    if (layer <= 0) return;

    BlockID bid = world.getBlock(pos.x, pos.y, pos.z);
    uint8_t meta = world.getMeta(pos.x, pos.y, pos.z) & META_STATE_MASK;
    uint8_t stShape = (blocks.get(bid).shapeKind == BlockShapeKind::Stairs) ? world.computeStairShapeAt(pos.x, pos.y, pos.z) : 0;
    const BakedModel& model = blocks.getDynamicModel(bid, meta, stShape);

    std::vector<float> v;
    v.reserve(std::max<size_t>(36, model.quads.size() * 6) * 10);
    const glm::vec2 uvs[4] = {{0,0}, {0,1}, {1,1}, {1,0}};
    auto push = [&](const glm::vec3& p, const glm::vec2& uv) {
        v.push_back(p.x); v.push_back(p.y); v.push_back(p.z);
        v.push_back(uv.x); v.push_back(uv.y);
        v.push_back(static_cast<float>(layer));
        v.push_back(1.0f); v.push_back(1.0f); v.push_back(1.0f); v.push_back(0.85f);
    };

    if (!model.quads.empty()) {
        for (const auto& q : model.quads) {
            glm::vec3 nShift = q.normal * 0.003f;
            push(q.pos[0] + nShift, uvs[0]);
            push(q.pos[1] + nShift, uvs[1]);
            push(q.pos[2] + nShift, uvs[2]);
            push(q.pos[0] + nShift, uvs[0]);
            push(q.pos[2] + nShift, uvs[2]);
            push(q.pos[3] + nShift, uvs[3]);
        }
    }

    if (v.empty()) return;
    glEnable(GL_BLEND);
    glBlendFunc(GL_DST_COLOR, GL_SRC_COLOR);
    glDepthMask(GL_FALSE);

    atlas.bind(0);
    atlasBoxShader_.use();
    atlasBoxShader_.setInt("uAtlas", 0);
    atlasBoxShader_.setInt("uAtlas2", 1);
    atlasBoxShader_.setInt("uAtlasSplit", atlas.splitLayer());
    atlasBoxShader_.setMat4("uMVP", vp * glm::translate(glm::mat4(1.0f), glm::vec3(pos)));

    glBindVertexArray(atlasDynVao_);
    glBindBuffer(GL_ARRAY_BUFFER, atlasDynVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(v.size() / 10));
    glBindVertexArray(0);

    glDepthMask(GL_TRUE);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void WorldRenderer::drawEntityShadows(const Player& player, const EntityManager& entities, const World& world,
                                      const BlockRegistry& blocks, const glm::mat4& vp, bool renderPlayerShadow) {
    if (!shadowTex_.valid()) return;

    std::vector<float> verts;
    auto addShadow = [&](const glm::vec3& pos, float radius) {
        int bx = static_cast<int>(std::floor(pos.x));
        int bz = static_cast<int>(std::floor(pos.z));
        int startY = std::clamp(static_cast<int>(std::floor(pos.y + 0.1f)), 1, CHUNK_H - 1);
        float groundY = -1000.0f;
        std::vector<AABB> boxes;
        for (int y = startY; y >= std::max(0, startY - 6); --y) {
            BlockID b = world.getBlock(bx, y, bz);
            if (b != Blocks::Air && blocks.get(b).solid) {
                boxes.clear();
                uint8_t meta = world.getMeta(bx, y, bz);
                blocks.appendCollisionBoxes(b, meta, {bx, y, bz}, 0, boxes);
                for (const auto& ab : boxes) {
                    if (ab.max.y <= pos.y + 0.25f) groundY = std::max(groundY, ab.max.y);
                }
                if (groundY > -500.0f) break;
            }
        }
        if (groundY < -500.0f) return;
        float heightAbove = std::max(0.0f, pos.y - groundY);
        if (heightAbove > 4.2f) return;
        float alpha = std::clamp(0.40f * (1.0f - heightAbove / 4.2f), 0.0f, 0.40f);
        float y = groundY + 0.012f;
        float x0 = pos.x - radius, x1 = pos.x + radius;
        float z0 = pos.z - radius, z1 = pos.z + radius;
        auto push = [&](float px, float pz, float u, float v) {
            verts.push_back(px); verts.push_back(y); verts.push_back(pz);
            verts.push_back(u); verts.push_back(v);
            verts.push_back(alpha);
        };
        push(x0, z0, 0, 0); push(x0, z1, 0, 1); push(x1, z1, 1, 1);
        push(x0, z0, 0, 0); push(x1, z1, 1, 1); push(x1, z0, 1, 0);
    };

    for (const auto& m : entities.mobs) {
        if (m.type == MobType::EnderDragon) continue;
        addShadow(m.pos, std::max(0.35f, m.width() * 0.55f));
    }
    for (const auto& d : entities.drops) addShadow(d.pos, 0.22f);
    for (const auto& t : entities.tnts) addShadow(t.pos, 0.50f);
    for (const auto& fb : entities.fallingBlocks) addShadow(fb.pos, 0.48f);
    if (renderPlayerShadow && player.pos.y > 0.0f) addShadow(player.pos, 0.40f);

    if (verts.empty()) return;
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    entityShader_.use();
    entityShader_.setInt("uTex", 0);
    entityShader_.setMat4("uMVP", vp);
    entityShader_.setVec4("uTint", glm::vec4(0.0f, 0.0f, 0.0f, 0.52f));
    shadowTex_.bind(0);

    glBindVertexArray(dynVao_);
    glBindBuffer(GL_ARRAY_BUFFER, dynVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size() / 6));
    glBindVertexArray(0);

    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);
}

void WorldRenderer::renderBoxMob(const std::vector<float>& verts, const Texture2D& tex, const glm::mat4& mvp, const glm::vec4& tint) {
    if (verts.empty() || !tex.valid()) return;
    entityShader_.use();
    entityShader_.setInt("uTex", 0);
    entityShader_.setMat4("uMVP", mvp);
    entityShader_.setVec4("uTint", tint);
    tex.bind(0);

    glBindVertexArray(dynVao_);
    glBindBuffer(GL_ARRAY_BUFFER, dynVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size() / 6));
    glBindVertexArray(0);
}

void WorldRenderer::drawMobs(const EntityManager& entities, const BlockRegistry& blocks, const TextureAtlas& atlas,
                             const BiomeRegistry& biomes, const World& world, const glm::mat4& vp,
                             const glm::vec3& daylightColor, float animTime) {
    glm::vec3 minAmb(0.08f);
    if (world.dimension() == DimensionID::Nether) minAmb = glm::vec3(0.30f, 0.18f, 0.16f);
    else if (world.dimension() == DimensionID::End) minAmb = glm::vec3(0.34f, 0.28f, 0.40f);

    constexpr float px = 1.0f / 16.0f;
    constexpr float HALF_PI = 1.5707963f;

    auto pivotRotX = [](const glm::vec3& pivot, float ang) {
        return glm::translate(glm::mat4(1.0f), pivot) *
               glm::rotate(glm::mat4(1.0f), ang, glm::vec3(1, 0, 0)) *
               glm::translate(glm::mat4(1.0f), -pivot);
    };
    auto pivotRotZ = [](const glm::vec3& pivot, float ang) {
        return glm::translate(glm::mat4(1.0f), pivot) *
               glm::rotate(glm::mat4(1.0f), ang, glm::vec3(0, 0, 1)) *
               glm::translate(glm::mat4(1.0f), -pivot);
    };
    for (const auto& m : entities.mobs) {
        auto makeHeadXf = [&](const glm::vec3& pivot, float relYawDeg, float pitchDeg) {
            float hs = m.isBaby ? 1.48f : 1.0f;
            return glm::translate(glm::mat4(1.0f), pivot) *
                   glm::rotate(glm::mat4(1.0f), glm::radians(relYawDeg), glm::vec3(0, 1, 0)) *
                   glm::rotate(glm::mat4(1.0f), glm::radians(-pitchDeg), glm::vec3(1, 0, 0)) *
                   glm::scale(glm::mat4(1.0f), glm::vec3(hs)) *
                   glm::translate(glm::mat4(1.0f), -pivot);
        };
        int bx = static_cast<int>(std::floor(m.pos.x));
        int by = static_cast<int>(std::floor(m.pos.y + 0.6f));
        int bz = static_cast<int>(std::floor(m.pos.z));
        float sky = world.getSkyLight(bx, by, bz) / 15.0f;
        float blk = world.getBlockLight(bx, by, bz) / 15.0f;
        glm::vec3 lit = glm::max(glm::max(daylightColor * sky, glm::vec3(1.0f, 0.85f, 0.6f) * blk), minAmb);

        glm::vec4 tint(lit, 1.0f);
        if (m.hurtFlash > 0.0f) {
            tint = glm::mix(tint, glm::vec4(1.0f, 0.22f, 0.22f, 1.0f), 0.78f);
        }

        glm::vec3 scaleV(1.0f);
        if (m.type == MobType::Creeper && m.fuseTimer >= 0.0f) {
            float s = std::clamp(1.5f - m.fuseTimer, 0.0f, 1.5f) / 1.5f;
            float pulse = std::sin(animTime * 30.0f) * 0.5f + 0.5f;
            scaleV = glm::vec3(1.0f + s * 0.36f, 1.0f - s * 0.16f, 1.0f + s * 0.36f);
            tint = glm::mix(tint, glm::vec4(2.2f, 2.2f, 2.2f, 1.0f), pulse * 0.80f);
        } else if (m.type == MobType::WitherSkeleton) {
            scaleV = glm::vec3(1.20f);
        } else if (m.type == MobType::Slime) {
            float squash = (!m.onGround && m.vel.y > 0.5f) ? 1.18f : (m.onGround ? 0.92f : 1.0f);
            float sz = static_cast<float>(m.slimeSize) * 0.51f * 2.0f;
            scaleV = glm::vec3(sz / std::sqrt(squash), sz * squash, sz / std::sqrt(squash));
        }
        if (m.isBaby) {
            scaleV *= 0.52f;
        }

        glm::vec3 shakeOff(0.0f);
        if (m.type == MobType::Enderman && m.aggro) {
            shakeOff = glm::vec3(std::sin(animTime * 75.0f) * 0.03f, 0.0f, std::cos(animTime * 63.0f) * 0.03f);
        }

        glm::mat4 model = glm::translate(glm::mat4(1.0f), m.pos + shakeOff) *
                          glm::rotate(glm::mat4(1.0f), glm::radians(m.yaw), glm::vec3(0, 1, 0)) *
                          glm::scale(glm::mat4(1.0f), scaleV);
        glm::mat4 mvp = vp * model;

        float legSw = std::sin(m.walkPhase) * 0.58f;
        mobVertScratch_.clear();
        std::vector<float>& verts = mobVertScratch_;

        if (m.type == MobType::Pig) {
            glEnable(GL_CULL_FACE);
            pushBoxUV(verts, {-5*px, 10*px - 8*px, -4*px}, {5*px, 10*px + 8*px, 4*px},
                      28, 8, 10, 16, 8, 64, 64, pivotRotX({0, 10*px, 0}, +HALF_PI));
            glm::mat4 headXf = makeHeadXf({0, 12*px, 6*px}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 8*px, 6*px}, {4*px, 16*px, 14*px}, 0, 0, 8, 8, 8, 64, 64, headXf);
            pushBoxUV(verts, {-2*px, 9*px, 14*px}, {2*px, 12*px, 15*px}, 16, 16, 4, 3, 1, 64, 64, headXf);
            pushBoxUV(verts, {-5*px, 0, 3*px}, {-1*px, 6*px, 7*px}, 0, 16, 4, 6, 4, 64, 64, pivotRotX({0, 6*px, 5*px}, legSw));
            pushBoxUV(verts, {1*px, 0, 3*px}, {5*px, 6*px, 7*px}, 0, 16, 4, 6, 4, 64, 64, pivotRotX({0, 6*px, 5*px}, -legSw));
            pushBoxUV(verts, {-5*px, 0, -7*px}, {-1*px, 6*px, -3*px}, 0, 16, 4, 6, 4, 64, 64, pivotRotX({0, 6*px, -5*px}, -legSw));
            pushBoxUV(verts, {1*px, 0, -7*px}, {5*px, 6*px, -3*px}, 0, 16, 4, 6, 4, 64, 64, pivotRotX({0, 6*px, -5*px}, legSw));
            renderBoxMob(verts, pigTex_, mvp, tint);
        } else if (m.type == MobType::Cow) {
            glEnable(GL_CULL_FACE);
            pushBoxUV(verts, {-6*px, 17*px - 9*px, -5*px}, {6*px, 17*px + 9*px, 5*px},
                      18, 4, 12, 18, 10, 64, 64, pivotRotX({0, 17*px, 0}, +HALF_PI));
            pushBoxUV(verts, {-2*px, 11*px, -7*px}, {2*px, 12*px, -1*px}, 52, 0, 4, 6, 1, 64, 64);
            glm::mat4 headXf = makeHeadXf({0, 20*px, 7*px}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 16*px, 7*px}, {4*px, 24*px, 13*px}, 0, 0, 8, 8, 6, 64, 64, headXf);
            pushBoxUV(verts, {-5*px, 22*px, 8*px}, {-4*px, 25*px, 9*px}, 22, 0, 1, 3, 1, 64, 64, headXf);
            pushBoxUV(verts, {4*px, 22*px, 8*px}, {5*px, 25*px, 9*px}, 22, 0, 1, 3, 1, 64, 64, headXf);
            pushBoxUV(verts, {-3*px, 16*px, 13*px}, {3*px, 19*px, 14*px}, 1, 33, 6, 3, 1, 64, 64, headXf);
            pushBoxUV(verts, {-5*px, 0, 5*px}, {-1*px, 12*px, 9*px}, 0, 16, 4, 12, 4, 64, 64, pivotRotX({0, 12*px, 7*px}, legSw));
            pushBoxUV(verts, {1*px, 0, 5*px}, {5*px, 12*px, 9*px}, 0, 16, 4, 12, 4, 64, 64, pivotRotX({0, 12*px, 7*px}, -legSw));
            pushBoxUV(verts, {-5*px, 0, -8*px}, {-1*px, 12*px, -4*px}, 0, 16, 4, 12, 4, 64, 64, pivotRotX({0, 12*px, -6*px}, -legSw));
            pushBoxUV(verts, {1*px, 0, -8*px}, {5*px, 12*px, -4*px}, 0, 16, 4, 12, 4, 64, 64, pivotRotX({0, 12*px, -6*px}, legSw));
            renderBoxMob(verts, cowTex_, mvp, tint);
        } else if (m.type == MobType::Sheep) {
            glEnable(GL_CULL_FACE);
            pushBoxUV(verts, {-4*px, 15*px - 8*px, -3*px}, {4*px, 15*px + 8*px, 3*px},
                      28, 8, 8, 16, 6, 64, 32, pivotRotX({0, 15*px, 0}, +HALF_PI));
            glm::mat4 headXf = makeHeadXf({0, 18*px, 6*px}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-3*px, 15*px, 6*px}, {3*px, 21*px, 14*px}, 0, 0, 6, 6, 8, 64, 32, headXf);
            pushBoxUV(verts, {-4*px, 0, 4*px}, {0*px, 12*px, 8*px}, 0, 16, 4, 12, 4, 64, 32, pivotRotX({0, 12*px, 6*px}, legSw));
            pushBoxUV(verts, {0*px, 0, 4*px}, {4*px, 12*px, 8*px}, 0, 16, 4, 12, 4, 64, 32, pivotRotX({0, 12*px, 6*px}, -legSw));
            pushBoxUV(verts, {-4*px, 0, -7*px}, {0*px, 12*px, -3*px}, 0, 16, 4, 12, 4, 64, 32, pivotRotX({0, 12*px, -5*px}, -legSw));
            pushBoxUV(verts, {0*px, 0, -7*px}, {4*px, 12*px, -3*px}, 0, 16, 4, 12, 4, 64, 32, pivotRotX({0, 12*px, -5*px}, legSw));
            renderBoxMob(verts, sheepTex_, mvp, tint);

            if (!m.sheared) {
                glDisable(GL_CULL_FACE);
                verts.clear();
                pushBoxUV(verts, {-5.5f*px, 15*px - 9*px, -4.5f*px}, {5.5f*px, 15*px + 9*px, 4.5f*px},
                          28, 8, 8, 16, 6, 64, 32, pivotRotX({0, 15*px, 0}, +HALF_PI));
                pushBoxUV(verts, {-3.6f*px, 14.4f*px, 5.4f*px}, {3.6f*px, 21.6f*px, 12.2f*px}, 0, 0, 6, 6, 6, 64, 32, headXf);
                pushBoxUV(verts, {-4.5f*px, 5.5f*px, 3.5f*px}, {0.5f*px, 12.5f*px, 8.5f*px}, 0, 16, 4, 6, 4, 64, 32, pivotRotX({0, 12*px, 6*px}, legSw));
                pushBoxUV(verts, {-0.5f*px, 5.5f*px, 3.5f*px}, {4.5f*px, 12.5f*px, 8.5f*px}, 0, 16, 4, 6, 4, 64, 32, pivotRotX({0, 12*px, 6*px}, -legSw));
                pushBoxUV(verts, {-4.5f*px, 5.5f*px, -7.5f*px}, {0.5f*px, 12.5f*px, -2.5f*px}, 0, 16, 4, 6, 4, 64, 32, pivotRotX({0, 12*px, -5*px}, -legSw));
                pushBoxUV(verts, {-0.5f*px, 5.5f*px, -7.5f*px}, {4.5f*px, 12.5f*px, -2.5f*px}, 0, 16, 4, 6, 4, 64, 32, pivotRotX({0, 12*px, -5*px}, legSw));
                renderBoxMob(verts, sheepWoolTex_, mvp, tint * glm::vec4(m.woolColor, 1.0f));
            }
        } else if (m.type == MobType::Chicken) {
            glDisable(GL_CULL_FACE);
            pushBoxUV(verts, {-3*px, 8*px - 4*px, -3*px}, {3*px, 8*px + 4*px, 3*px},
                      0, 9, 6, 8, 6, 64, 32, pivotRotX({0, 8*px, 0}, +HALF_PI));
            glm::mat4 headXf = makeHeadXf({0, 9*px, 3*px}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-2*px, 9*px, 2*px}, {2*px, 15*px, 5*px}, 0, 0, 4, 6, 3, 64, 32, headXf);
            pushBoxUV(verts, {-2*px, 11*px, 5*px}, {2*px, 13*px, 7*px}, 14, 0, 4, 2, 2, 64, 32, headXf);
            pushBoxUV(verts, {-1*px, 9*px, 5*px}, {1*px, 11*px, 6.5f*px}, 14, 4, 2, 2, 2, 64, 32, headXf);
            float wingFlap = m.onGround ? 0.0f : (std::abs(std::sin(animTime * 15.0f)) * 1.15f);
            pushBoxUV(verts, {-4*px, 7*px, -3*px}, {-3*px, 11*px, 3*px}, 24, 13, 1, 4, 6, 64, 32, pivotRotZ({-3*px, 11*px, 0}, -wingFlap));
            pushBoxUV(verts, {3*px, 7*px, -3*px}, {4*px, 11*px, 3*px}, 24, 13, 1, 4, 6, 64, 32, pivotRotZ({3*px, 11*px, 0}, wingFlap));
            pushBoxUV(verts, {-2.5f*px, 0, -1*px}, {-0.2f*px, 5*px, 2*px}, 26, 0, 3, 5, 3, 64, 32, pivotRotX({0, 5*px, 0.5f*px}, legSw));
            pushBoxUV(verts, {0.2f*px, 0, -1*px}, {2.5f*px, 5*px, 2*px}, 26, 0, 3, 5, 3, 64, 32, pivotRotX({0, 5*px, 0.5f*px}, -legSw));
            renderBoxMob(verts, chickenTex_, mvp, tint);
        } else if (m.type == MobType::Creeper) {
            glEnable(GL_CULL_FACE);
            glm::mat4 headXf = makeHeadXf({0, 18*px, 0}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 6*px, -2*px}, {4*px, 18*px, 2*px}, 16, 16, 8, 12, 4, 64, 32);
            pushBoxUV(verts, {-4*px, 18*px, -4*px}, {4*px, 26*px, 4*px}, 0, 0, 8, 8, 8, 64, 32, headXf);
            pushBoxUV(verts, {-4*px, 0, 2*px}, {0, 6*px, 6*px}, 0, 16, 4, 6, 4, 64, 32, pivotRotX({0, 6*px, 2*px}, legSw));
            pushBoxUV(verts, {0, 0, 2*px}, {4*px, 6*px, 6*px}, 0, 16, 4, 6, 4, 64, 32, pivotRotX({0, 6*px, 2*px}, -legSw));
            pushBoxUV(verts, {-4*px, 0, -6*px}, {0, 6*px, -2*px}, 0, 16, 4, 6, 4, 64, 32, pivotRotX({0, 6*px, -2*px}, -legSw));
            pushBoxUV(verts, {0, 0, -6*px}, {4*px, 6*px, -2*px}, 0, 16, 4, 6, 4, 64, 32, pivotRotX({0, 6*px, -2*px}, legSw));
            renderBoxMob(verts, creeperTex_, mvp, tint);
        } else if (m.type == MobType::Spider) {
            glDisable(GL_CULL_FACE);
            glm::mat4 headXf = makeHeadXf({0, 6*px, 3*px}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 2*px, 3*px}, {4*px, 10*px, 11*px}, 32, 4, 8, 8, 8, 64, 32, headXf);
            pushBoxUV(verts, {-3*px, 3*px, -3*px}, {3*px, 9*px, 3*px}, 0, 0, 6, 6, 6, 64, 32);
            pushBoxUV(verts, {-5*px, 2*px, -15*px}, {5*px, 10*px, -3*px}, 0, 12, 10, 8, 12, 64, 32);

            for (int side = -1; side <= 1; side += 2) {
                float s = static_cast<float>(side);
                for (int leg = 0; leg < 4; ++leg) {
                    float zPivot = (2.5f - static_cast<float>(leg) * 1.8f) * px;
                    float baseYaw = s * (0.58f - static_cast<float>(leg) * 0.38f);
                    float phase = (leg % 2 == 0) ? legSw : -legSw;
                    if (side < 0) phase = -phase;
                    glm::mat4 legXf = glm::translate(glm::mat4(1.0f), {3.0f * s * px, 5.0f * px, zPivot}) *
                                      glm::rotate(glm::mat4(1.0f), baseYaw + phase * 0.45f, {0, 1, 0}) *
                                      glm::rotate(glm::mat4(1.0f), s * (0.58f + std::abs(phase) * 0.25f), {0, 0, 1});
                    float lx0 = (s > 0) ? 0.0f : -16.0f * px;
                    float lx1 = (s > 0) ? 16.0f * px : 0.0f;
                    pushBoxUV(verts, {lx0, -1*px, -1*px}, {lx1, 1*px, 1*px}, 18, 0, 16, 2, 2, 64, 32, legXf);
                }
            }
            renderBoxMob(verts, spiderTex_, mvp, tint);
            if (spiderEyesTex_.valid()) {
                renderBoxMob(verts, spiderEyesTex_, mvp, glm::vec4(1.25f, 1.25f, 1.25f, 1.0f));
            }
        } else if (m.type == MobType::Slime) {
            glEnable(GL_CULL_FACE);
            // Inner opaque cube + eyes + mouth
            pushBoxUV(verts, {-3*px, 1*px, -3*px}, {3*px, 7*px, 3*px}, 0, 16, 6, 6, 6, 64, 32);
            pushBoxUV(verts, {-2.5f*px, 4*px, 2.5f*px}, {-0.5f*px, 6*px, 3.2f*px}, 32, 0, 2, 2, 2, 64, 32);
            pushBoxUV(verts, {0.5f*px, 4*px, 2.5f*px}, {2.5f*px, 6*px, 3.2f*px}, 32, 4, 2, 2, 2, 64, 32);
            pushBoxUV(verts, {-0.5f*px, 2*px, 2.5f*px}, {0.5f*px, 3*px, 3.2f*px}, 32, 8, 1, 1, 1, 64, 32);
            renderBoxMob(verts, slimeTex_, mvp, tint);

            // Outer translucent gel shell
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            verts.clear();
            pushBoxUV(verts, {-4*px, 0, -4*px}, {4*px, 8*px, 4*px}, 0, 0, 8, 8, 8, 64, 32);
            renderBoxMob(verts, slimeTex_, mvp, glm::vec4(tint.r, tint.g, tint.b, 0.72f));
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        } else if (m.type == MobType::Blaze) {
            glEnable(GL_CULL_FACE);
            glm::mat4 headXf = makeHeadXf({0, 22*px, 0}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 18*px, -4*px}, {4*px, 26*px, 4*px}, 0, 0, 8, 8, 8, 64, 32, headXf);
            for (int r = 0; r < 12; ++r) {
                int tier = r / 4;
                float spd = (tier == 0) ? 2.4f : ((tier == 1) ? -3.4f : 4.6f);
                float rad = (tier == 0) ? 9.0f * px : ((tier == 1) ? 7.0f * px : 5.0f * px);
                float baseY = (tier == 0) ? 14.0f * px : ((tier == 1) ? 8.0f * px : 2.0f * px);
                float ang = animTime * spd + static_cast<float>(r % 4) * 1.5707963f + static_cast<float>(tier) * 0.55f;
                float rx = std::cos(ang) * rad;
                float rz = std::sin(ang) * rad;
                float bobY = baseY + std::sin(animTime * 4.0f + r * 0.7f) * 1.4f * px;
                pushBoxUV(verts, {rx - 1*px, bobY, rz - 1*px}, {rx + 1*px, bobY + 8*px, rz + 1*px},
                          0, 16, 2, 8, 2, 64, 32);
            }
            renderBoxMob(verts, blazeTex_, mvp, glm::vec4(1.0f, 0.96f, 0.85f, 1.0f));
        } else if (m.type == MobType::Villager) {
            glDisable(GL_CULL_FACE);
            glm::mat4 headXf = makeHeadXf({0, 24*px, 0}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 24*px, -4*px}, {4*px, 34*px, 4*px}, 0, 0, 8, 10, 8, 64, 64, headXf);
            pushBoxUV(verts, {-1*px, 23*px, 4*px}, {1*px, 27*px, 6*px}, 24, 0, 2, 4, 2, 64, 64, headXf);
            pushBoxUV(verts, {-4*px, 12*px, -3*px}, {4*px, 24*px, 3*px}, 16, 20, 8, 12, 6, 64, 64);
            pushBoxUV(verts, {-4.2f*px, 6*px, -3.2f*px}, {4.2f*px, 24*px, 3.2f*px}, 0, 38, 8, 18, 6, 64, 64);
            glm::mat4 armsXf = pivotRotX({0, 22*px, 0}, -0.75f);
            pushBoxUV(verts, {-8*px, 14*px, -2*px}, {-4*px, 22*px, 2*px}, 44, 22, 4, 8, 4, 64, 64, armsXf);
            pushBoxUV(verts, {4*px, 14*px, -2*px}, {8*px, 22*px, 2*px}, 44, 22, 4, 8, 4, 64, 64, armsXf);
            pushBoxUV(verts, {-4*px, 14*px, -2*px}, {4*px, 18*px, 2*px}, 40, 38, 8, 4, 4, 64, 64, armsXf);
            pushBoxUV(verts, {-4*px, 0, -2*px}, {0, 12*px, 2*px}, 0, 22, 4, 12, 4, 64, 64, pivotRotX({0, 12*px, 0}, legSw));
            pushBoxUV(verts, {0, 0, -2*px}, {4*px, 12*px, 2*px}, 0, 22, 4, 12, 4, 64, 64, pivotRotX({0, 12*px, 0}, -legSw));
            renderBoxMob(verts, villagerTex_, mvp, tint);
        } else if (m.type == MobType::IronGolem) {
            glEnable(GL_CULL_FACE);
            glm::mat4 headXf = makeHeadXf({0, 33*px, -1*px}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 33*px, -2.5f*px}, {4*px, 43*px, 5.5f*px}, 0, 0, 8, 10, 8, 128, 128, headXf);
            pushBoxUV(verts, {-1*px, 32*px, 5.5f*px}, {1*px, 36*px, 7.5f*px}, 24, 0, 2, 4, 2, 128, 128, headXf);
            pushBoxUV(verts, {-9*px, 21*px, -5.5f*px}, {9*px, 33*px, 5.5f*px}, 0, 40, 18, 12, 11, 128, 128);
            pushBoxUV(verts, {-4.5f*px, 16*px, -3*px}, {4.5f*px, 21*px, 3*px}, 0, 70, 9, 5, 6, 128, 128);
            float atk = std::sin(m.attackSwing * 3.1415927f) * 1.9f;
            pushBoxUV(verts, {-13*px, 3*px, -3*px}, {-9*px, 33*px, 3*px}, 60, 21, 4, 30, 6, 128, 128, pivotRotX({-11*px, 31*px, 0}, -legSw * 0.7f - atk));
            pushBoxUV(verts, {9*px, 3*px, -3*px}, {13*px, 33*px, 3*px}, 60, 58, 4, 30, 6, 128, 128, pivotRotX({11*px, 31*px, 0}, legSw * 0.7f - atk));
            pushBoxUV(verts, {-7.5f*px, 0, -2.5f*px}, {-1.5f*px, 16*px, 2.5f*px}, 37, 0, 6, 16, 5, 128, 128, pivotRotX({0, 16*px, 0}, legSw * 0.65f));
            pushBoxUV(verts, {1.5f*px, 0, -2.5f*px}, {7.5f*px, 16*px, 2.5f*px}, 60, 0, 6, 16, 5, 128, 128, pivotRotX({0, 16*px, 0}, -legSw * 0.65f));
            renderBoxMob(verts, ironGolemTex_, mvp, tint);
        } else if (m.type == MobType::Enderman) {
            glDisable(GL_CULL_FACE);
            glm::mat4 headXf = makeHeadXf({0, 38*px, 0}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 26*px, -2*px}, {4*px, 38*px, 2*px}, 32, 16, 8, 12, 4, 64, 32);
            pushBoxUV(verts, {-4*px, 38*px, -4*px}, {4*px, 46*px, 4*px}, 0, 0, 8, 8, 8, 64, 32, headXf);
            float jawDrop = m.aggro ? -3.5f * px : 0.0f;
            pushBoxUV(verts, {-3.8f*px, 38*px + jawDrop, -3.8f*px}, {3.8f*px, 45.8f*px + jawDrop, 3.8f*px}, 0, 16, 8, 8, 8, 64, 32, headXf);
            pushBoxUV(verts, {-3*px, 0, -1*px}, {-1*px, 26*px, 1*px}, 56, 0, 2, 30, 2, 64, 32, pivotRotX({0, 26*px, 0}, legSw * 0.65f));
            pushBoxUV(verts, {1*px, 0, -1*px}, {3*px, 26*px, 1*px}, 56, 0, 2, 30, 2, 64, 32, pivotRotX({0, 26*px, 0}, -legSw * 0.65f));
            float armReach = m.aggro ? -0.95f : (m.carriedBlock != Blocks::Air ? -0.50f : 0.0f);
            pushBoxUV(verts, {-6*px, 8*px, -1*px}, {-4*px, 38*px, 1*px}, 56, 0, 2, 30, 2, 64, 32, pivotRotX({0, 36*px, 0}, armReach - legSw * 0.4f));
            pushBoxUV(verts, {4*px, 8*px, -1*px}, {6*px, 38*px, 1*px}, 56, 0, 2, 30, 2, 64, 32, pivotRotX({0, 36*px, 0}, armReach + legSw * 0.4f));
            renderBoxMob(verts, endermanTex_, mvp, tint);

            if (endermanEyesTex_.valid()) {
                verts.clear();
                pushBoxUV(verts, {-4.02f*px, 37.98f*px, -4.02f*px}, {4.02f*px, 46.02f*px, 4.02f*px}, 0, 0, 8, 8, 8, 64, 32, headXf);
                renderBoxMob(verts, endermanEyesTex_, mvp, glm::vec4(1.35f, 1.35f, 1.35f, 1.0f));
            }
            if (m.carriedBlock != Blocks::Air) {
                glm::mat4 bm = model * glm::translate(glm::mat4(1.0f), {0.0f, 19.0f * px, 9.0f * px}) *
                               glm::scale(glm::mat4(1.0f), glm::vec3(0.50f));
                drawBakedBlockModel(blocks.get(m.carriedBlock), 0, atlas, biomes, world.getBiome(bx, bz), vp * bm, tint);
            }
        } else if (m.type == MobType::Piglin) {
            glEnable(GL_CULL_FACE);
            glm::mat4 headXf = makeHeadXf({0, 24*px, 0}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 12*px, -2*px}, {4*px, 24*px, 2*px}, 16, 16, 8, 12, 4, 64, 64);
            pushBoxUV(verts, {-4*px, 24*px, -4*px}, {4*px, 32*px, 4*px}, 0, 0, 8, 8, 8, 64, 64, headXf);
            pushBoxUV(verts, {-2*px, 24*px, 4*px}, {2*px, 28*px, 5*px}, 31, 1, 4, 4, 1, 64, 64, headXf);
            float earFlap = std::sin(m.walkPhase * 1.1f) * 0.14f;
            pushBoxUV(verts, {-5*px, 24*px, -2*px}, {-4*px, 29*px, 2*px},
                      51, 6, 1, 5, 4, 64, 64, headXf * pivotRotZ({-4.2f*px, 29*px, 0}, -0.48f - earFlap));
            pushBoxUV(verts, {4*px, 24*px, -2*px}, {5*px, 29*px, 2*px},
                      39, 6, 1, 5, 4, 64, 64, headXf * pivotRotZ({4.2f*px, 29*px, 0}, 0.48f + earFlap));
            pushBoxUV(verts, {-4*px, 0, -2*px}, {0, 12*px, 2*px}, 0, 16, 4, 12, 4, 64, 64, pivotRotX({0, 12*px, 0}, legSw));
            pushBoxUV(verts, {0, 0, -2*px}, {4*px, 12*px, 2*px}, 16, 48, 4, 12, 4, 64, 64, pivotRotX({0, 12*px, 0}, -legSw));
            glm::mat4 rArmXf = pivotRotX({-6*px, 22*px, 0}, -0.45f - legSw * 0.6f);
            pushBoxUV(verts, {-8*px, 12*px, -2*px}, {-4*px, 24*px, 2*px}, 40, 16, 4, 12, 4, 64, 64, rArmXf);
            pushBoxUV(verts, {4*px, 12*px, -2*px}, {8*px, 24*px, 2*px}, 32, 48, 4, 12, 4, 64, 64, pivotRotX({6*px, 22*px, 0}, -0.45f + legSw * 0.6f));
            renderBoxMob(verts, piglinTex_, mvp, tint);

            if (const ItemDef* gs = blocks.findItem("golden_sword")) {
                (void)gs;
                ItemStack pigStk{"golden_sword", 1};
                glm::mat4 wristM = model * rArmXf * glm::translate(glm::mat4(1.0f), {-6*px, 13*px, 0.0f});
                drawHeldItem3D(pigStk, blocks, atlas, biomes, world.getBiome(bx, bz), wristM, vp, false, true, 0.0f, 0.0f, tint);
            }
        } else if (m.type == MobType::Ghast) {
            glEnable(GL_CULL_FACE);
            pushBoxUV(verts, {-32*px, 16*px, -32*px}, {32*px, 80*px, 32*px}, 0, 0, 16, 16, 16, 64, 32);
            static constexpr int kTentLen[9] = {9, 11, 10, 12, 13, 11, 9, 12, 10};
            for (int row = 0; row < 3; ++row) {
                for (int col = 0; col < 3; ++col) {
                    int ti = row * 3 + col;
                    float tx = (-18.0f + col * 18.0f) * px;
                    float tz = (-18.0f + row * 18.0f) * px;
                    float lenPx = static_cast<float>(kTentLen[ti]) * 2.0f;
                    float sway = std::sin(m.walkPhase + static_cast<float>(ti) * 0.9f) * 0.30f;
                    pushBoxUV(verts, {tx - 3*px, 18*px - lenPx, tz - 3*px}, {tx + 3*px, 18*px, tz + 3*px},
                              0, 0, 2, kTentLen[ti], 2, 64, 32, pivotRotX({tx, 18*px, tz}, sway));
                }
            }
            const Texture2D& gTex = (m.shootingTimer > 0.0f && ghastShootTex_.valid()) ? ghastShootTex_ : ghastTex_;
            renderBoxMob(verts, gTex, mvp, tint);
        } else if (m.type == MobType::EnderDragon) {
            glDisable(GL_CULL_FACE);
            float wingFlap = std::sin(m.walkPhase) * 0.48f;
            float outerFlap = std::sin(m.walkPhase - 0.65f) * 0.45f;
            pushBoxUV(verts, {-12*px, 22*px - 32*px, -12*px}, {12*px, 22*px + 32*px, 12*px},
                      0, 0, 24, 64, 24, 256, 256, pivotRotX({0, 22*px, 0}, +HALF_PI));
            pushBoxUV(verts, {-2*px, 34*px, -18*px}, {2*px, 40*px, 18*px}, 48, 0, 4, 6, 12, 256, 256);

            // Articulated 5-segment Neck + Head + Jaw + Spine crests
            float jawOpen = std::max(0.0f, std::sin(m.walkPhase * 0.45f)) * 0.32f;
            for (int n = 0; n < 5; ++n) {
                float ny = (21.0f - std::sin(n * 0.25f) * 2.5f) * px;
                float nz0 = (32.0f + n * 8.0f) * px;
                float nz1 = nz0 + 8.0f * px;
                pushBoxUV(verts, {-5*px, ny - 5*px, nz0}, {5*px, ny + 5*px, nz1}, 192, 104, 10, 10, 10, 256, 256);
                pushBoxUV(verts, {-1*px, ny + 5*px, nz0 + 2*px}, {1*px, ny + 9*px, nz1 - 2*px}, 48, 0, 2, 4, 6, 256, 256);
            }
            float hz = 72.0f * px;
            pushBoxUV(verts, {-8*px, 13*px, hz}, {8*px, 29*px, hz + 16*px}, 112, 30, 16, 16, 16, 256, 256);
            pushBoxUV(verts, {-5*px, 29*px, hz + 3*px}, {-3*px, 33*px, hz + 9*px}, 0, 0, 2, 4, 6, 256, 256);
            pushBoxUV(verts, {3*px, 29*px, hz + 3*px}, {5*px, 33*px, hz + 9*px}, 0, 0, 2, 4, 6, 256, 256);
            pushBoxUV(verts, {-6*px, 17*px, hz + 16*px}, {6*px, 22*px, hz + 30*px}, 176, 44, 12, 5, 16, 256, 256);
            pushBoxUV(verts, {-6*px, 12*px, hz + 16*px}, {6*px, 16*px, hz + 29*px}, 176, 65, 12, 4, 16, 256, 256,
                      pivotRotX({0, 16*px, hz + 16*px}, jawOpen));

            // Articulated 10-segment sinuous Tail (-Z)
            for (int seg = 0; seg < 10; ++seg) {
                float sYaw = std::sin(m.walkPhase * 0.55f - seg * 0.42f) * (2.5f + seg * 0.45f) * px;
                float sY = std::cos(m.walkPhase * 0.55f - seg * 0.35f) * 1.8f * px;
                float z0 = (-32.0f - (seg + 1) * 9.0f) * px;
                float z1 = (-32.0f - seg * 9.0f) * px;
                pushBoxUV(verts, {-4.5f*px + sYaw, 17*px + sY, z0}, {4.5f*px + sYaw, 26*px + sY, z1}, 192, 104, 10, 10, 10, 256, 256);
                pushBoxUV(verts, {-1*px + sYaw, 26*px + sY, z0 + 2*px}, {1*px + sYaw, 29.5f*px + sY, z1 - 2*px}, 48, 0, 2, 4, 6, 256, 256);
            }

            // Tucked front & rear legs
            for (int side = -1; side <= 1; side += 2) {
                float lx = side * 12.0f * px;
                pushBoxUV(verts, {lx - 4*px, 6*px, 10*px}, {lx + 4*px, 18*px, 18*px}, 112, 104, 8, 12, 8, 256, 256, pivotRotX({lx, 18*px, 14*px}, 0.65f));
                pushBoxUV(verts, {lx - 6*px, 2*px, -24*px}, {lx + 6*px, 18*px, -12*px}, 0, 0, 12, 16, 12, 256, 256, pivotRotX({lx, 18*px, -18*px}, 0.75f));
            }

            // Wing Bones & Membranes
            auto addWingSkin = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d,
                                   float u0, float v0, float u1, float v1, const glm::mat4& xf) {
                auto emitW = [&](const glm::vec3& p, float u, float v) {
                    glm::vec3 tp = glm::vec3(xf * glm::vec4(p, 1.0f));
                    verts.push_back(tp.x); verts.push_back(tp.y); verts.push_back(tp.z);
                    verts.push_back(u); verts.push_back(v);
                    verts.push_back(0.92f);
                };
                emitW(a, u0, v0); emitW(b, u0, v1); emitW(c, u1, v1);
                emitW(a, u0, v0); emitW(c, u1, v1); emitW(d, u1, v0);
            };
            for (int side = -1; side <= 1; side += 2) {
                float s = static_cast<float>(side);
                glm::vec3 sh(12*px * s, 26*px, 12*px);
                glm::mat4 innerXf = pivotRotZ(sh, wingFlap * s);
                glm::vec3 elbow = sh + glm::vec3(48*px * s, 0.0f, 0.0f);
                glm::mat4 outerXf = innerXf * pivotRotZ(elbow, outerFlap * s);

                float bx0 = (s > 0) ? 12*px : -60*px;
                float bx1 = (s > 0) ? 60*px : -12*px;
                pushBoxUV(verts, {bx0, 24*px, 10*px}, {bx1, 28*px, 14*px}, 112, 88, 56, 4, 4, 256, 256, innerXf);
                addWingSkin({12*px*s, 26*px, 12*px}, {12*px*s, 26*px, -32*px},
                            {60*px*s, 26*px, -32*px}, {60*px*s, 26*px, 12*px},
                            0.0f, 88.0f/256.0f, 56.0f/256.0f, 144.0f/256.0f, innerXf);

                float ox0 = (s > 0) ? 60*px : -108*px;
                float ox1 = (s > 0) ? 108*px : -60*px;
                pushBoxUV(verts, {ox0, 24.5f*px, 10.5f*px}, {ox1, 27.5f*px, 13.5f*px}, 112, 136, 56, 2, 2, 256, 256, outerXf);
                addWingSkin({60*px*s, 26*px, 12*px}, {60*px*s, 26*px, -32*px},
                            {108*px*s, 26*px, -28*px}, {108*px*s, 26*px, 12*px},
                            0.0f, 144.0f/256.0f, 56.0f/256.0f, 200.0f/256.0f, outerXf);
            }
            renderBoxMob(verts, dragonTex_, mvp, tint);
            if (dragonEyesTex_.valid()) {
                verts.clear();
                pushBoxUV(verts, {-8.03f*px, 12.97f*px, hz - 0.03f*px}, {8.03f*px, 29.03f*px, hz + 16.03f*px}, 112, 30, 16, 16, 16, 256, 256);
                renderBoxMob(verts, dragonEyesTex_, mvp, glm::vec4(1.4f, 1.4f, 1.4f, 1.0f));
            }
        } else {
            // Humanoids: Zombie / Skeleton / WitherSkeleton
            bool skel = (m.type == MobType::Skeleton || m.type == MobType::WitherSkeleton);
            bool wither = (m.type == MobType::WitherSkeleton);
            if (skel) glDisable(GL_CULL_FACE);
            else glEnable(GL_CULL_FACE);
            int tw = 64, th = skel ? 32 : 64;
            int limbW = skel ? 2 : 4;
            glm::mat4 headXf = makeHeadXf({0, 24*px, 0}, m.headYawRel, m.headPitch);
            pushBoxUV(verts, {-4*px, 12*px, -2*px}, {4*px, 24*px, 2*px}, 16, 16, 8, 12, 4, tw, th);
            pushBoxUV(verts, {-4*px, 24*px, -4*px}, {4*px, 32*px, 4*px}, 0, 0, 8, 8, 8, tw, th, headXf);
            pushBoxUV(verts, {-limbW*px, 0, -limbW*0.5f*px}, {0, 12*px, limbW*0.5f*px}, 0, 16, limbW, 12, limbW, tw, th, pivotRotX({0, 12*px, 0}, legSw));
            pushBoxUV(verts, {0, 0, -limbW*0.5f*px}, {limbW*px, 12*px, limbW*0.5f*px}, 0, 16, limbW, 12, limbW, tw, th, pivotRotX({0, 12*px, 0}, -legSw));
            float mobSw = std::sin(m.attackSwing * 3.1415927f) * 1.15f;
            float idleMobArm = std::sin(animTime * 1.5f + m.pos.x) * 0.04f;
            float armPose = (m.type == MobType::Zombie) ? (-1.45f - mobSw)
                          : (m.type == MobType::Skeleton && m.shootingTimer > 0.0f ? -1.52f : (-0.32f - mobSw));
            glm::mat4 rArmXf = pivotRotX({-(4+limbW*0.5f)*px, 22*px, 0}, armPose + legSw * 0.15f + idleMobArm);
            glm::mat4 lArmXf = pivotRotX({(4+limbW*0.5f)*px, 22*px, 0}, (m.type == MobType::Skeleton && m.shootingTimer > 0.0f ? -1.48f : armPose) - legSw * 0.15f - idleMobArm);
            pushBoxUV(verts, {-(4+limbW)*px, 12*px, -limbW*0.5f*px}, {-4*px, 24*px, limbW*0.5f*px},
                      40, 16, limbW, 12, limbW, tw, th, rArmXf);
            pushBoxUV(verts, {4*px, 12*px, -limbW*0.5f*px}, {(4+limbW)*px, 24*px, limbW*0.5f*px},
                      40, 16, limbW, 12, limbW, tw, th, lArmXf);
            const Texture2D& hTex = wither ? witherSkeletonTex_ : (skel ? skeletonTex_ : zombieTex_);
            renderBoxMob(verts, hTex, mvp, tint);

            if (m.type == MobType::Skeleton) {
                ItemStack skelBow{"bow", 1};
                glm::mat4 wristM = model * rArmXf * glm::translate(glm::mat4(1.0f), {-(4 + limbW * 0.5f) * px, 13.0f * px, 0.0f});
                drawHeldItem3D(skelBow, blocks, atlas, biomes, world.getBiome(bx, bz), wristM, vp,
                               false, true, (m.shootingTimer > 0.0f) ? 0.85f : 0.0f, 0.0f, tint);
            } else if (wither) {
                ItemStack wSw{"stone_sword", 1};
                glm::mat4 wristM = model * rArmXf * glm::translate(glm::mat4(1.0f), {-(4 + limbW * 0.5f) * px, 13.0f * px, 0.0f});
                drawHeldItem3D(wSw, blocks, atlas, biomes, world.getBiome(bx, bz), wristM, vp,
                               false, true, 0.0f, 0.0f, tint);
            }
        }
    }
    glEnable(GL_CULL_FACE);
}

const std::vector<WorldRenderer::ExtrudedVertex>& WorldRenderer::getOrBuildExtrudedItem(
    const TextureAtlas& atlas, int texLayer) const {
    auto it = extrudedItemCache_.find(texLayer);
    if (it != extrudedItemCache_.end()) return it->second;

    std::vector<ExtrudedVertex> verts;
    const auto& pxData = atlas.getLayerPixels(texLayer);
    constexpr int N = TextureAtlas::TILE_SIZE;
    constexpr float HALF_Z = 1.0f / (2.0f * static_cast<float>(N));

    auto isOpaque = [&](int x, int y) -> bool {
        if (x < 0 || x >= N || y < 0 || y >= N || pxData.size() < static_cast<size_t>(N * N * 4)) return false;
        return pxData[static_cast<size_t>((y * N + x) * 4 + 3)] >= 32;
    };

    auto pushTriQuad = [&](const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3,
                           float u0, float v0, float u1, float v1, float shade) {
        verts.push_back({p0.x, p0.y, p0.z, u0, v0, shade});
        verts.push_back({p1.x, p1.y, p1.z, u0, v1, shade});
        verts.push_back({p2.x, p2.y, p2.z, u1, v1, shade});
        verts.push_back({p0.x, p0.y, p0.z, u0, v0, shade});
        verts.push_back({p2.x, p2.y, p2.z, u1, v1, shade});
        verts.push_back({p3.x, p3.y, p3.z, u1, v0, shade});
    };

    pushTriQuad({-0.5f,  0.5f,  HALF_Z}, {-0.5f, -0.5f,  HALF_Z}, { 0.5f, -0.5f,  HALF_Z}, { 0.5f,  0.5f,  HALF_Z},
                0.0f, 0.0f, 1.0f, 1.0f, 1.00f);
    verts.push_back({ 0.5f,  0.5f, -HALF_Z, 1.0f, 0.0f, 0.90f});
    verts.push_back({ 0.5f, -0.5f, -HALF_Z, 1.0f, 1.0f, 0.90f});
    verts.push_back({-0.5f, -0.5f, -HALF_Z, 0.0f, 1.0f, 0.90f});
    verts.push_back({ 0.5f,  0.5f, -HALF_Z, 1.0f, 0.0f, 0.90f});
    verts.push_back({-0.5f, -0.5f, -HALF_Z, 0.0f, 1.0f, 0.90f});
    verts.push_back({-0.5f,  0.5f, -HALF_Z, 0.0f, 0.0f, 0.90f});

    constexpr float step = 1.0f / static_cast<float>(N);
    for (int py = 0; py < N; ++py) {
        for (int px = 0; px < N; ++px) {
            if (!isOpaque(px, py)) continue;
            float x0 = -0.5f + static_cast<float>(px) * step;
            float x1 = x0 + step;
            float y1 = 0.5f - static_cast<float>(py) * step;
            float y0 = y1 - step;
            float uc = (static_cast<float>(px) + 0.5f) * step;
            float vc = (static_cast<float>(py) + 0.5f) * step;

            auto emitEdge = [&](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d, float shade) {
                verts.push_back({a.x, a.y, a.z, uc, vc, shade});
                verts.push_back({b.x, b.y, b.z, uc, vc, shade});
                verts.push_back({c.x, c.y, c.z, uc, vc, shade});
                verts.push_back({a.x, a.y, a.z, uc, vc, shade});
                verts.push_back({c.x, c.y, c.z, uc, vc, shade});
                verts.push_back({d.x, d.y, d.z, uc, vc, shade});
            };

            if (!isOpaque(px - 1, py)) emitEdge({x0, y1, -HALF_Z}, {x0, y0, -HALF_Z}, {x0, y0, HALF_Z}, {x0, y1, HALF_Z}, 0.78f);
            if (!isOpaque(px + 1, py)) emitEdge({x1, y1, HALF_Z}, {x1, y0, HALF_Z}, {x1, y0, -HALF_Z}, {x1, y1, -HALF_Z}, 0.78f);
            if (!isOpaque(px, py - 1)) emitEdge({x0, y1, -HALF_Z}, {x0, y1, HALF_Z}, {x1, y1, HALF_Z}, {x1, y1, -HALF_Z}, 0.98f);
            if (!isOpaque(px, py + 1)) emitEdge({x0, y0, HALF_Z}, {x0, y0, -HALF_Z}, {x1, y0, -HALF_Z}, {x1, y0, HALF_Z}, 0.58f);
        }
    }

    auto [insIt, _] = extrudedItemCache_.emplace(texLayer, std::move(verts));
    return insIt->second;
}

void WorldRenderer::drawExtrudedItem(const TextureAtlas& atlas, int texLayer,
                                     const glm::mat4& mvp, const glm::vec3& tint) const {
    const auto& cached = getOrBuildExtrudedItem(atlas, texLayer);
    if (cached.empty()) return;

    std::vector<float> v;
    v.reserve(cached.size() * 10);
    for (const auto& ev : cached) {
        v.push_back(ev.x);
        v.push_back(ev.y);
        v.push_back(ev.z);
        v.push_back(ev.u);
        v.push_back(ev.v);
        v.push_back(static_cast<float>(texLayer));
        v.push_back(tint.r * ev.shade);
        v.push_back(tint.g * ev.shade);
        v.push_back(tint.b * ev.shade);
        v.push_back(1.0f);
    }

    atlas.bind(0);
    atlasBoxShader_.use();
    atlasBoxShader_.setInt("uAtlas", 0);
    atlasBoxShader_.setInt("uAtlas2", 1);
    atlasBoxShader_.setInt("uAtlasSplit", atlas.splitLayer());
    atlasBoxShader_.setMat4("uMVP", mvp);
    glEnable(GL_CULL_FACE);
    glBindVertexArray(atlasDynVao_);
    glBindBuffer(GL_ARRAY_BUFFER, atlasDynVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(cached.size()));
    glBindVertexArray(0);
}

void WorldRenderer::drawBakedBlockModel(const BlockDef& bdef, uint8_t meta, const TextureAtlas& atlas, const BiomeRegistry& biomes,
                                        BiomeID biome, const glm::mat4& mvp, const glm::vec4& tint, bool centered) const {
    const auto& model = bdef.getModel(meta);
    if (model.quads.empty()) return;

    glm::vec3 biomeTint(1.0f);
    if (bdef.tint == TintType::Grass) biomeTint = biomes.get(biome).grassColor;
    else if (bdef.tint == TintType::Foliage) biomeTint = biomes.get(biome).foliageColor;
    else if (bdef.tint == TintType::Spruce) biomeTint = glm::vec3(0.38f, 0.60f, 0.38f);
    else if (bdef.tint == TintType::Birch) biomeTint = glm::vec3(0.50f, 0.68f, 0.33f);
    else if (bdef.tint == TintType::Water) biomeTint = biomes.get(biome).waterColor;

    auto dirShade = [](FaceDir d) -> float {
        switch (d) {
            case FaceDir::Up:    return 1.00f;
            case FaceDir::North:
            case FaceDir::South: return 0.85f;
            case FaceDir::West:
            case FaceDir::East:  return 0.72f;
            case FaceDir::Down:  return 0.55f;
            default:             return 0.90f;
        }
    };

    std::vector<float> v;
    v.reserve(model.quads.size() * 6 * 10);
    glm::vec3 centerOff = centered ? glm::vec3(0.5f) : glm::vec3(0.5f, 0.0f, 0.5f);
    for (const auto& q : model.quads) {
        glm::vec3 qTint = (q.tintIndex >= 0) ? biomeTint : glm::vec3(1.0f);
        float shade = (bdef.lightEmit > 0 || !q.shade) ? 1.0f : dirShade(q.shadeDir);

        auto push = [&](int idx) {
            glm::vec3 p = (q.pos[idx] - centerOff);
            v.push_back(p.x); v.push_back(p.y); v.push_back(p.z);
            v.push_back(q.uv[idx].x); v.push_back(q.uv[idx].y);
            v.push_back(static_cast<float>(q.textureLayer));
            v.push_back(tint.r * qTint.r * shade);
            v.push_back(tint.g * qTint.g * shade);
            v.push_back(tint.b * qTint.b * shade);
            v.push_back(tint.a);
        };
        push(0); push(1); push(2);
        push(0); push(2); push(3);
    }

    glDepthFunc(GL_LEQUAL);
    atlas.bind(0);
    atlasBoxShader_.use();
    atlasBoxShader_.setInt("uAtlas", 0);
    atlasBoxShader_.setInt("uAtlas2", 1);
    atlasBoxShader_.setInt("uAtlasSplit", atlas.splitLayer());
    atlasBoxShader_.setMat4("uMVP", mvp);
    glBindVertexArray(atlasDynVao_);
    glBindBuffer(GL_ARRAY_BUFFER, atlasDynVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(v.size() / 10));
    glBindVertexArray(0);
    glDepthFunc(GL_LESS);
}

void WorldRenderer::drawDropsAndEntities(const EntityManager& entities, const BlockRegistry& blocks,
                                         const TextureAtlas& atlas, const BiomeRegistry& biomes, const World& world,
                                         const glm::mat4& view, const glm::mat4& vp, const glm::vec3& daylightColor, float animTime) {
    glm::vec3 minAmb(0.12f);
    if (world.dimension() == DimensionID::Nether) minAmb = glm::vec3(0.30f, 0.18f, 0.16f);
    else if (world.dimension() == DimensionID::End) minAmb = glm::vec3(0.34f, 0.28f, 0.40f);

    auto sampleLit = [&](const glm::vec3& p) {
        int bx = static_cast<int>(std::floor(p.x));
        int by = static_cast<int>(std::floor(p.y + 0.2f));
        int bz = static_cast<int>(std::floor(p.z));
        float sky = world.getSkyLight(bx, by, bz) / 15.0f;
        float blk = world.getBlockLight(bx, by, bz) / 15.0f;
        return glm::max(glm::max(daylightColor * sky, glm::vec3(1.0f, 0.85f, 0.6f) * blk), minAmb);
    };

    // 1. Dropped Items
    for (const auto& d : entities.drops) {
        const ItemDef* idef = blocks.findItem(d.itemId);
        int layer = idef ? idef->texLayer : 0;
        bool is3DBlock = (idef && idef->placesBlock != Blocks::Air && !blocks.get(idef->placesBlock).useFlatItemIcon);

        int bx = static_cast<int>(std::floor(d.pos.x));
        int bz = static_cast<int>(std::floor(d.pos.z));
        glm::vec3 lit = sampleLit(d.pos);
        BiomeID b = world.getBiome(bx, bz);

        if (d.itemId == "shield" && shieldTex_.valid()) {
            float bob = std::sin(animTime * 3.0f + d.pos.x) * 0.08f + 0.25f;
            glm::mat4 m = glm::translate(glm::mat4(1.0f), d.pos + glm::vec3(0.0f, bob, 0.0f)) *
                          glm::rotate(glm::mat4(1.0f), animTime * 1.8f + d.pos.z, glm::vec3(0, 1, 0)) *
                          glm::scale(glm::mat4(1.0f), glm::vec3(0.45f));
            mobVertScratch_.clear();
            constexpr float spx = 1.0f / 16.0f;
            pushBoxUV(mobVertScratch_, {-6*spx, -11*spx, -1*spx}, {6*spx, 11*spx, 0}, 0, 0, 12, 22, 1, 64, 64);
            pushBoxUV(mobVertScratch_, {-1*spx, -3*spx, -6*spx}, {1*spx, 3*spx, 0}, 26, 0, 2, 6, 6, 64, 64);
            renderBoxMob(mobVertScratch_, shieldTex_, vp * m, glm::vec4(lit, 1.0f));
        } else if (is3DBlock) {
            float bob = std::sin(animTime * 3.0f + d.pos.x) * 0.08f + 0.20f;
            glm::mat4 m = glm::translate(glm::mat4(1.0f), d.pos + glm::vec3(0.0f, bob, 0.0f)) *
                          glm::rotate(glm::mat4(1.0f), animTime * 1.8f + d.pos.z, glm::vec3(0, 1, 0)) *
                          glm::scale(glm::mat4(1.0f), glm::vec3(0.28f));
            drawBakedBlockModel(blocks.get(idef->placesBlock), 0, atlas, biomes, b, vp * m, glm::vec4(lit, 1.0f));
        } else {
            float bob = std::sin(animTime * 3.0f + d.pos.x) * 0.08f + 0.24f;
            glm::mat4 m = glm::translate(glm::mat4(1.0f), d.pos + glm::vec3(0.0f, bob, 0.0f)) *
                          glm::rotate(glm::mat4(1.0f), animTime * 1.8f + d.pos.z, glm::vec3(0, 1, 0)) *
                          glm::scale(glm::mat4(1.0f), glm::vec3(0.42f));
            glm::vec3 itemTint(1.0f);
            if (idef && idef->placesBlock != Blocks::Air) {
                const auto& bi = biomes.get(b);
                itemTint = resolveBlockTint(blocks.get(idef->placesBlock).tint, bi.grassColor, bi.foliageColor, bi.waterColor);
            }
            drawExtrudedItem(atlas, layer, vp * m, lit * itemTint);
        }
    }

    // 2. Primed TNT
    for (const auto& t : entities.tnts) {
        bool flash = static_cast<int>(t.fuse * 6.0f) % 2 == 0;
        glm::vec4 tint = flash ? glm::vec4(2.2f, 2.2f, 2.2f, 1.0f) : glm::vec4(1.0f);
        float swell = (t.fuse < 0.25f) ? (1.0f + (0.25f - t.fuse) * 1.2f) : 1.0f;
        glm::mat4 m = glm::translate(glm::mat4(1.0f), t.pos + glm::vec3(0.0f, 0.5f, 0.0f)) *
                      glm::scale(glm::mat4(1.0f), glm::vec3(swell));
        drawBakedBlockModel(blocks.get(Blocks::TNT), 0, atlas, biomes, BiomeID::Plains, vp * m, tint);
    }

    // 3. Falling Blocks (Sand, Gravel, Anvils)
    for (const auto& fb : entities.fallingBlocks) {
        int bx = static_cast<int>(std::floor(fb.pos.x));
        int bz = static_cast<int>(std::floor(fb.pos.z));
        glm::vec3 lit = sampleLit(fb.pos);
        glm::mat4 m = glm::translate(glm::mat4(1.0f), fb.pos);
        drawBakedBlockModel(blocks.get(fb.blockId), fb.meta, atlas, biomes, world.getBiome(bx, bz), vp * m, glm::vec4(lit, 1.0f), false);
    }

    // 4. Projectiles (3D Arrows, Fireballs, Ender Pearls, Snowballs, Eggs)
    for (const auto& pr : entities.projectiles) {
        glm::vec3 lit = sampleLit(pr.pos);
        if (pr.type == ProjectileType::Arrow && arrowTex_.valid()) {
            glm::mat4 m = glm::translate(glm::mat4(1.0f), pr.pos) *
                          glm::rotate(glm::mat4(1.0f), glm::radians(pr.yaw - 90.0f), {0, 1, 0}) *
                          glm::rotate(glm::mat4(1.0f), glm::radians(pr.pitch), {0, 0, 1}) *
                          glm::scale(glm::mat4(1.0f), glm::vec3(0.056f));
            mobVertScratch_.clear();
            auto pushArrowQuad = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, glm::vec3 d,
                                     float u0, float v0, float u1, float v1) {
                auto emit = [&](const glm::vec3& pt, float u, float v) {
                    mobVertScratch_.push_back(pt.x); mobVertScratch_.push_back(pt.y); mobVertScratch_.push_back(pt.z);
                    mobVertScratch_.push_back(u); mobVertScratch_.push_back(v);
                    mobVertScratch_.push_back(1.0f);
                };
                emit(a, u0, v0); emit(b, u0, v1); emit(c, u1, v1);
                emit(a, u0, v0); emit(c, u1, v1); emit(d, u1, v0);
            };
            // Crossed shaft planes along X (-8..8)
            pushArrowQuad({-8, 2.5f, 0}, {-8, -2.5f, 0}, {8, -2.5f, 0}, {8, 2.5f, 0}, 0, 0, 16.0f/32.0f, 5.0f/32.0f);
            pushArrowQuad({-8, 0, 2.5f}, {-8, 0, -2.5f}, {8, 0, -2.5f}, {8, 0, 2.5f}, 0, 0, 16.0f/32.0f, 5.0f/32.0f);
            // Fletching back cross
            pushArrowQuad({-7, 2.5f, 2.5f}, {-7, -2.5f, 2.5f}, {-7, -2.5f, -2.5f}, {-7, 2.5f, -2.5f}, 0, 5.0f/32.0f, 5.0f/32.0f, 10.0f/32.0f);
            glDisable(GL_CULL_FACE);
            renderBoxMob(mobVertScratch_, arrowTex_, vp * m, glm::vec4(lit, 1.0f));
            glEnable(GL_CULL_FACE);
        } else {
            std::string iid = "ender_pearl";
            float sc = 0.36f;
            glm::vec3 tintC = lit;
            if (pr.type == ProjectileType::Snowball) iid = "snowball";
            else if (pr.type == ProjectileType::Egg) iid = "egg";
            else if (pr.type == ProjectileType::GhastFireball || pr.type == ProjectileType::BlazeFireball) {
                iid = "fire_charge";
                sc = (pr.type == ProjectileType::GhastFireball) ? 0.85f : 0.42f;
                tintC = glm::vec3(1.2f);
            }
            if (const ItemDef* idf = blocks.findItem(iid)) {
                glm::mat4 m = glm::translate(glm::mat4(1.0f), pr.pos) *
                              glm::rotate(glm::mat4(1.0f), animTime * 7.0f, {0, 1, 0}) *
                              glm::scale(glm::mat4(1.0f), glm::vec3(sc));
                drawExtrudedItem(atlas, idf->texLayer, vp * m, tintC);
            }
        }
    }

    // 5. End Crystals + Healing Beams to Ender Dragon!
    if (!entities.endCrystals.empty() && endCrystalTex_.valid()) {
        constexpr float px = 1.0f / 16.0f;
        const Mob* dragon = entities.findEnderDragon();
        for (const auto& ec : entities.endCrystals) {
            // Bedrock base
            mobVertScratch_.clear();
            pushBoxUV(mobVertScratch_, {-6*px, 0, -6*px}, {6*px, 4*px, 6*px}, 0, 16, 12, 4, 12, 64, 32);
            renderBoxMob(mobVertScratch_, endCrystalTex_, vp * glm::translate(glm::mat4(1.0f), ec.pos), glm::vec4(1.0f));

            float bobY = 0.85f + std::sin(ec.phase) * 0.22f;
            glm::vec3 cPos = ec.pos + glm::vec3(0.0f, bobY, 0.0f);

            // Inner glowing purple core
            mobVertScratch_.clear();
            pushBoxUV(mobVertScratch_, {-4*px, -4*px, -4*px}, {4*px, 4*px, 4*px}, 32, 0, 8, 8, 8, 64, 32);
            glm::mat4 coreM = glm::translate(glm::mat4(1.0f), cPos) *
                              glm::rotate(glm::mat4(1.0f), ec.phase * 1.4f, {0, 1, 0}) *
                              glm::rotate(glm::mat4(1.0f), 0.78f, {1, 0, 1}) *
                              glm::scale(glm::mat4(1.0f), glm::vec3(0.88f));
            renderBoxMob(mobVertScratch_, endCrystalTex_, vp * coreM, glm::vec4(1.25f));

            // Dual counter-rotating translucent crystal frames
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
            glDisable(GL_CULL_FACE);
            mobVertScratch_.clear();
            pushBoxUV(mobVertScratch_, {-4*px, -4*px, -4*px}, {4*px, 4*px, 4*px}, 0, 0, 8, 8, 8, 64, 32);
            glm::mat4 g1 = glm::translate(glm::mat4(1.0f), cPos) *
                           glm::rotate(glm::mat4(1.0f), ec.phase * 1.1f, {0, 1, 0}) *
                           glm::rotate(glm::mat4(1.0f), ec.phase * 0.6f, {1, 0, 0}) *
                           glm::scale(glm::mat4(1.0f), glm::vec3(1.32f));
            renderBoxMob(mobVertScratch_, endCrystalTex_, vp * g1, glm::vec4(1.0f, 0.9f, 1.0f, 0.82f));
            glm::mat4 g2 = glm::translate(glm::mat4(1.0f), cPos) *
                           glm::rotate(glm::mat4(1.0f), -ec.phase * 0.85f, {0, 1, 0}) *
                           glm::rotate(glm::mat4(1.0f), 0.65f, {0, 0, 1}) *
                           glm::scale(glm::mat4(1.0f), glm::vec3(1.56f));
            renderBoxMob(mobVertScratch_, endCrystalTex_, vp * g2, glm::vec4(1.0f, 0.9f, 1.0f, 0.76f));

            // Healing beam to Ender Dragon when within 32m
            if (dragon && endCrystalBeamTex_.valid()) {
                float distD = glm::length(dragon->pos - ec.pos);
                if (distD < 32.0f) {
                    glm::vec3 target = dragon->pos + glm::vec3(0.0f, 1.2f, 0.0f);
                    glm::vec3 d = target - cPos;
                    glm::vec3 up(0, 1, 0);
                    glm::vec3 side = glm::normalize(glm::cross(d, up) + glm::vec3(0.001f, 0.0f, 0.0f)) * 0.35f;
                    glm::vec3 perp = glm::normalize(glm::cross(d, side)) * 0.35f;
                    mobVertScratch_.clear();
                    float vScroll = -animTime * 2.5f;
                    auto emitB = [&](const glm::vec3& p, float u, float v) {
                        mobVertScratch_.push_back(p.x); mobVertScratch_.push_back(p.y); mobVertScratch_.push_back(p.z);
                        mobVertScratch_.push_back(u); mobVertScratch_.push_back(v);
                        mobVertScratch_.push_back(1.0f);
                    };
                    auto beamRibbon = [&](const glm::vec3& off) {
                        emitB(cPos - off, 0.0f, vScroll);
                        emitB(target - off, 0.0f, vScroll + distD * 0.4f);
                        emitB(target + off, 1.0f, vScroll + distD * 0.4f);
                        emitB(cPos - off, 0.0f, vScroll);
                        emitB(target + off, 1.0f, vScroll + distD * 0.4f);
                        emitB(cPos + off, 1.0f, vScroll);
                    };
                    beamRibbon(side);
                    beamRibbon(perp);
                    renderBoxMob(mobVertScratch_, endCrystalBeamTex_, vp, glm::vec4(1.3f, 0.8f, 1.4f, 0.88f));
                }
            }
            glEnable(GL_CULL_FACE);
            glDepthMask(GL_TRUE);
            glDisable(GL_BLEND);
        }
    }

    // 6. Physical Glowing Experience Orbs (4x4 mojmap sheet)
    if (!entities.expOrbs.empty() && xpOrbTex_.valid()) {
        glm::vec3 camRight(view[0][0], view[1][0], view[2][0]);
        glm::vec3 camUp(view[0][1], view[1][1], view[2][1]);
        static constexpr int kThresholds[10] = {3, 7, 17, 37, 73, 149, 307, 617, 1237, 2477};
        mobVertScratch_.clear();
        for (const auto& orb : entities.expOrbs) {
            int idx = 0;
            while (idx < 10 && orb.xpValue >= kThresholds[idx]) ++idx;
            float u0 = static_cast<float>(idx % 4) * 0.25f;
            float v0 = static_cast<float>(idx / 4) * 0.25f;
            float u1 = u0 + 0.25f;
            float v1 = v0 + 0.25f;
            float sz = (idx >= 5) ? 0.28f : ((idx >= 2) ? 0.23f : 0.18f);
            glm::vec3 c = orb.pos + glm::vec3(0.0f, 0.14f + std::sin(animTime * 4.5f + orb.pos.x) * 0.04f, 0.0f);
            glm::vec3 r = camRight * sz;
            glm::vec3 u = camUp * sz;
            glm::vec3 p0 = c - r + u, p1 = c - r - u, p2 = c + r - u, p3 = c + r + u;
            auto emitO = [&](const glm::vec3& pt, float uu, float vv) {
                mobVertScratch_.push_back(pt.x); mobVertScratch_.push_back(pt.y); mobVertScratch_.push_back(pt.z);
                mobVertScratch_.push_back(uu); mobVertScratch_.push_back(vv);
                mobVertScratch_.push_back(1.0f);
            };
            emitO(p0, u0, v0); emitO(p1, u0, v1); emitO(p2, u1, v1);
            emitO(p0, u0, v0); emitO(p2, u1, v1); emitO(p3, u1, v0);
        }
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDisable(GL_CULL_FACE);
        float pulseR = 0.65f + 0.35f * std::sin(animTime * 6.5f);
        float pulseB = 0.25f + 0.25f * std::cos(animTime * 4.2f);
        renderBoxMob(mobVertScratch_, xpOrbTex_, vp, glm::vec4(pulseR, 1.0f, pulseB, 0.96f));
        glEnable(GL_CULL_FACE);
        glDisable(GL_BLEND);
    }
}

void WorldRenderer::drawEndPortals(const std::vector<const Chunk*>& visibleChunks, const glm::vec3& camPos,
                                   const glm::mat4& vp, float animTime, const glm::vec3& fogColor,
                                   float fogStart, float fogEnd) {
    if (!endPortalTex_.valid() || !endSkyTex_.valid()) return;

    std::vector<float> verts;
    for (const Chunk* c : visibleChunks) {
        for (const glm::ivec3& bp : c->endPortalBlocks) {
            float x0 = static_cast<float>(bp.x), x1 = x0 + 1.0f;
            float z0 = static_cast<float>(bp.z), z1 = z0 + 1.0f;
            float yTop = static_cast<float>(bp.y) + 0.75f;
            float yBot = static_cast<float>(bp.y) + 0.25f;
            auto emit = [&](float x, float y, float z) {
                verts.push_back(x); verts.push_back(y); verts.push_back(z);
                verts.push_back(0.0f); verts.push_back(0.0f); verts.push_back(1.0f);
            };
            emit(x0, yTop, z0); emit(x0, yTop, z1); emit(x1, yTop, z1);
            emit(x0, yTop, z0); emit(x1, yTop, z1); emit(x1, yTop, z0);
            emit(x0, yBot, z1); emit(x0, yBot, z0); emit(x1, yBot, z0);
            emit(x0, yBot, z1); emit(x1, yBot, z0); emit(x1, yBot, z1);
        }
    }
    if (verts.empty()) return;

    glDisable(GL_CULL_FACE);
    endPortalShader_.use();
    endPortalShader_.setMat4("uMVP", vp);
    endPortalShader_.setVec3("uCamPos", camPos);
    endPortalShader_.setFloat("uTime", animTime);
    endPortalShader_.setVec3("uFogColor", fogColor);
    endPortalShader_.setFloat("uFogStart", fogStart);
    endPortalShader_.setFloat("uFogEnd", fogEnd);
    endPortalShader_.setInt("uEndSky", 0);
    endPortalShader_.setInt("uEndPortal", 1);
    endSkyTex_.bind(0);
    endPortalTex_.bind(1);

    glBindVertexArray(dynVao_);
    glBindBuffer(GL_ARRAY_BUFFER, dynVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size() / 6));
    glBindVertexArray(0);
    glEnable(GL_CULL_FACE);
}

void WorldRenderer::drawParticles(const EntityManager& entities, const BlockRegistry& blocks, const TextureAtlas& atlas,
                                  const glm::mat4& view, const glm::mat4& vp, const glm::vec3& daylightColor) {
    if (entities.particles.empty()) return;

    glm::vec3 right(view[0][0], view[1][0], view[2][0]);
    glm::vec3 up(view[0][1], view[1][1], view[2][1]);

    std::vector<float> verts;
    verts.reserve(entities.particles.size() * 6 * 10);

    for (const auto& p : entities.particles) {
        float hs = p.size * 0.5f;
        glm::vec3 r = right * hs;
        glm::vec3 u = up * hs;
        glm::vec3 p0 = p.pos - r + u;
        glm::vec3 p1 = p.pos - r - u;
        glm::vec3 p2 = p.pos + r - u;
        glm::vec3 p3 = p.pos + r + u;
        float alpha = std::clamp(p.life / p.maxLife, 0.0f, 1.0f) * p.color.a;

        int texLayer = p.texLayer;
        if (p.isExplosion) {
            float progress = 1.0f - std::clamp(p.life / std::max(0.001f, p.maxLife), 0.0f, 1.0f);
            int frame = std::clamp(static_cast<int>(progress * 16.0f), 0, 15);
            int explLayer = blocks.explosionStageLayers()[static_cast<size_t>(frame)];
            if (explLayer > 0) texLayer = explLayer;
        }
        glm::vec3 lit = p.fullBright ? glm::vec3(1.0f) : glm::max(daylightColor, glm::vec3(0.28f));

        auto push = [&](const glm::vec3& pt, float uu, float vv) {
            verts.push_back(pt.x); verts.push_back(pt.y); verts.push_back(pt.z);
            verts.push_back(uu); verts.push_back(vv);
            verts.push_back(static_cast<float>(texLayer));
            verts.push_back(p.color.r * lit.r); verts.push_back(p.color.g * lit.g);
            verts.push_back(p.color.b * lit.b); verts.push_back(alpha);
        };
        push(p0, p.uvMin.x, p.uvMin.y);
        push(p1, p.uvMin.x, p.uvMax.y);
        push(p2, p.uvMax.x, p.uvMax.y);
        push(p0, p.uvMin.x, p.uvMin.y);
        push(p2, p.uvMax.x, p.uvMax.y);
        push(p3, p.uvMax.x, p.uvMin.y);
    }

    atlas.bind(0);
    atlasBoxShader_.use();
    atlasBoxShader_.setInt("uAtlas", 0);
    atlasBoxShader_.setInt("uAtlas2", 1);
    atlasBoxShader_.setInt("uAtlasSplit", atlas.splitLayer());
    atlasBoxShader_.setMat4("uMVP", vp);

    glBindVertexArray(atlasDynVao_);
    glBindBuffer(GL_ARRAY_BUFFER, atlasDynVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size() / 10));
    glBindVertexArray(0);
}

void WorldRenderer::drawShieldMesh(const glm::mat4& mvp, const glm::vec4& tint) {
    if (!shieldTex_.valid()) return;
    mobVertScratch_.clear();
    constexpr float spx = 1.0f / 16.0f;
    pushBoxUV(mobVertScratch_, {-6.0f * spx, -11.0f * spx, -0.75f * spx}, {6.0f * spx, 11.0f * spx, 0.75f * spx},
              0, 0, 12, 22, 1, 64, 64);
    pushBoxUV(mobVertScratch_, {-1.0f * spx, -3.0f * spx, -6.75f * spx}, {1.0f * spx, 3.0f * spx, -0.75f * spx},
              26, 0, 2, 6, 6, 64, 64);
    renderBoxMob(mobVertScratch_, shieldTex_, mvp, tint);
}

void WorldRenderer::drawHeldItem3D(const ItemStack& stack, const BlockRegistry& blocks, const TextureAtlas& atlas,
                                   const BiomeRegistry& biomes, BiomeID biome, const glm::mat4& attachMat,
                                   const glm::mat4& vp, bool firstPerson, bool rightHand, float bowPull, float blockAnim,
                                   const glm::vec4& lightTint) {
    if (stack.empty()) return;
    const ItemDef* def = blocks.findItem(stack.itemId);
    if (!def) return;

    ItemDisplayProfile prof;
    if (modelLoader_) prof = modelLoader_->getItemDisplayProfile(stack.itemId);
    ItemHeldStyle style = prof.style;
    if (stack.itemId == "shield") style = ItemHeldStyle::Shield;
    else if (def->placesBlock != Blocks::Air && !blocks.get(def->placesBlock).useFlatItemIcon) style = ItemHeldStyle::Block;

    if (!firstPerson && style == ItemHeldStyle::Shield && shieldTex_.valid()) {
        constexpr float px = 1.0f / 16.0f;
        float raise = blockAnim;
        glm::mat4 sm = attachMat *
                       glm::translate(glm::mat4(1.0f), {
                           rightHand ? (-1.5f + raise * 3.0f) * px : (1.5f - raise * 3.0f) * px,
                           (1.5f + raise * 1.4f) * px,
                           (1.2f + raise * 3.8f) * px
                       }) *
                       glm::rotate(glm::mat4(1.0f), glm::radians((rightHand ? -90.0f : 90.0f) * (1.0f - raise * 0.85f)), {0, 1, 0}) *
                       glm::scale(glm::mat4(1.0f), glm::vec3(0.62f));
        glDisable(GL_CULL_FACE);
        mobVertScratch_.clear();
        pushBoxUV(mobVertScratch_, {-6*px, -11*px, -1*px}, {6*px, 11*px, 0}, 0, 0, 12, 22, 1, 64, 64);
        pushBoxUV(mobVertScratch_, {-1*px, -3*px, -6*px}, {1*px, 3*px, 0}, 26, 0, 2, 6, 6, 64, 64);
        renderBoxMob(mobVertScratch_, shieldTex_, vp * sm, lightTint);
        return;
    }

    DisplayTransform dt = firstPerson ? prof.fpRight : prof.tpRight;
    if (!dt.present) {
        if (firstPerson) {
            if (style == ItemHeldStyle::Block) {
                dt.rotation = {0.0f, 45.0f, 0.0f};
                dt.scale = {0.40f, 0.40f, 0.40f};
            } else if (style == ItemHeldStyle::Crossbow) {
                dt.rotation = {-90.0f, 0.0f, -55.0f};
                dt.translation = {1.13f, 3.2f, 1.13f};
                dt.scale = {0.68f, 0.68f, 0.68f};
            } else {
                dt.rotation = {0.0f, -90.0f, 25.0f};
                dt.translation = {1.13f, 3.2f, 1.13f};
                dt.scale = {0.68f, 0.68f, 0.68f};
            }
        } else {
            if (style == ItemHeldStyle::Block) {
                dt.rotation = {75.0f, 45.0f, 0.0f};
                dt.translation = {0.0f, 2.5f, 0.0f};
                dt.scale = {0.375f, 0.375f, 0.375f};
            } else if (style == ItemHeldStyle::Handheld) {
                dt.rotation = {0.0f, -90.0f, 55.0f};
                dt.translation = {0.0f, 4.0f, 0.5f};
                dt.scale = {0.85f, 0.85f, 0.85f};
            } else if (style == ItemHeldStyle::Bow) {
                dt.rotation = {-80.0f, 260.0f, -40.0f};
                dt.translation = {-1.0f, -2.0f, 2.5f};
                dt.scale = {0.9f, 0.9f, 0.9f};
            } else if (style == ItemHeldStyle::Crossbow) {
                dt.rotation = {-90.0f, 0.0f, -60.0f};
                dt.translation = {2.0f, 0.1f, -3.0f};
                dt.scale = {0.9f, 0.9f, 0.9f};
            } else {
                dt.rotation = {0.0f, 0.0f, 0.0f};
                dt.translation = {0.0f, 3.0f, 1.0f};
                dt.scale = {0.55f, 0.55f, 0.55f};
            }
        }
    }

    // Mojang PoseStack order: Translate(trans/16) * Rx(rot.x) * Ry(rot.y) * Rz(rot.z) * Scale(scale)
    glm::mat4 itemDisp(1.0f);
    itemDisp = glm::translate(itemDisp, dt.translation / 16.0f);
    itemDisp = glm::rotate(itemDisp, glm::radians(dt.rotation.x), glm::vec3(1, 0, 0));
    itemDisp = glm::rotate(itemDisp, glm::radians(dt.rotation.y), glm::vec3(0, 1, 0));
    itemDisp = glm::rotate(itemDisp, glm::radians(dt.rotation.z), glm::vec3(0, 0, 1));
    itemDisp = glm::scale(itemDisp, dt.scale);

    glm::mat4 mountMat(1.0f);
    if (!firstPerson) {
        // Mojang ItemInHandLayer frame adapted from -Z entity forward to +Z entity forward (Rx(90)*Ry(180))
        mountMat = glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1, 0, 0)) *
                   glm::rotate(glm::mat4(1.0f), glm::radians(180.0f), glm::vec3(0, 1, 0));
    }

    glm::mat4 mirrorMat = rightHand ? glm::mat4(1.0f) : glm::scale(glm::mat4(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f));
    glm::mat4 finalMat = attachMat * mirrorMat * mountMat * itemDisp;

    if (!rightHand) glFrontFace(GL_CW);
    if (style == ItemHeldStyle::Block) {
        drawBakedBlockModel(blocks.get(def->placesBlock), 0, atlas, biomes, biome, vp * finalMat, lightTint);
    } else {
        int texLayer = def->texLayer;
        if (style == ItemHeldStyle::Bow && bowPull > 0.05f) {
            int st = (bowPull >= 0.90f) ? 2 : ((bowPull >= 0.45f) ? 1 : 0);
            if (blocks.bowPullLayers()[st] > 0) texLayer = blocks.bowPullLayers()[st];
        }
        glm::vec3 itemTint(1.0f);
        if (def->placesBlock != Blocks::Air) {
            const auto& bi = biomes.get(biome);
            itemTint = resolveBlockTint(blocks.get(def->placesBlock).tint, bi.grassColor, bi.foliageColor, bi.waterColor);
        }
        drawExtrudedItem(atlas, texLayer, vp * finalMat, glm::vec3(lightTint) * itemTint);
    }
    if (!rightHand) glFrontFace(GL_CCW);
}

void WorldRenderer::renderFirstPersonHand(const Player& player, const BlockRegistry& blocks, const TextureAtlas& atlas,
                                          const BiomeRegistry& biomes, BiomeID camBiome,
                                          const glm::mat4& proj, const glm::vec3& ambientLight, float animTime) {
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);

    float walkSin = std::sin(player.bobPhase);
    float walkCos2 = std::cos(player.bobPhase * 2.0f);
    float idleX = std::sin(animTime * 1.9f) * 0.0055f;
    float idleY = std::cos(animTime * 1.45f) * 0.0065f;
    float bobX = walkSin * 0.036f * player.bobAmount + idleX;
    float bobY = (walkCos2 - 1.0f) * 0.018f * player.bobAmount + idleY;
    float walkRollZ = walkSin * 1.45f * player.bobAmount;
    float walkPitchX = (1.0f - walkCos2) * 0.85f * player.bobAmount;

    float sw = player.swingTimer;
    float sw01 = (sw > 0.0001f) ? std::clamp(1.0f - sw, 0.0f, 1.0f) : 0.0f;
    float sqrtSw = std::sqrt(sw01);
    float equipY = -0.58f * player.equipOffset;

    const ItemStack& held = player.inventory.heldStack();
    const ItemDef* idef = held.empty() ? nullptr : blocks.findItem(held.itemId);

    auto drawHeldFP = [&](const ItemStack& stk, const ItemDef* def, bool rightSide, float raiseBlock) {
        if (!def) return;
        float sideSign = rightSide ? 1.0f : -1.0f;
        float useSw01 = rightSide ? sw01 : 0.0f;
        float useSqrtSw = rightSide ? sqrtSw : 0.0f;
        float atkX = sideSign * (-0.4f * std::sin(useSqrtSw * 3.1415927f));
        float atkY =  0.2f * std::sin(useSqrtSw * 6.2831855f);
        float atkZ = -0.2f * std::sin(useSw01 * 3.1415927f);
        float swSqSin = std::sin(useSw01 * useSw01 * 3.1415927f);
        float swSqrtSin = std::sin(useSqrtSw * 3.1415927f);

        float eatBobX = 0.0f, eatBobY = 0.0f, eatBobZ = 0.0f;
        float eatRotY = 0.0f, eatRotZ = 0.0f;
        if (rightSide && player.eatProgress > 0.01f) {
            float chew = std::abs(std::sin(player.eatProgress * 28.0f));
            eatBobX = -0.24f;
            eatBobY = 0.16f + chew * 0.045f;
            eatBobZ = 0.14f;
            eatRotY = 16.0f;
            eatRotZ = -12.0f;
        }

        if (stk.itemId == "shield" && shieldTex_.valid()) {
            float damp = 1.0f - raiseBlock * 0.72f;
            glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(
                              sideSign * (0.56f - raiseBlock * 0.27f) + bobX * 0.75f * damp,
                              -0.50f + raiseBlock * 0.22f + bobY * 0.75f * damp + (rightSide ? equipY : 0.0f),
                              -0.75f + raiseBlock * 0.14f + atkZ * 0.4f)) *
                          glm::rotate(glm::mat4(1.0f), glm::radians(sideSign * (-22.0f + raiseBlock * 16.0f)), glm::vec3(0, 1, 0)) *
                          glm::rotate(glm::mat4(1.0f), glm::radians(-6.0f + raiseBlock * 12.0f + walkPitchX * 0.4f * damp), glm::vec3(1, 0, 0)) *
                          glm::rotate(glm::mat4(1.0f), glm::radians(sideSign * (6.0f + raiseBlock * 10.0f) + walkRollZ * 0.4f * damp), glm::vec3(0, 0, 1)) *
                          glm::scale(glm::mat4(1.0f), glm::vec3(0.60f));
            glDisable(GL_CULL_FACE);
            drawShieldMesh(proj * m, glm::vec4(ambientLight, 1.0f));
            glEnable(GL_CULL_FACE);
            return;
        }

        float pullShiftX = 0.0f, pullShiftY = 0.0f, pullShiftZ = 0.0f, pullTiltY = 0.0f;
        if (rightSide && stk.itemId == "bow" && player.bowPull > 0.01f) {
            float p = std::clamp(player.bowPull, 0.0f, 1.0f);
            float shake = (p >= 0.90f) ? (std::sin(animTime * 52.0f) * 0.008f) : 0.0f;
            pullShiftX = -0.11f * p + shake;
            pullShiftY = 0.07f * p + shake * 0.7f;
            pullShiftZ = 0.05f * p;
            pullTiltY = -8.0f * p;
        }

        glm::mat4 armBase = glm::translate(glm::mat4(1.0f), glm::vec3(
                                sideSign * 0.56f + bobX + atkX + eatBobX + pullShiftX,
                                -0.52f + bobY + atkY + eatBobY + pullShiftY + (rightSide ? equipY : 0.0f),
                                -0.72f + atkZ + eatBobZ + pullShiftZ)) *
                            glm::rotate(glm::mat4(1.0f), glm::radians(walkRollZ * 0.65f + eatRotZ), glm::vec3(0, 0, 1)) *
                            glm::rotate(glm::mat4(1.0f), glm::radians(walkPitchX * 0.65f), glm::vec3(1, 0, 0)) *
                            glm::rotate(glm::mat4(1.0f), glm::radians(sideSign * (45.0f + swSqSin * -20.0f) + eatRotY + pullTiltY), glm::vec3(0, 1, 0)) *
                            glm::rotate(glm::mat4(1.0f), glm::radians(sideSign * swSqrtSin * -20.0f), glm::vec3(0, 0, 1)) *
                            glm::rotate(glm::mat4(1.0f), glm::radians(swSqrtSin * -80.0f), glm::vec3(1, 0, 0)) *
                            glm::rotate(glm::mat4(1.0f), glm::radians(sideSign * -45.0f), glm::vec3(0, 1, 0));

        drawHeldItem3D(stk, blocks, atlas, biomes, camBiome, armBase, proj,
                       true, rightSide, rightSide ? player.bowPull : 0.0f, raiseBlock, glm::vec4(ambientLight, 1.0f));
    };

    if (!idef) {
        float tx = -0.3f * std::sin(sqrtSw * 3.1415927f);
        float ty =  0.4f * std::sin(sqrtSw * 6.2831855f);
        float tz = -0.4f * std::sin(sw01 * 3.1415927f);
        float swingRotY = std::sin(sqrtSw * 3.1415927f) * 70.0f;
        float swingRotZ = std::sin(sw01 * sw01 * 3.1415927f) * -20.0f;

        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(
                          tx + 0.64000005f + bobX * 1.10f,
                          ty - 0.6f + bobY * 1.10f + equipY,
                          tz - 0.71999997f)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(walkRollZ), glm::vec3(0, 0, 1)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(-walkPitchX), glm::vec3(1, 0, 0)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(45.0f), glm::vec3(0, 1, 0)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(swingRotY), glm::vec3(0, 1, 0)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(swingRotZ), glm::vec3(0, 0, 1)) *
                      glm::translate(glm::mat4(1.0f), glm::vec3(-1.0f, 3.6f, 3.5f)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(120.0f), glm::vec3(0, 0, 1)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(200.0f), glm::vec3(1, 0, 0)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(-135.0f), glm::vec3(0, 1, 0)) *
                      glm::translate(glm::mat4(1.0f), glm::vec3(5.6f, 0.0f, 0.0f)) *
                      glm::translate(glm::mat4(1.0f), glm::vec3(-5.0f / 16.0f, 2.0f / 16.0f, 0.0f)) *
                      glm::rotate(glm::mat4(1.0f), 0.1f, glm::vec3(0, 0, 1)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(180.0f), glm::vec3(1, 0, 0));

        mobVertScratch_.clear();
        constexpr float apx = 1.0f / 16.0f;
        pushBoxUV(mobVertScratch_, {-3*apx, -10*apx, -2*apx}, {1*apx, 2*apx, 2*apx}, 40, 16, 4, 12, 4, 64, 64);
        pushBoxUV(mobVertScratch_, {-3.25f*apx, -10.25f*apx, -2.25f*apx}, {1.25f*apx, 2.25f*apx, 2.25f*apx}, 40, 32, 4, 12, 4, 64, 64);
        renderBoxMob(mobVertScratch_, steveTex_, proj * m, glm::vec4(ambientLight, 1.0f));
    } else {
        float raise = (held.itemId == "shield") ? player.blockAnim : 0.0f;
        drawHeldFP(held, idef, true, raise);
    }

    if (!player.inventory.offhand.empty()) {
        const ItemDef* offDef = blocks.findItem(player.inventory.offhand.itemId);
        float raise = (player.inventory.offhand.itemId == "shield") ? player.blockAnim : 0.0f;
        drawHeldFP(player.inventory.offhand, offDef, false, raise);
    }
}

void WorldRenderer::drawHumanoidModel(const HumanoidPose& pose, const BlockRegistry* blocks, const TextureAtlas* atlas,
                                      const BiomeRegistry* biomes, BiomeID biome, const glm::mat4& vp,
                                      const glm::vec4& lightTint) {
    if (!steveTex_.valid()) return;
    constexpr float px = 1.0f / 16.0f;

    auto pivotRotX = [](const glm::vec3& pivot, float ang) {
        return glm::translate(glm::mat4(1.0f), pivot) *
               glm::rotate(glm::mat4(1.0f), ang, glm::vec3(1, 0, 0)) *
               glm::translate(glm::mat4(1.0f), -pivot);
    };

    glm::mat4 baseModel = glm::translate(glm::mat4(1.0f), pose.pos) *
                          glm::rotate(glm::mat4(1.0f), glm::radians(90.0f - pose.yawDeg), glm::vec3(0, 1, 0));
    if (pose.swimming) {
        baseModel = baseModel *
                    glm::translate(glm::mat4(1.0f), {0.0f, 4*px, 0.0f}) *
                    glm::rotate(glm::mat4(1.0f), glm::radians(90.0f - pose.pitchDeg * 0.45f), glm::vec3(1, 0, 0));
    }
    glm::mat4 baseMVP = vp * baseModel;

    float walkAmt = std::clamp(pose.walkAmount, 0.0f, 1.5f);
    float sw = std::sin(pose.walkPhase) * 0.85f * walkAmt;
    float sneakDrop = pose.sneaking ? -2.0f * px : 0.0f;
    float torsoTilt = pose.sneaking ? 0.50f : 0.0f;

    // Exact Mojang HumanoidModel.setupAttackAnimation (attackTime 0..1 from swingProgress 1..0)
    float bodyTwistY = 0.0f;
    float atkArcX = 0.0f;
    float atkLateX = 0.0f;
    float atkArmY = 0.0f;
    float atkArmZ = 0.0f;
    if (pose.swingProgress > 0.001f) {
        float t = std::clamp(1.0f - pose.swingProgress, 0.0f, 1.0f);
        bodyTwistY = std::sin(std::sqrt(t) * 6.2831855f) * 0.22f;
        float eased = 1.0f - std::pow(1.0f - t, 3.0f);
        float fSinEased = std::sin(eased * 3.1415927f);
        float fSinT = std::sin(t * 3.1415927f);
        atkArcX = fSinEased * 1.38f;
        atkLateX = fSinT * 0.55f - fSinT * glm::radians(pose.pitchDeg) * 0.45f;
        atkArmY = bodyTwistY * 1.9f + fSinT * 0.38f;
        atkArmZ = -0.18f * fSinEased - fSinT * 0.42f;
    }

    bool blockMain = (pose.heldMain && pose.heldMain->itemId == "shield" && pose.blockAnim > 0.01f);
    bool blockOff = (!blockMain && pose.heldOff && pose.heldOff->itemId == "shield" && pose.blockAnim > 0.01f);
    bool bowAim = (pose.heldMain && pose.heldMain->itemId == "bow" && pose.bowPull > 0.01f);
    bool hasMain = (pose.heldMain && !pose.heldMain->empty());
    bool hasOff = (pose.heldOff && !pose.heldOff->empty());
    bool eating = (pose.eatProgress > 0.01f);

    // Torso pivots cleanly at hips (0, 12px, 0) with crouch forward bend & punch Y twist
    glm::mat4 torsoXform = glm::translate(glm::mat4(1.0f), {0.0f, sneakDrop, 0.0f}) *
                           glm::rotate(glm::mat4(1.0f), bodyTwistY, {0, 1, 0}) *
                           pivotRotX({0.0f, 12*px, 0.0f}, torsoTilt);

    // Transform neck & shoulder sockets with torsoXform so head & arms NEVER detach when crouching or swinging!
    glm::vec3 neckPos = glm::vec3(torsoXform * glm::vec4(0.0f, 24.0f * px, 0.0f, 1.0f));
    glm::vec3 rShPos = glm::vec3(torsoXform * glm::vec4(-6.0f * px, 22.0f * px, 0.0f, 1.0f));
    glm::vec3 lShPos = glm::vec3(torsoXform * glm::vec4( 6.0f * px, 22.0f * px, 0.0f, 1.0f));

    float eatHeadNod = eating ? (std::sin(pose.eatProgress * 28.0f) * 3.5f) : 0.0f;
    glm::mat4 headXform = glm::translate(glm::mat4(1.0f), neckPos) *
                          glm::rotate(glm::mat4(1.0f), glm::radians(pose.headRelYawDeg), {0, 1, 0}) *
                          glm::rotate(glm::mat4(1.0f), glm::radians((pose.swimming ? -45.0f : -pose.pitchDeg) + eatHeadNod), {1, 0, 0}) *
                          glm::translate(glm::mat4(1.0f), {0.0f, -24.0f * px, 0.0f});

    float legZOff = pose.sneaking ? -2.0f * px : 0.0f;
    float rLegAng = pose.swimming ? (std::sin(pose.walkPhase * 1.4f) * 0.45f) : (sw + (pose.sneaking ? 0.08f : 0.0f));
    float lLegAng = pose.swimming ? (-std::sin(pose.walkPhase * 1.4f) * 0.45f) : (-sw + (pose.sneaking ? 0.08f : 0.0f));
    glm::mat4 rLegXform = glm::translate(glm::mat4(1.0f), {0.0f, 12.0f * px + sneakDrop * 0.5f, legZOff}) *
                          glm::rotate(glm::mat4(1.0f), rLegAng, {1, 0, 0}) *
                          glm::translate(glm::mat4(1.0f), {0.0f, -12.0f * px, 0.0f});
    glm::mat4 lLegXform = glm::translate(glm::mat4(1.0f), {0.0f, 12.0f * px + sneakDrop * 0.5f, legZOff}) *
                          glm::rotate(glm::mat4(1.0f), lLegAng, {1, 0, 0}) *
                          glm::translate(glm::mat4(1.0f), {0.0f, -12.0f * px, 0.0f});

    // Authentic Mojang arm kinematics (idle breath, walk counter-swing, hold item tilt, bow aim, block, eat, full swing arc, swim stroke)
    float idleCos = std::cos(pose.animTime * 1.8f) * 0.05f;
    float idleSin = std::sin(pose.animTime * 1.33f) * 0.04f;

    float rArmRotX = -sw * 0.90f + idleSin;
    float rArmRotY = 0.0f;
    float rArmRotZ = -(0.05f + idleCos);

    float lArmRotX = sw * 0.90f - idleSin;
    float lArmRotY = 0.0f;
    float lArmRotZ = +(0.05f + idleCos);

    if (pose.swimming) {
        float crawl = std::sin(pose.walkPhase);
        float crawlCos = std::cos(pose.walkPhase);
        rArmRotX = -2.2f + crawl * 0.85f;
        rArmRotZ = -0.35f - crawlCos * 0.35f;
        lArmRotX = -2.2f - crawl * 0.85f;
        lArmRotZ = +0.35f - crawlCos * 0.35f;
    } else {
        if (hasMain) rArmRotX = rArmRotX * 0.5f - 0.314159f;
        if (hasOff)  lArmRotX = lArmRotX * 0.5f - 0.314159f;

        if (pose.sneaking) {
            rArmRotX -= 0.40f;
            lArmRotX -= 0.40f;
        }
        if (bowAim) {
            float hRad = glm::radians(pose.headRelYawDeg);
            float pRad = glm::radians(pose.pitchDeg);
            rArmRotX = -1.52f - pRad;
            rArmRotY = -0.08f + hRad;
            rArmRotZ = 0.0f;
            lArmRotX = -1.48f - pRad;
            lArmRotY = +0.48f + hRad;
            lArmRotZ = 0.0f;
        } else {
            if (blockMain) {
                rArmRotX = rArmRotX * 0.4f - pose.blockAnim * 0.94f;
                rArmRotY += pose.blockAnim * 0.52f;
            }
            if (blockOff) {
                lArmRotX = lArmRotX * 0.4f - pose.blockAnim * 0.94f;
                lArmRotY -= pose.blockAnim * 0.52f;
            }
            if (eating) {
                float chew = std::sin(pose.eatProgress * 30.0f) * 0.14f;
                rArmRotX = -1.05f + chew;
                rArmRotY = +0.46f;
                rArmRotZ = +0.16f;
            }
        }
        if (pose.swingProgress > 0.001f) {
            rArmRotX = rArmRotX * 0.45f - atkArcX - atkLateX;
            rArmRotY += atkArmY;
            rArmRotZ += atkArmZ;
            lArmRotX += bodyTwistY * 0.35f;
        }
    }

    // Mojang ModelPart rotation order: Z -> Y -> X (`Rz * Ry * Rx`)
    glm::mat4 rArmXform = glm::translate(glm::mat4(1.0f), rShPos) *
                          glm::rotate(glm::mat4(1.0f), rArmRotZ, {0, 0, 1}) *
                          glm::rotate(glm::mat4(1.0f), rArmRotY, {0, 1, 0}) *
                          glm::rotate(glm::mat4(1.0f), rArmRotX, {1, 0, 0}) *
                          glm::translate(glm::mat4(1.0f), {6.0f * px, -22.0f * px, 0.0f});
    glm::mat4 lArmXform = glm::translate(glm::mat4(1.0f), lShPos) *
                          glm::rotate(glm::mat4(1.0f), lArmRotZ, {0, 0, 1}) *
                          glm::rotate(glm::mat4(1.0f), lArmRotY, {0, 1, 0}) *
                          glm::rotate(glm::mat4(1.0f), lArmRotX, {1, 0, 0}) *
                          glm::translate(glm::mat4(1.0f), {-6.0f * px, -22.0f * px, 0.0f});

    // 1. Base Steve skin (exact Mojang 64x64 layout) + ALL 6 outer overlay layers (hat, jacket, sleeves, pants)
    mobVertScratch_.clear();
    pushBoxUV(mobVertScratch_, {-4*px, 12*px, -2*px}, {4*px, 24*px, 2*px}, 16, 16, 8, 12, 4, 64, 64, torsoXform);
    pushBoxUV(mobVertScratch_, {-4*px, 24*px, -4*px}, {4*px, 32*px, 4*px}, 0, 0, 8, 8, 8, 64, 64, headXform);
    pushBoxUV(mobVertScratch_, {-4*px, 0, -2*px}, {0, 12*px, 2*px}, 0, 16, 4, 12, 4, 64, 64, rLegXform);
    pushBoxUV(mobVertScratch_, {0, 0, -2*px}, {4*px, 12*px, 2*px}, 16, 48, 4, 12, 4, 64, 64, lLegXform);
    pushBoxUV(mobVertScratch_, {-8*px, 12*px, -2*px}, {-4*px, 24*px, 2*px}, 40, 16, 4, 12, 4, 64, 64, rArmXform);
    pushBoxUV(mobVertScratch_, {4*px, 12*px, -2*px}, {8*px, 24*px, 2*px}, 32, 48, 4, 12, 4, 64, 64, lArmXform);
    // Outer skin layer (hat, jacket, sleeves, right pants, left pants)
    pushBoxUV(mobVertScratch_, {-4.4f*px, 23.6f*px, -4.4f*px}, {4.4f*px, 32.4f*px, 4.4f*px}, 32, 0, 8, 8, 8, 64, 64, headXform);
    pushBoxUV(mobVertScratch_, {-4.25f*px, 11.75f*px, -2.25f*px}, {4.25f*px, 24.25f*px, 2.25f*px}, 16, 32, 8, 12, 4, 64, 64, torsoXform);
    pushBoxUV(mobVertScratch_, {-8.25f*px, 11.75f*px, -2.25f*px}, {-3.75f*px, 24.25f*px, 2.25f*px}, 40, 32, 4, 12, 4, 64, 64, rArmXform);
    pushBoxUV(mobVertScratch_, {3.75f*px, 11.75f*px, -2.25f*px}, {8.25f*px, 24.25f*px, 2.25f*px}, 48, 48, 4, 12, 4, 64, 64, lArmXform);
    pushBoxUV(mobVertScratch_, {-4.25f*px, -0.25f*px, -2.25f*px}, {0.25f*px, 12.25f*px, 2.25f*px}, 0, 32, 4, 12, 4, 64, 64, rLegXform);
    pushBoxUV(mobVertScratch_, {-0.25f*px, -0.25f*px, -2.25f*px}, {4.25f*px, 12.25f*px, 2.25f*px}, 0, 48, 4, 12, 4, 64, 64, lLegXform);
    renderBoxMob(mobVertScratch_, steveTex_, baseMVP, lightTint);

    // 2. Equipped 3D Armor (Helmet / Carved Pumpkin, Chestplate, Leggings, Boots)
    if (blocks) {
        if (pose.armor[0] && !pose.armor[0]->empty() && pose.armor[0]->itemId == "carved_pumpkin" && atlas && biomes) {
            glm::mat4 pm = baseModel * headXform * glm::translate(glm::mat4(1.0f), {0.0f, 28*px, 0.0f}) *
                           glm::scale(glm::mat4(1.0f), glm::vec3(0.62f));
            drawBakedBlockModel(blocks->get(Blocks::CarvedPumpkin), 0, *atlas, *biomes, biome, vp * pm, lightTint);
        }
        auto findArmorTex = [&](const ItemStack* stk, bool legs, const Texture2D*& outTex) -> bool {
            if (!stk || stk->empty()) return false;
            const ItemDef* def = blocks->findItem(stk->itemId);
            if (!def || def->armorMaterial.empty()) return false;
            const auto& map = legs ? armorLegTex_ : armorTex_;
            auto it = map.find(def->armorMaterial);
            if (it != map.end() && it->second.valid()) {
                outTex = &it->second;
                return true;
            }
            return false;
        };

        const Texture2D* tex = nullptr;
        if (findArmorTex(pose.armor[0], false, tex)) {
            mobVertScratch_.clear();
            pushBoxUV(mobVertScratch_, {-4.7f*px, 23.3f*px, -4.7f*px}, {4.7f*px, 32.7f*px, 4.7f*px},
                      0, 0, 8, 8, 8, 64, 32, headXform);
            renderBoxMob(mobVertScratch_, *tex, baseMVP, lightTint);
        }
        if (findArmorTex(pose.armor[1], false, tex)) {
            mobVertScratch_.clear();
            pushBoxUV(mobVertScratch_, {-4.7f*px, 11.4f*px, -2.7f*px}, {4.7f*px, 24.6f*px, 2.7f*px},
                      16, 16, 8, 12, 4, 64, 32, torsoXform);
            pushBoxUV(mobVertScratch_, {-8.7f*px, 11.5f*px, -2.7f*px}, {-3.3f*px, 24.6f*px, 2.7f*px},
                      40, 16, 4, 12, 4, 64, 32, rArmXform);
            pushBoxUV(mobVertScratch_, {3.3f*px, 11.5f*px, -2.7f*px}, {8.7f*px, 24.6f*px, 2.7f*px},
                      40, 16, 4, 12, 4, 64, 32, lArmXform);
            renderBoxMob(mobVertScratch_, *tex, baseMVP, lightTint);
        }
        if (findArmorTex(pose.armor[2], true, tex)) {
            mobVertScratch_.clear();
            pushBoxUV(mobVertScratch_, {-4.4f*px, 11.8f*px, -2.4f*px}, {4.4f*px, 17.5f*px, 2.4f*px},
                      16, 16, 8, 12, 4, 64, 32, torsoXform);
            pushBoxUV(mobVertScratch_, {-4.4f*px, 0.2f*px, -2.4f*px}, {0.2f*px, 12.2f*px, 2.4f*px},
                      0, 16, 4, 12, 4, 64, 32, rLegXform);
            pushBoxUV(mobVertScratch_, {-0.2f*px, 0.2f*px, -2.4f*px}, {4.4f*px, 12.2f*px, 2.4f*px},
                      0, 16, 4, 12, 4, 64, 32, lLegXform);
            renderBoxMob(mobVertScratch_, *tex, baseMVP, lightTint);
        }
        if (findArmorTex(pose.armor[3], false, tex)) {
            mobVertScratch_.clear();
            pushBoxUV(mobVertScratch_, {-4.7f*px, -0.2f*px, -2.7f*px}, {0.3f*px, 6.0f*px, 2.7f*px},
                      0, 16, 4, 12, 4, 64, 32, rLegXform);
            pushBoxUV(mobVertScratch_, {-0.3f*px, -0.2f*px, -2.7f*px}, {4.7f*px, 6.0f*px, 2.7f*px},
                      0, 16, 4, 12, 4, 64, 32, lLegXform);
            renderBoxMob(mobVertScratch_, *tex, baseMVP, lightTint);
        }
    }

    // 3. Held Mainhand & Offhand items anchored in the fist center with Mojang transforms
    if (blocks && atlas && biomes) {
        if (pose.heldMain && !pose.heldMain->empty()) {
            glm::mat4 wristR = baseModel * rArmXform * glm::translate(glm::mat4(1.0f), {-6.0f * px, 13.0f * px, 0.0f});
            drawHeldItem3D(*pose.heldMain, *blocks, *atlas, *biomes, biome, wristR, vp,
                           false, true, pose.bowPull, pose.blockAnim, lightTint);
        }
        if (pose.heldOff && !pose.heldOff->empty()) {
            glm::mat4 wristL = baseModel * lArmXform * glm::translate(glm::mat4(1.0f), {6.0f * px, 13.0f * px, 0.0f});
            drawHeldItem3D(*pose.heldOff, *blocks, *atlas, *biomes, biome, wristL, vp,
                           false, false, 0.0f, pose.blockAnim, lightTint);
        }
    }
}

void WorldRenderer::renderPlayerPaperDoll(const Player& player, const BlockRegistry& blocks, const TextureAtlas& atlas,
                                          const BiomeRegistry& biomes, int guiX, int guiY, int guiW, int guiH,
                                          float mouseX, float mouseY, int fbW, int fbH, int guiScale) {
    if (guiW <= 0 || guiH <= 0 || !steveTex_.valid()) return;

    int vx = guiX * guiScale;
    int vy = fbH - (guiY + guiH) * guiScale;
    int vw = guiW * guiScale;
    int vh = guiH * guiScale;

    glEnable(GL_SCISSOR_TEST);
    glScissor(vx, vy, vw, vh);
    glViewport(vx, vy, vw, vh);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    float cx = static_cast<float>(guiX) + static_cast<float>(guiW) * 0.5f;
    float cy = static_cast<float>(guiY) + static_cast<float>(guiH) * 0.32f;
    float lookX = std::atan((mouseX - cx) / 40.0f);
    float lookY = std::atan((cy - mouseY) / 40.0f);

    float bodyYaw = lookX * 0.35f;
    float headYaw = lookX * 0.70f;
    float headPitch = -lookY * 0.50f;

    glm::mat4 proj = glm::perspective(glm::radians(30.0f), static_cast<float>(vw) / static_cast<float>(vh), 0.1f, 20.0f);
    glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 1.02f, 4.1f), glm::vec3(0.0f, 1.00f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    HumanoidPose pose;
    pose.yawDeg = 90.0f - glm::degrees(bodyYaw);
    pose.headRelYawDeg = glm::degrees(headYaw - bodyYaw);
    pose.pitchDeg = -glm::degrees(headPitch);
    pose.heldMain = &player.inventory.heldStack();
    pose.heldOff = &player.inventory.offhand;
    for (int i = 0; i < 4; ++i) pose.armor[i] = &player.inventory.armorSlots[i];
    drawHumanoidModel(pose, &blocks, &atlas, &biomes, BiomeID::Plains, proj * view, glm::vec4(1.0f));

    glViewport(0, 0, fbW, fbH);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

void WorldRenderer::renderLocalPlayerThirdPerson(const Player& player, const BlockRegistry& blocks, const TextureAtlas& atlas,
                                                 const BiomeRegistry& biomes, const World& world,
                                                 const glm::mat4& view, const glm::mat4& proj, const glm::vec3& daylightColor,
                                                 float animTime) {
    if (!steveTex_.valid()) return;
    int bx = static_cast<int>(std::floor(player.pos.x));
    int by = static_cast<int>(std::floor(player.pos.y + 0.9f));
    int bz = static_cast<int>(std::floor(player.pos.z));
    float sky = world.getSkyLight(bx, by, bz) / 15.0f;
    float blk = world.getBlockLight(bx, by, bz) / 15.0f;
    glm::vec3 minAmb(0.14f);
    if (world.dimension() == DimensionID::Nether) minAmb = glm::vec3(0.30f, 0.18f, 0.16f);
    else if (world.dimension() == DimensionID::End) minAmb = glm::vec3(0.34f, 0.28f, 0.40f);
    glm::vec3 lit = glm::max(glm::max(daylightColor * sky, glm::vec3(1.0f, 0.85f, 0.6f) * blk), minAmb);

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    auto wrapDeg = [](float a) {
        while (a > 180.0f) a -= 360.0f;
        while (a < -180.0f) a += 360.0f;
        return a;
    };

    HumanoidPose pose;
    pose.pos = player.pos;
    pose.yawDeg = player.bodyYaw;
    pose.headRelYawDeg = wrapDeg(player.bodyYaw - player.yaw);
    pose.pitchDeg = player.pitch;
    pose.walkPhase = player.bobPhase;
    pose.walkAmount = player.flying ? 0.25f : (player.swimming ? 1.0f : player.bobAmount);
    pose.swingProgress = player.swingTimer;
    pose.blockAnim = player.blockAnim;
    pose.bowPull = player.bowPull;
    pose.eatProgress = player.eatProgress;
    pose.animTime = animTime;
    pose.sneaking = player.sneaking;
    pose.swimming = player.swimming;
    pose.heldMain = &player.inventory.heldStack();
    pose.heldOff = &player.inventory.offhand;
    for (int i = 0; i < 4; ++i) pose.armor[i] = &player.inventory.armorSlots[i];
    drawHumanoidModel(pose, &blocks, &atlas, &biomes, world.getBiome(bx, bz), proj * view, glm::vec4(lit, 1.0f));

    glEnable(GL_CULL_FACE);
}

void WorldRenderer::renderRemoteEntities(const std::vector<RemoteRenderEntity>& list, const World& world,
                                         const glm::mat4& view, const glm::mat4& proj, const glm::vec3& daylightColor) {
    if (list.empty() || !steveTex_.valid()) return;
    glm::mat4 vp = proj * view;
    glm::vec3 minAmb(0.12f);
    if (world.dimension() == DimensionID::Nether) minAmb = glm::vec3(0.30f, 0.18f, 0.16f);
    else if (world.dimension() == DimensionID::End) minAmb = glm::vec3(0.34f, 0.28f, 0.40f);

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    for (const auto& re : list) {
        int bx = static_cast<int>(std::floor(re.pos.x));
        int by = static_cast<int>(std::floor(re.pos.y + 0.8f));
        int bz = static_cast<int>(std::floor(re.pos.z));
        float sky = world.getSkyLight(bx, by, bz) / 15.0f;
        float blk = world.getBlockLight(bx, by, bz) / 15.0f;
        glm::vec3 lit = glm::max(glm::max(daylightColor * sky, glm::vec3(1.0f, 0.85f, 0.6f) * blk), minAmb);

        HumanoidPose pose;
        pose.pos = re.pos;
        pose.yawDeg = re.yaw + 90.0f;
        pose.pitchDeg = re.pitch;
        pose.walkPhase = re.walkPhase;
        pose.walkAmount = 1.0f;
        drawHumanoidModel(pose, nullptr, nullptr, nullptr, BiomeID::Plains, vp, glm::vec4(lit, 1.0f));
    }
    glEnable(GL_CULL_FACE);
}

} // namespace mc
