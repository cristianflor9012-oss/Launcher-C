#include "render/FontRenderer.hpp"
#include "core/Logger.hpp"

#include <algorithm>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>

namespace mc {

namespace {

const char* FONT_VERT = R"(#version 410 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(location = 2) in vec4 aColor;
uniform mat4 uOrtho;
out vec2 vUV;
out vec4 vColor;
void main() {
    vUV = aUV;
    vColor = aColor;
    gl_Position = uOrtho * vec4(aPos, 0.0, 1.0);
}
)";

const char* FONT_FRAG = R"(#version 410 core
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTex;
out vec4 FragColor;
void main() {
    vec4 tex = texture(uTex, vUV);
    if (tex.a < 0.05) discard;
    FragColor = tex * vColor;
}
)";

glm::vec3 mcColorCode(char code) {
    switch (code) {
        case '0': return {0.00f, 0.00f, 0.00f};
        case '1': return {0.00f, 0.00f, 0.67f};
        case '2': return {0.00f, 0.67f, 0.00f};
        case '3': return {0.00f, 0.67f, 0.67f};
        case '4': return {0.67f, 0.00f, 0.00f};
        case '5': return {0.67f, 0.00f, 0.67f};
        case '6': return {1.00f, 0.67f, 0.00f};
        case '7': return {0.67f, 0.67f, 0.67f};
        case '8': return {0.33f, 0.33f, 0.33f};
        case '9': return {0.33f, 0.33f, 1.00f};
        case 'a': return {0.33f, 1.00f, 0.33f};
        case 'b': return {0.33f, 1.00f, 1.00f};
        case 'c': return {1.00f, 0.33f, 0.33f};
        case 'd': return {1.00f, 0.33f, 1.00f};
        case 'e': return {1.00f, 1.00f, 0.33f};
        case 'f': return {1.00f, 1.00f, 1.00f};
        default:  return {1.00f, 1.00f, 1.00f};
    }
}

} // namespace

std::vector<uint32_t> FontRenderer::decodeUtf8(const std::string& s) {
    std::vector<uint32_t> out;
    size_t i = 0;
    while (i < s.size()) {
        uint8_t c = static_cast<uint8_t>(s[i]);
        uint32_t cp = '?';
        if (c < 0x80) {
            cp = c;
            i += 1;
        } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            cp = ((c & 0x1F) << 6) | (static_cast<uint8_t>(s[i + 1]) & 0x3F);
            i += 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            cp = ((c & 0x0F) << 12) | ((static_cast<uint8_t>(s[i + 1]) & 0x3F) << 6) | (static_cast<uint8_t>(s[i + 2]) & 0x3F);
            i += 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
            cp = ((c & 0x07) << 18) | ((static_cast<uint8_t>(s[i + 1]) & 0x3F) << 12) |
                 ((static_cast<uint8_t>(s[i + 2]) & 0x3F) << 6) | (static_cast<uint8_t>(s[i + 3]) & 0x3F);
            i += 4;
        } else {
            i += 1;
        }
        out.push_back(cp);
    }
    return out;
}

void FontRenderer::init(const std::filesystem::path& mcAssetsDir) {
    destroy();
    shader_.compile(FONT_VERT, FONT_FRAG, "font");

    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), reinterpret_cast<void*>(4 * sizeof(float)));
    glBindVertexArray(0);

    std::filesystem::path fontJson = mcAssetsDir / "font" / "include" / "default.json";
    if (std::filesystem::is_regular_file(fontJson)) {
        try {
            std::ifstream in(fontJson);
            nlohmann::json j;
            in >> j;
            if (j.contains("providers") && j["providers"].is_array()) {
                for (const auto& prov : j["providers"]) {
                    if (prov.value("type", "") != "bitmap") continue;
                    std::string fileRef = prov.value("file", "");
                    int h = prov.value("height", 8);
                    int asc = prov.value("ascent", 7);
                    std::vector<std::string> rows;
                    if (prov.contains("chars") && prov["chars"].is_array()) {
                        for (const auto& r : prov["chars"]) {
                            if (r.is_string()) rows.push_back(r.get<std::string>());
                        }
                    }
                    if (!fileRef.empty() && !rows.empty()) {
                        loadProvider(mcAssetsDir, fileRef, h, asc, rows);
                    }
                }
            }
        } catch (...) {
        }
    }

    if (glyphs_.empty()) {
        std::vector<std::string> fallbackRows(16);
        for (int r = 0; r < 16; ++r) {
            for (int c = 0; c < 16; ++c) {
                fallbackRows[r].push_back(static_cast<char>(r * 16 + c));
            }
        }
        loadProvider(mcAssetsDir, "minecraft:font/ascii.png", 8, 7, fallbackRows);
    }

    Logger::info("FontRenderer initialized: " + std::to_string(pages_.size()) + " font pages, " +
                 std::to_string(glyphs_.size()) + " glyphs");
}

void FontRenderer::loadProvider(const std::filesystem::path& mcAssetsDir, const std::string& fileRef,
                                int virtHeight, int ascent, const std::vector<std::string>& rows) {
    std::string rel = fileRef;
    if (rel.rfind("minecraft:", 0) == 0) rel = rel.substr(10);
    std::filesystem::path pngPath = mcAssetsDir / "textures" / rel;

    ImageData img;
    if (!PngLoader::load(pngPath, img)) return;

    auto page = std::make_unique<FontPage>();
    if (!page->texture.loadFromImage(img, false, false)) return;
    int pageIdx = static_cast<int>(pages_.size());
    pages_.push_back(std::move(page));

    int numRows = static_cast<int>(rows.size());
    int numCols = 0;
    std::vector<std::vector<uint32_t>> rowCps(numRows);
    for (int r = 0; r < numRows; ++r) {
        rowCps[r] = decodeUtf8(rows[r]);
        numCols = std::max(numCols, static_cast<int>(rowCps[r].size()));
    }
    if (numRows <= 0 || numCols <= 0) return;

    int cellW = img.width / numCols;
    int cellH = img.height / numRows;
    if (cellW <= 0 || cellH <= 0) return;

    float scale = static_cast<float>(virtHeight) / static_cast<float>(cellH);

    for (int r = 0; r < numRows; ++r) {
        for (int c = 0; c < static_cast<int>(rowCps[r].size()); ++c) {
            uint32_t cp = rowCps[r][c];
            if (cp == 0) continue;

            int px0 = c * cellW;
            int py0 = r * cellH;
            int maxFilledX = -1;
            for (int lx = cellW - 1; lx >= 0; --lx) {
                bool colHasPixel = false;
                for (int ly = 0; ly < cellH; ++ly) {
                    size_t idx = static_cast<size_t>(((py0 + ly) * img.width + (px0 + lx)) * 4);
                    if (img.pixels[idx + 3] > 10) {
                        colHasPixel = true;
                        break;
                    }
                }
                if (colHasPixel) {
                    maxFilledX = lx;
                    break;
                }
            }

            float gw = (cp == ' ') ? (4.0f) : ((maxFilledX >= 0) ? (static_cast<float>(maxFilledX + 1) * scale) : 4.0f);
            float adv = (cp == ' ') ? 4.0f : (gw + 1.0f);

            GlyphInfo gi;
            gi.pageIdx = pageIdx;
            gi.u0 = static_cast<float>(px0) / static_cast<float>(img.width);
            gi.v0 = static_cast<float>(py0) / static_cast<float>(img.height);
            gi.u1 = static_cast<float>(px0 + (maxFilledX >= 0 ? maxFilledX + 1 : cellW)) / static_cast<float>(img.width);
            gi.v1 = static_cast<float>(py0 + cellH) / static_cast<float>(img.height);
            gi.drawW = gw;
            gi.drawH = static_cast<float>(virtHeight);
            gi.advance = adv;
            gi.yOffset = static_cast<float>(7 - ascent);

            if (glyphs_.find(cp) == glyphs_.end()) {
                glyphs_[cp] = gi;
            }
        }
    }
}

void FontRenderer::destroy() {
    pages_.clear();
    glyphs_.clear();
    shader_.destroy();
    if (vbo_ != 0) {
        glDeleteBuffers(1, &vbo_);
        vbo_ = 0;
    }
    if (vao_ != 0) {
        glDeleteVertexArrays(1, &vao_);
        vao_ = 0;
    }
}

float FontRenderer::measureWidth(const std::string& utf8Text, float scale) const {
    auto cps = decodeUtf8(utf8Text);
    float w = 0.0f;
    for (size_t i = 0; i < cps.size(); ++i) {
        if (cps[i] == 0xA7 && i + 1 < cps.size()) {
            ++i;
            continue;
        }
        auto it = glyphs_.find(cps[i]);
        if (it != glyphs_.end()) w += it->second.advance * scale;
        else w += 5.0f * scale;
    }
    return w;
}

void FontRenderer::emitTextBatch(const std::string& utf8Text, float x, float y, float scale,
                                 const glm::vec4& color, bool isShadow, const glm::mat4& ortho) {
    if (pages_.empty() || utf8Text.empty()) return;

    std::vector<std::vector<float>> pageVerts(pages_.size());
    auto cps = decodeUtf8(utf8Text);

    glm::vec4 curColor = color;
    if (isShadow) {
        curColor.r *= 0.25f;
        curColor.g *= 0.25f;
        curColor.b *= 0.25f;
    }

    float curX = x + (isShadow ? scale : 0.0f);
    float baseY = y + (isShadow ? scale : 0.0f);

    for (size_t i = 0; i < cps.size(); ++i) {
        uint32_t cp = cps[i];
        if (cp == 0xA7 && i + 1 < cps.size()) { // '§'
            char code = static_cast<char>(cps[++i]);
            if (code == 'r') {
                curColor = color;
            } else {
                glm::vec3 cc = mcColorCode(code);
                curColor = glm::vec4(cc, color.a);
            }
            if (isShadow) {
                curColor.r *= 0.25f;
                curColor.g *= 0.25f;
                curColor.b *= 0.25f;
            }
            continue;
        }

        auto it = glyphs_.find(cp);
        if (it == glyphs_.end()) {
            it = glyphs_.find('?');
            if (it == glyphs_.end()) {
                curX += 5.0f * scale;
                continue;
            }
        }
        const GlyphInfo& g = it->second;
        if (cp != ' ') {
            float x0 = curX;
            float y0 = baseY + g.yOffset * scale;
            float x1 = x0 + g.drawW * scale;
            float y1 = y0 + g.drawH * scale;

            auto& pv = pageVerts[static_cast<size_t>(g.pageIdx)];
            auto pushV = [&](float px, float py, float u, float v) {
                pv.push_back(px); pv.push_back(py);
                pv.push_back(u);  pv.push_back(v);
                pv.push_back(curColor.r); pv.push_back(curColor.g);
                pv.push_back(curColor.b); pv.push_back(curColor.a);
            };
            pushV(x0, y0, g.u0, g.v0);
            pushV(x0, y1, g.u0, g.v1);
            pushV(x1, y1, g.u1, g.v1);
            pushV(x0, y0, g.u0, g.v0);
            pushV(x1, y1, g.u1, g.v1);
            pushV(x1, y0, g.u1, g.v0);
        }
        curX += g.advance * scale;
    }

    shader_.use();
    shader_.setMat4("uOrtho", ortho);
    shader_.setInt("uTex", 0);

    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    for (size_t p = 0; p < pages_.size(); ++p) {
        if (pageVerts[p].empty()) continue;
        pages_[p]->texture.bind(0);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(pageVerts[p].size() * sizeof(float)), pageVerts[p].data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(pageVerts[p].size() / 8));
    }
    glBindVertexArray(0);
}

void FontRenderer::drawText(const std::string& utf8Text, float x, float y, float scale,
                            const glm::vec4& color, bool shadow, const glm::mat4& ortho) {
    if (shadow) emitTextBatch(utf8Text, x, y, scale, color, true, ortho);
    emitTextBatch(utf8Text, x, y, scale, color, false, ortho);
}

void FontRenderer::drawCentered(const std::string& utf8Text, float cx, float y, float scale,
                                const glm::vec4& color, bool shadow, const glm::mat4& ortho) {
    float w = measureWidth(utf8Text, scale);
    drawText(utf8Text, std::floor(cx - w * 0.5f), y, scale, color, shadow, ortho);
}

void FontRenderer::drawSplashText(const std::string& utf8Text, float cx, float cy, float angleDeg,
                                  float scale, const glm::vec4& color, const glm::mat4& ortho) {
    float w = measureWidth(utf8Text, 1.0f);
    glm::mat4 xform = ortho *
                      glm::translate(glm::mat4(1.0f), glm::vec3(cx, cy, 0.0f)) *
                      glm::rotate(glm::mat4(1.0f), glm::radians(angleDeg), glm::vec3(0.0f, 0.0f, 1.0f)) *
                      glm::scale(glm::mat4(1.0f), glm::vec3(scale, scale, 1.0f));
    emitTextBatch(utf8Text, -w * 0.5f, -4.0f, 1.0f, color, true, xform);
    emitTextBatch(utf8Text, -w * 0.5f, -4.0f, 1.0f, color, false, xform);
}

} // namespace mc
