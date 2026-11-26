#include "render/SkyRenderer.hpp"

#include <algorithm>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <random>
#include <vector>

namespace mc {

namespace {

constexpr float CLOUD_CELL_SIZE = 12.0f;
constexpr float CLOUD_Y_BASE = 128.0f;
constexpr float CLOUD_HEIGHT = 4.0f;
constexpr float CLOUD_DRIFT_SPEED = 0.75f;
constexpr int CLOUD_GRID_RADIUS = 24;

const char* SKY_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
uniform mat4 uMVP;
out vec3 vDir;
void main() {
    vDir = normalize(aPos);
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* SKY_FRAG = R"(#version 410 core
in vec3 vDir;
uniform vec3 uTopColor;
uniform vec3 uHorizonColor;
uniform vec3 uSunsetColor;
uniform vec3 uSunDir;
uniform float uSunsetAmt;
uniform int uUseEndTex;
uniform sampler2D uEndTex;
out vec4 FragColor;
void main() {
    if (uUseEndTex != 0) {
        vec3 d = normalize(vDir);
        vec3 ad = abs(d);
        vec2 uv = (ad.y > ad.x && ad.y > ad.z)
            ? (d.xz / max(0.25, ad.y))
            : ((ad.x > ad.z) ? (d.zy / max(0.25, ad.x)) : (d.xy / max(0.25, ad.z)));
        // Mojang End Sky: tiled 16x and tinted very dark slate-purple (#282828 multiply)
        vec3 tcol = texture(uEndTex, uv * 16.0).rgb * 0.165 + vec3(0.012, 0.008, 0.022);
        float horizonF = clamp(1.0 - abs(d.y) * 2.5, 0.0, 1.0);
        FragColor = vec4(mix(tcol, uHorizonColor, horizonF * 0.72), 1.0);
        return;
    }
    float h = clamp(vDir.y, 0.0, 1.0);
    vec3 col = mix(uHorizonColor, uTopColor, pow(h, 0.55));
    if (uSunsetAmt > 0.001) {
        vec3 horizDir = normalize(vec3(vDir.x, 0.0, vDir.z) + vec3(1e-5, 0.0, 0.0));
        vec3 sunHoriz = normalize(vec3(uSunDir.x, 0.0, uSunDir.z) + vec3(1e-5, 0.0, 0.0));
        float align = max(0.0, dot(horizDir, sunHoriz));
        float band = pow(clamp(1.0 - abs(vDir.y) * 1.15, 0.0, 1.0), 3.0) * pow(align, 1.55);
        float glow = clamp(band * uSunsetAmt * 1.35, 0.0, 0.94);
        vec3 sunGlow = mix(uSunsetColor, vec3(1.0, 0.84, 0.44), pow(align, 4.0) * 0.48);
        col = mix(col, sunGlow, glow);
    }
    if (vDir.y < 0.0) {
        col = mix(uHorizonColor, uHorizonColor * 0.45, clamp(-vDir.y * 2.5, 0.0, 1.0));
    }
    FragColor = vec4(col, 1.0);
}
)";

const char* STAR_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
uniform mat4 uMVP;
void main() {
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* STAR_FRAG = R"(#version 410 core
uniform float uAlpha;
out vec4 FragColor;
void main() {
    if (uAlpha <= 0.01) discard;
    FragColor = vec4(0.95, 0.96, 1.0, uAlpha);
}
)";

const char* CEL_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUV;
uniform mat4 uMVP;
out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = uMVP * vec4(aPos, 1.0);
}
)";

const char* CEL_FRAG = R"(#version 410 core
in vec2 vUV;
uniform sampler2D uTex;
uniform vec4 uTint;
out vec4 FragColor;
void main() {
    vec4 t = texture(uTex, vUV) * uTint;
    if (t.a < 0.02) discard;
    FragColor = t;
}
)";

const char* CLOUD_VERT = R"(#version 410 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in float aShade;
uniform mat4 uModel;
uniform mat4 uVP;
out vec3 vWorldPos;
out float vShade;
void main() {
    vec4 wp = uModel * vec4(aPos, 1.0);
    vWorldPos = wp.xyz;
    vShade = aShade;
    gl_Position = uVP * wp;
}
)";

const char* CLOUD_FRAG = R"(#version 410 core
in vec3 vWorldPos;
in float vShade;
uniform vec3 uCamPos;
uniform vec3 uCloudColor;
uniform vec3 uFogColor;
uniform float uAlpha;
out vec4 FragColor;
void main() {
    float dist = length(vWorldPos.xz - uCamPos.xz);
    float fade = clamp((dist - 170.0) / 110.0, 0.0, 1.0);
    vec3 col = mix(uCloudColor * vShade, uFogColor, fade);
    FragColor = vec4(col, uAlpha * (1.0 - fade * 0.92));
}
)";

} // namespace

void SkyRenderer::init(const std::filesystem::path& mcAssetsDir) {
    destroy();

    skyGradShader_.compile(SKY_VERT, SKY_FRAG, "sky_grad");
    starShader_.compile(STAR_VERT, STAR_FRAG, "stars");
    celestialShader_.compile(CEL_VERT, CEL_FRAG, "celestial");
    cloudShader_.compile(CLOUD_VERT, CLOUD_FRAG, "clouds");

    auto envDir = mcAssetsDir / "textures" / "environment";
    sunTex_.loadFromFile(envDir / "celestial" / "sun.png", false, false);
    const char* moonNames[8] = {
        "full_moon.png", "waning_gibbous.png", "third_quarter.png", "waning_crescent.png",
        "new_moon.png", "waxing_crescent.png", "first_quarter.png", "waxing_gibbous.png"
    };
    for (int i = 0; i < 8; ++i) {
        moonPhases_[i].loadFromFile(envDir / "celestial" / "moon" / moonNames[i], false, false);
    }
    PngLoader::load(envDir / "clouds.png", cloudsImg_);
    rainTex_.loadFromFile(envDir / "rain.png", false, true);
    snowTex_.loadFromFile(envDir / "snow.png", false, true);
    endSkyTex_.loadFromFile(envDir / "end_sky.png", false, true);

    const float qv[] = {
        -1.0f, -1.0f, 0.0f,  0.0f, 1.0f,
         1.0f, -1.0f, 0.0f,  1.0f, 1.0f,
         1.0f,  1.0f, 0.0f,  1.0f, 0.0f,
        -1.0f, -1.0f, 0.0f,  0.0f, 1.0f,
         1.0f,  1.0f, 0.0f,  1.0f, 0.0f,
        -1.0f,  1.0f, 0.0f,  0.0f, 0.0f,
    };
    glGenVertexArrays(1, &quadVao_);
    glGenBuffers(1, &quadVbo_);
    glBindVertexArray(quadVao_);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(qv), qv, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));

    std::mt19937 rng(10842);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    std::uniform_real_distribution<float> sizeDist(0.15f, 0.25f);
    std::uniform_real_distribution<float> angleDist(0.0f, 6.2831853f);
    std::vector<float> stars;
    stars.reserve(1500 * 6 * 3);
    for (int i = 0; i < 1500; ++i) {
        glm::vec3 d(dist(rng), dist(rng), dist(rng));
        float lenSq = glm::dot(d, d);
        if (lenSq < 0.0001f || lenSq >= 1.0f) continue;
        glm::vec3 n = glm::normalize(d);
        glm::vec3 center = n * 100.0f;
        float r = sizeDist(rng);
        float rot = angleDist(rng);
        glm::vec3 ref = (std::abs(n.y) < 0.9f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
        glm::vec3 u = glm::normalize(glm::cross(ref, n));
        glm::vec3 v = glm::cross(n, u);
        float ca = std::cos(rot), sa = std::sin(rot);
        glm::vec3 ru = (u * ca + v * sa) * r;
        glm::vec3 rv = (-u * sa + v * ca) * r;
        glm::vec3 p0 = center - ru - rv;
        glm::vec3 p1 = center + ru - rv;
        glm::vec3 p2 = center + ru + rv;
        glm::vec3 p3 = center - ru + rv;
        auto push = [&](const glm::vec3& p) {
            stars.push_back(p.x);
            stars.push_back(p.y);
            stars.push_back(p.z);
        };
        // Winding faces origin inside celestial sphere
        push(p0); push(p3); push(p2);
        push(p0); push(p2); push(p1);
    }
    starCount_ = static_cast<GLsizei>(stars.size() / 3);
    glGenVertexArrays(1, &starVao_);
    glGenBuffers(1, &starVbo_);
    glBindVertexArray(starVao_);
    glBindBuffer(GL_ARRAY_BUFFER, starVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(stars.size() * sizeof(float)), stars.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), reinterpret_cast<void*>(0));

    std::vector<float> sp;
    constexpr int stacks = 14, slices = 24;
    for (int i = 0; i < stacks; ++i) {
        float phi0 = 3.14159265f * (static_cast<float>(i) / stacks - 0.5f);
        float phi1 = 3.14159265f * (static_cast<float>(i + 1) / stacks - 0.5f);
        for (int j = 0; j < slices; ++j) {
            float th0 = 6.2831853f * static_cast<float>(j) / slices;
            float th1 = 6.2831853f * static_cast<float>(j + 1) / slices;
            auto pt = [](float phi, float th) {
                return glm::vec3(std::cos(phi) * std::cos(th), std::sin(phi), std::cos(phi) * std::sin(th));
            };
            glm::vec3 p0 = pt(phi0, th0), p1 = pt(phi0, th1), p2 = pt(phi1, th1), p3 = pt(phi1, th0);
            auto add = [&](const glm::vec3& p) { sp.push_back(p.x); sp.push_back(p.y); sp.push_back(p.z); };
            add(p0); add(p1); add(p2);
            add(p0); add(p2); add(p3);
        }
    }
    sphereVertCount_ = static_cast<GLsizei>(sp.size() / 3);
    glGenVertexArrays(1, &sphereVao_);
    glGenBuffers(1, &sphereVbo_);
    glBindVertexArray(sphereVao_);
    glBindBuffer(GL_ARRAY_BUFFER, sphereVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sp.size() * sizeof(float)), sp.data(), GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), reinterpret_cast<void*>(0));

    glGenVertexArrays(1, &cloudVao_);
    glGenBuffers(1, &cloudVbo_);
    glBindVertexArray(cloudVao_);
    glBindBuffer(GL_ARRAY_BUFFER, cloudVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 4 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));

    glGenVertexArrays(1, &weatherVao_);
    glGenBuffers(1, &weatherVbo_);
    glBindVertexArray(weatherVao_);
    glBindBuffer(GL_ARRAY_BUFFER, weatherVbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), reinterpret_cast<void*>(3 * sizeof(float)));

    glBindVertexArray(0);
    lastCloudCellX_ = 999999;
    lastCloudCellZ_ = 999999;
}

void SkyRenderer::destroy() {
    skyGradShader_.destroy();
    starShader_.destroy();
    celestialShader_.destroy();
    cloudShader_.destroy();
    sunTex_.destroy();
    for (auto& m : moonPhases_) m.destroy();
    cloudsImg_ = {};
    rainTex_.destroy();
    snowTex_.destroy();
    endSkyTex_.destroy();

    if (quadVbo_) glDeleteBuffers(1, &quadVbo_);
    if (quadVao_) glDeleteVertexArrays(1, &quadVao_);
    if (starVbo_) glDeleteBuffers(1, &starVbo_);
    if (starVao_) glDeleteVertexArrays(1, &starVao_);
    if (sphereVbo_) glDeleteBuffers(1, &sphereVbo_);
    if (sphereVao_) glDeleteVertexArrays(1, &sphereVao_);
    if (cloudVbo_) glDeleteBuffers(1, &cloudVbo_);
    if (cloudVao_) glDeleteVertexArrays(1, &cloudVao_);
    if (weatherVbo_) glDeleteBuffers(1, &weatherVbo_);
    if (weatherVao_) glDeleteVertexArrays(1, &weatherVao_);
    quadVao_ = quadVbo_ = starVao_ = starVbo_ = sphereVao_ = sphereVbo_ = cloudVao_ = cloudVbo_ = weatherVao_ = weatherVbo_ = 0;
    cloudVertCount_ = 0;
}

bool SkyRenderer::isCloudCell(int cx, int cz) const {
    if (!cloudsImg_.valid()) return false;
    int tx = ((cx % cloudsImg_.width) + cloudsImg_.width) % cloudsImg_.width;
    int tz = ((cz % cloudsImg_.height) + cloudsImg_.height) % cloudsImg_.height;
    size_t idx = static_cast<size_t>((tz * cloudsImg_.width + tx) * 4);
    return cloudsImg_.pixels[idx + 3] > 128;
}

void SkyRenderer::rebuildCloudMesh(int centerCellX, int centerCellZ) {
    lastCloudCellX_ = centerCellX;
    lastCloudCellZ_ = centerCellZ;
    std::vector<float> v;
    v.reserve(16384);

    auto pushTri = [&](glm::vec3 a, glm::vec3 b, glm::vec3 c, float shade) {
        v.push_back(a.x); v.push_back(a.y); v.push_back(a.z); v.push_back(shade);
        v.push_back(b.x); v.push_back(b.y); v.push_back(b.z); v.push_back(shade);
        v.push_back(c.x); v.push_back(c.y); v.push_back(c.z); v.push_back(shade);
    };

    float y0 = CLOUD_Y_BASE;
    float y1 = CLOUD_Y_BASE + CLOUD_HEIGHT;

    for (int cz = centerCellZ - CLOUD_GRID_RADIUS; cz <= centerCellZ + CLOUD_GRID_RADIUS; ++cz) {
        for (int cx = centerCellX - CLOUD_GRID_RADIUS; cx <= centerCellX + CLOUD_GRID_RADIUS; ++cx) {
            if (!isCloudCell(cx, cz)) continue;
            float x0 = static_cast<float>(cx) * CLOUD_CELL_SIZE;
            float x1 = x0 + CLOUD_CELL_SIZE;
            float z0 = static_cast<float>(cz) * CLOUD_CELL_SIZE;
            float z1 = z0 + CLOUD_CELL_SIZE;

            // Top (+Y)
            pushTri({x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, 1.00f);
            pushTri({x0, y1, z0}, {x1, y1, z1}, {x1, y1, z0}, 1.00f);
            // Bottom (-Y)
            pushTri({x0, y0, z1}, {x0, y0, z0}, {x1, y0, z0}, 0.72f);
            pushTri({x0, y0, z1}, {x1, y0, z0}, {x1, y0, z1}, 0.72f);

            // Exposed side walls
            if (!isCloudCell(cx, cz - 1)) {
                pushTri({x1, y1, z0}, {x1, y0, z0}, {x0, y0, z0}, 0.90f);
                pushTri({x1, y1, z0}, {x0, y0, z0}, {x0, y1, z0}, 0.90f);
            }
            if (!isCloudCell(cx, cz + 1)) {
                pushTri({x0, y1, z1}, {x0, y0, z1}, {x1, y0, z1}, 0.90f);
                pushTri({x0, y1, z1}, {x1, y0, z1}, {x1, y1, z1}, 0.90f);
            }
            if (!isCloudCell(cx - 1, cz)) {
                pushTri({x0, y1, z0}, {x0, y0, z0}, {x0, y0, z1}, 0.80f);
                pushTri({x0, y1, z0}, {x0, y0, z1}, {x0, y1, z1}, 0.80f);
            }
            if (!isCloudCell(cx + 1, cz)) {
                pushTri({x1, y1, z1}, {x1, y0, z1}, {x1, y0, z0}, 0.80f);
                pushTri({x1, y1, z1}, {x1, y0, z0}, {x1, y1, z0}, 0.80f);
            }
        }
    }

    cloudVertCount_ = static_cast<GLsizei>(v.size() / 4);
    glBindVertexArray(cloudVao_);
    glBindBuffer(GL_ARRAY_BUFFER, cloudVbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(v.size() * sizeof(float)), v.data(), GL_DYNAMIC_DRAW);
    glBindVertexArray(0);
}

void SkyRenderer::computeAtmosphere(int64_t worldTime, bool raining, bool thundering, bool eyesInWater, bool eyesInLava,
                                    const glm::vec3& biomeSky, DimensionID dim,
                                    glm::vec3& outFogColor, glm::vec3& outDaylightColor) const {
    if (dim == DimensionID::Nether) {
        outFogColor = eyesInLava ? glm::vec3(0.65f, 0.16f, 0.03f) : glm::mix(glm::vec3(0.20f, 0.04f, 0.03f), biomeSky, 0.85f);
        outDaylightColor = glm::vec3(0.32f, 0.28f, 0.26f);
        return;
    }
    if (dim == DimensionID::End) {
        outFogColor = eyesInLava ? glm::vec3(0.65f, 0.16f, 0.03f) : glm::vec3(0.055f, 0.042f, 0.075f);
        outDaylightColor = glm::vec3(0.76f, 0.72f, 0.80f);
        return;
    }

    float angle = (static_cast<float>(worldTime % 24000) / 24000.0f) * 6.2831853f;
    float sunY = std::sin(angle);
    float dayF = std::clamp(sunY * 1.6f + 0.38f, 0.0f, 1.0f);
    float weatherF = raining ? (thundering ? 0.45f : 0.65f) : 1.0f;

    glm::vec3 dayHorizon = glm::mix(glm::vec3(0.70f, 0.83f, 0.99f), biomeSky, 0.35f);
    glm::vec3 nightHorizon(0.03f, 0.04f, 0.08f);
    glm::vec3 fog = glm::mix(nightHorizon, dayHorizon, dayF);

    if (raining) {
        glm::vec3 storm(0.32f, 0.36f, 0.42f);
        fog = glm::mix(fog, storm * (0.25f + 0.75f * dayF), thundering ? 0.85f : 0.65f);
    }

    if (eyesInWater) {
        outFogColor = glm::vec3(0.06f, 0.22f, 0.42f) * (0.35f + 0.65f * dayF);
    } else if (eyesInLava) {
        outFogColor = glm::vec3(0.65f, 0.16f, 0.03f);
    } else {
        outFogColor = fog;
    }

    float dl = std::max(0.11f, dayF * weatherF);
    glm::vec3 warmTint = (std::abs(sunY) < 0.28f && dayF > 0.15f) ? glm::vec3(1.06f, 0.92f, 0.80f) : glm::vec3(1.0f);
    outDaylightColor = glm::vec3(dl) * warmTint;
}

void SkyRenderer::renderSky(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos,
                            int64_t worldTime, float animTime, bool raining, bool thundering,
                            const glm::vec3& fogColor, DimensionID dim) {
    (void)camPos;
    (void)animTime;
    glm::mat4 skyView = glm::mat4(glm::mat3(view));
    glm::mat4 skyMVP = proj * skyView * glm::scale(glm::mat4(1.0f), glm::vec3(150.0f));

    glDepthMask(GL_FALSE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    if (dim == DimensionID::Nether || dim == DimensionID::End) {
        skyGradShader_.use();
        skyGradShader_.setMat4("uMVP", skyMVP);
        skyGradShader_.setVec3("uTopColor", fogColor * 0.75f);
        skyGradShader_.setVec3("uHorizonColor", fogColor);
        skyGradShader_.setVec3("uSunsetColor", fogColor);
        skyGradShader_.setVec3("uSunDir", glm::vec3(0.0f, 1.0f, 0.0f));
        skyGradShader_.setFloat("uSunsetAmt", 0.0f);
        bool useEnd = (dim == DimensionID::End && endSkyTex_.valid());
        skyGradShader_.setInt("uUseEndTex", useEnd ? 1 : 0);
        if (useEnd) {
            skyGradShader_.setInt("uEndTex", 0);
            endSkyTex_.bind(0);
        }
        glBindVertexArray(sphereVao_);
        glDrawArrays(GL_TRIANGLES, 0, sphereVertCount_);
        glDepthMask(GL_TRUE);
        glEnable(GL_DEPTH_TEST);
        return;
    }

    float angle = (static_cast<float>(worldTime % 24000) / 24000.0f) * 6.2831853f;
    glm::vec3 sunDir = glm::normalize(glm::vec3(std::cos(angle), std::sin(angle), 0.0f));
    float dayF = std::clamp(sunDir.y * 1.6f + 0.38f, 0.0f, 1.0f);
    float sunsetAmt = std::clamp(1.0f - std::abs(sunDir.y) * 3.8f, 0.0f, 1.0f) * (raining ? 0.2f : 1.0f);

    glm::vec3 topDay(0.32f, 0.56f, 0.98f);
    glm::vec3 topNight(0.01f, 0.015f, 0.04f);
    glm::vec3 topCol = glm::mix(topNight, topDay, dayF);
    if (raining) topCol = glm::mix(topCol, fogColor * 0.82f, thundering ? 0.85f : 0.65f);

    skyGradShader_.use();
    skyGradShader_.setMat4("uMVP", skyMVP);
    skyGradShader_.setInt("uUseEndTex", 0);
    skyGradShader_.setVec3("uTopColor", topCol);
    skyGradShader_.setVec3("uHorizonColor", fogColor);
    skyGradShader_.setVec3("uSunsetColor", glm::vec3(0.96f, 0.48f, 0.22f));
    skyGradShader_.setVec3("uSunDir", sunDir);
    skyGradShader_.setFloat("uSunsetAmt", sunsetAmt);
    glBindVertexArray(sphereVao_);
    glDrawArrays(GL_TRIANGLES, 0, sphereVertCount_);

    glm::mat4 celestialRot = glm::rotate(glm::mat4(1.0f), angle - 1.5707963f, glm::vec3(0.0f, 0.0f, 1.0f));

    float starAlpha = std::clamp(1.0f - dayF * 2.2f, 0.0f, 0.9f) * (raining ? 0.0f : 1.0f);
    if (starAlpha > 0.01f) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        starShader_.use();
        starShader_.setMat4("uMVP", proj * skyView * celestialRot);
        starShader_.setFloat("uAlpha", starAlpha);
        glBindVertexArray(starVao_);
        glDrawArrays(GL_TRIANGLES, 0, starCount_);
    }

    if (!raining) {
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE);
        celestialShader_.use();
        celestialShader_.setInt("uTex", 0);
        glBindVertexArray(quadVao_);

        // World-centered celestial orbital quads (aligned strictly to sky axes, never facing/tilting to player)
        auto drawPoleQuad = [&](float poleY, float size, const Texture2D& tex, const glm::vec4& tint) {
            float rotX = (poleY > 0.0f) ? 1.5707963f : -1.5707963f;
            glm::mat4 m = celestialRot *
                          glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, poleY, 0.0f)) *
                          glm::rotate(glm::mat4(1.0f), rotX, glm::vec3(1.0f, 0.0f, 0.0f)) *
                          glm::scale(glm::mat4(1.0f), glm::vec3(size));
            celestialShader_.setMat4("uMVP", proj * skyView * m);
            celestialShader_.setVec4("uTint", tint);
            tex.bind(0);
            glDrawArrays(GL_TRIANGLES, 0, 6);
        };

        if (sunTex_.valid()) drawPoleQuad(90.0f, 30.0f, sunTex_, glm::vec4(1.0f));
        int phase = static_cast<int>((worldTime / 24000) % 8);
        if (moonPhases_[phase].valid()) drawPoleQuad(-90.0f, 20.0f, moonPhases_[phase], glm::vec4(1.0f));
    }

    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
}

void SkyRenderer::renderClouds(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos,
                               int64_t worldTime, float animTime, bool raining, bool thundering,
                               bool renderCloudsFlag, const glm::vec3& fogColor, DimensionID dim) {
    if (dim != DimensionID::Overworld || !renderCloudsFlag || !cloudsImg_.valid()) return;

    float driftX = animTime * CLOUD_DRIFT_SPEED;
    int cellX = static_cast<int>(std::floor((camPos.x + driftX) / CLOUD_CELL_SIZE));
    int cellZ = static_cast<int>(std::floor(camPos.z / CLOUD_CELL_SIZE));
    if (cellX != lastCloudCellX_ || cellZ != lastCloudCellZ_) {
        rebuildCloudMesh(cellX, cellZ);
    }
    if (cloudVertCount_ <= 0) return;

    float angle = (static_cast<float>(worldTime % 24000) / 24000.0f) * 6.2831853f;
    float dayF = std::clamp(std::sin(angle) * 1.6f + 0.38f, 0.0f, 1.0f);
    float cb = 0.16f + 0.84f * dayF;
    if (raining) cb *= (thundering ? 0.55f : 0.72f);

    glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(-driftX, 0.0f, 0.0f));
    cloudShader_.use();
    cloudShader_.setMat4("uModel", model);
    cloudShader_.setMat4("uVP", proj * view);
    cloudShader_.setVec3("uCamPos", camPos);
    cloudShader_.setVec3("uCloudColor", glm::vec3(cb, cb, cb * 1.02f));
    cloudShader_.setVec3("uFogColor", fogColor);
    cloudShader_.setFloat("uAlpha", raining ? 0.65f : 0.82f);

    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(cloudVao_);

    // Mojang two-pass Fancy Cloud rendering (zero overlapping transparency seams)
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDrawArrays(GL_TRIANGLES, 0, cloudVertCount_);

    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDepthFunc(GL_EQUAL);
    glDrawArrays(GL_TRIANGLES, 0, cloudVertCount_);

    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glBindVertexArray(0);
}

void SkyRenderer::renderWeather(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos,
                                float animTime, bool raining, BiomeID camBiome, DimensionID dim) {
    if (dim != DimensionID::Overworld || !raining) return;
    bool snow = (camBiome == BiomeID::SnowyPeaks || camBiome == BiomeID::Taiga || camBiome == BiomeID::FrozenOcean);
    const Texture2D& tex = snow ? snowTex_ : rainTex_;
    if (!tex.valid()) return;

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);

    celestialShader_.use();
    celestialShader_.setInt("uTex", 0);
    celestialShader_.setVec4("uTint", glm::vec4(1.0f, 1.0f, 1.0f, snow ? 0.78f : 0.55f));
    tex.bind(0);

    std::vector<float> verts;
    verts.reserve(64 * 6 * 5);

    int cx = static_cast<int>(std::floor(camPos.x));
    int cz = static_cast<int>(std::floor(camPos.z));
    float speed = snow ? 0.35f : 1.85f;

    for (int dz = -6; dz <= 6; dz += 2) {
        for (int dx = -6; dx <= 6; dx += 2) {
            if (dx == 0 && dz == 0) continue;
            float x = static_cast<float>(cx + dx) + 0.5f;
            float z = static_cast<float>(cz + dz) + 0.5f;
            float y0 = camPos.y - 10.0f;
            float y1 = camPos.y + 12.0f;
            float phase = static_cast<float>((cx + dx) * 13 + (cz + dz) * 31) * 0.17f;
            float vShift = -animTime * speed + phase;

            glm::vec3 toC = glm::normalize(glm::vec3(camPos.x - x, 0.0f, camPos.z - z));
            glm::vec3 side(-toC.z * 0.75f, 0.0f, toC.x * 0.75f);

            auto pushV = [&](float px, float py, float pz, float u, float v) {
                verts.push_back(px); verts.push_back(py); verts.push_back(pz);
                verts.push_back(u); verts.push_back(v);
            };
            float vTop = vShift;
            float vBot = vShift + 4.5f;
            pushV(x - side.x, y1, z - side.z, 0.0f, vTop);
            pushV(x - side.x, y0, z - side.z, 0.0f, vBot);
            pushV(x + side.x, y0, z + side.z, 1.0f, vBot);
            pushV(x - side.x, y1, z - side.z, 0.0f, vTop);
            pushV(x + side.x, y0, z + side.z, 1.0f, vBot);
            pushV(x + side.x, y1, z + side.z, 1.0f, vTop);
        }
    }

    if (!verts.empty()) {
        celestialShader_.setMat4("uMVP", proj * view);
        glBindVertexArray(weatherVao_);
        glBindBuffer(GL_ARRAY_BUFFER, weatherVbo_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(verts.size() * sizeof(float)), verts.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size() / 5));
        glBindVertexArray(0);
    }

    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

} // namespace mc
