#pragma once

#include "assets/PngLoader.hpp"
#include "assets/Texture.hpp"
#include "render/Shader.hpp"
#include "world/World.hpp"
#include "render/GLPlatform.hpp"
#include <array>
#include <filesystem>
#include <glm/glm.hpp>

namespace mc {

class SkyRenderer {
public:
    void init(const std::filesystem::path& mcAssetsDir);
    void destroy();

    void computeAtmosphere(int64_t worldTime, bool raining, bool thundering, bool eyesInWater, bool eyesInLava,
                           const glm::vec3& biomeSky, DimensionID dim,
                           glm::vec3& outFogColor, glm::vec3& outDaylightColor) const;

    void renderSky(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos,
                   int64_t worldTime, float animTime, bool raining, bool thundering,
                   const glm::vec3& fogColor, DimensionID dim);

    void renderClouds(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos,
                      int64_t worldTime, float animTime, bool raining, bool thundering,
                      bool renderClouds, const glm::vec3& fogColor, DimensionID dim);

    void renderWeather(const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos,
                       float animTime, bool raining, BiomeID camBiome, DimensionID dim);

private:
    Shader skyGradShader_;
    Shader starShader_;
    Shader celestialShader_;
    Shader cloudShader_;

    Texture2D sunTex_;
    std::array<Texture2D, 8> moonPhases_{};
    ImageData cloudsImg_;
    Texture2D rainTex_;
    Texture2D snowTex_;
    Texture2D endSkyTex_;

    GLuint quadVao_ = 0, quadVbo_ = 0;
    GLuint starVao_ = 0, starVbo_ = 0;
    GLsizei starCount_ = 0;
    GLuint sphereVao_ = 0, sphereVbo_ = 0;
    GLsizei sphereVertCount_ = 0;
    GLuint cloudVao_ = 0, cloudVbo_ = 0;
    GLsizei cloudVertCount_ = 0;
    int lastCloudCellX_ = 999999;
    int lastCloudCellZ_ = 999999;
    GLuint weatherVao_ = 0, weatherVbo_ = 0;

    bool isCloudCell(int cx, int cz) const;
    void rebuildCloudMesh(int centerCellX, int centerCellZ);
};

} // namespace mc
