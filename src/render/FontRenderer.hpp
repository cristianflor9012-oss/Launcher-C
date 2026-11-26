#pragma once

#include "assets/PngLoader.hpp"
#include "assets/Texture.hpp"
#include "render/Shader.hpp"
#include "render/GLPlatform.hpp"
#include <filesystem>
#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace mc {

class FontRenderer {
public:
    void init(const std::filesystem::path& mcAssetsDir);
    void destroy();

    float measureWidth(const std::string& utf8Text, float scale = 1.0f) const;
    void drawText(const std::string& utf8Text, float x, float y, float scale,
                  const glm::vec4& color, bool shadow, const glm::mat4& ortho);
    void drawCentered(const std::string& utf8Text, float cx, float y, float scale,
                      const glm::vec4& color, bool shadow, const glm::mat4& ortho);
    void drawSplashText(const std::string& utf8Text, float cx, float cy, float angleDeg,
                        float scale, const glm::vec4& color, const glm::mat4& ortho);

private:
    struct GlyphInfo {
        int pageIdx = 0;
        float u0 = 0, v0 = 0, u1 = 0, v1 = 0;
        float drawW = 6.0f;
        float drawH = 8.0f;
        float advance = 6.0f;
        float yOffset = 0.0f;
    };

    struct FontPage {
        Texture2D texture;
    };

    std::vector<std::unique_ptr<FontPage>> pages_;
    std::unordered_map<uint32_t, GlyphInfo> glyphs_;

    Shader shader_;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;

    static std::vector<uint32_t> decodeUtf8(const std::string& s);
    void loadProvider(const std::filesystem::path& mcAssetsDir, const std::string& fileRef,
                      int virtHeight, int ascent, const std::vector<std::string>& rows);
    void emitTextBatch(const std::string& utf8Text, float x, float y, float scale,
                       const glm::vec4& color, bool isShadow, const glm::mat4& ortho);
};

} // namespace mc
