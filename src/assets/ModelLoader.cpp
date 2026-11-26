#include "assets/ModelLoader.hpp"
#include "core/Logger.hpp"

#include <cmath>
#include <fstream>
#include <glm/gtc/matrix_transform.hpp>

namespace mc {

void ModelLoader::init(const std::filesystem::path& mcAssetsDir, TextureAtlas* atlas) {
    assetsDir_ = mcAssetsDir;
    atlas_ = atlas;
    rawModelJsonCache_.clear();
    blockStateJsonCache_.clear();
    displayProfileCache_.clear();
}

std::string ModelLoader::normalizeModelName(const std::string& name) {
    std::string res = name;
    if (res.rfind("minecraft:", 0) == 0) res = res.substr(10);
    if (res.rfind("block/", 0) != 0 && res.rfind("item/", 0) != 0) {
        res = "block/" + res;
    }
    return res;
}

FaceDir ModelLoader::parseFaceDir(const std::string& s) {
    if (s == "down") return FaceDir::Down;
    if (s == "up") return FaceDir::Up;
    if (s == "north") return FaceDir::North;
    if (s == "south") return FaceDir::South;
    if (s == "west") return FaceDir::West;
    if (s == "east") return FaceDir::East;
    return FaceDir::None;
}

FaceDir ModelLoader::rotateFaceDir(FaceDir d, int rotX, int rotY) {
    if (d == FaceDir::None) return FaceDir::None;
    int rx = ((rotX % 360) + 360) % 360;
    int ry = ((rotY % 360) + 360) % 360;

    for (int i = 0; i < rx / 90; ++i) {
        switch (d) {
            case FaceDir::Up: d = FaceDir::North; break;
            case FaceDir::North: d = FaceDir::Down; break;
            case FaceDir::Down: d = FaceDir::South; break;
            case FaceDir::South: d = FaceDir::Up; break;
            default: break;
        }
    }
    for (int i = 0; i < ry / 90; ++i) {
        switch (d) {
            case FaceDir::North: d = FaceDir::East; break;
            case FaceDir::East: d = FaceDir::South; break;
            case FaceDir::South: d = FaceDir::West; break;
            case FaceDir::West: d = FaceDir::North; break;
            default: break;
        }
    }
    return d;
}

glm::vec3 ModelLoader::rotatePointX(glm::vec3 p, int deg) {
    int r = ((deg % 360) + 360) % 360;
    p -= glm::vec3(0.5f);
    for (int i = 0; i < r / 90; ++i) {
        // Minecraft X rotation: +90 tilts Up (+Y) to North (-Z), North (-Z) to Down (-Y)
        p = glm::vec3(p.x, p.z, -p.y);
    }
    return p + glm::vec3(0.5f);
}

glm::vec3 ModelLoader::rotatePointY(glm::vec3 p, int deg) {
    int r = ((deg % 360) + 360) % 360;
    p -= glm::vec3(0.5f);
    for (int i = 0; i < r / 90; ++i) {
        // Minecraft Y rotation: +90 clockwise looking from +Y (North -Z -> East +X)
        p = glm::vec3(-p.z, p.y, p.x);
    }
    return p + glm::vec3(0.5f);
}

const nlohmann::json* ModelLoader::readModelJson(const std::string& modelName) const {
    std::string norm = normalizeModelName(modelName);
    auto it = rawModelJsonCache_.find(norm);
    if (it != rawModelJsonCache_.end()) return &it->second;

    std::filesystem::path p = assetsDir_ / "models" / (norm + ".json");
    if (!std::filesystem::is_regular_file(p)) return nullptr;

    try {
        std::ifstream in(p);
        nlohmann::json j;
        in >> j;
        auto [inserted, _] = rawModelJsonCache_.emplace(norm, std::move(j));
        return &inserted->second;
    } catch (...) {
        return nullptr;
    }
}

ModelLoader::RawModel ModelLoader::resolveModelChain(const std::string& modelName, int depth) const {
    RawModel result;
    if (depth > 16) return result;
    const nlohmann::json* jp = readModelJson(modelName);
    if (!jp) return result;
    const nlohmann::json& j = *jp;

    if (j.contains("parent") && j["parent"].is_string()) {
        std::string parentName = j["parent"].get<std::string>();
        if (parentName != "builtin/generated" && parentName != "builtin/entity") {
            result = resolveModelChain(parentName, depth + 1);
        }
    }

    if (j.contains("ambientocclusion") && j["ambientocclusion"].is_boolean()) {
        result.ambientOcclusion = j["ambientocclusion"].get<bool>();
    }

    if (j.contains("textures") && j["textures"].is_object()) {
        for (auto it = j["textures"].begin(); it != j["textures"].end(); ++it) {
            if (it.value().is_string()) {
                result.textures[it.key()] = it.value().get<std::string>();
            } else if (it.value().is_object() && it.value().contains("sprite") && it.value()["sprite"].is_string()) {
                result.textures[it.key()] = it.value()["sprite"].get<std::string>();
            }
        }
    }

    if (j.contains("elements") && j["elements"].is_array()) {
        result.elements.clear();
        result.hasElements = true;
        for (const auto& ej : j["elements"]) {
            RawElement elem;
            if (ej.contains("from") && ej["from"].size() == 3) {
                elem.from = glm::vec3(ej["from"][0], ej["from"][1], ej["from"][2]);
            }
            if (ej.contains("to") && ej["to"].size() == 3) {
                elem.to = glm::vec3(ej["to"][0], ej["to"][1], ej["to"][2]);
            }
            elem.shade = ej.value("shade", true);
            if (ej.contains("rotation") && ej["rotation"].is_object()) {
                const auto& rj = ej["rotation"];
                elem.hasRotation = true;
                if (rj.contains("origin") && rj["origin"].size() == 3) {
                    elem.rotOrigin = glm::vec3(rj["origin"][0], rj["origin"][1], rj["origin"][2]);
                }
                std::string ax = rj.value("axis", "y");
                elem.rotAxis = ax.empty() ? 'y' : ax[0];
                elem.rotAngle = rj.value("angle", 0.0f);
                elem.rotRescale = rj.value("rescale", false);
            }
            if (ej.contains("faces") && ej["faces"].is_object()) {
                for (auto fit = ej["faces"].begin(); fit != ej["faces"].end(); ++fit) {
                    FaceDir dir = parseFaceDir(fit.key());
                    if (dir == FaceDir::None || !fit.value().is_object()) continue;
                    const auto& fj = fit.value();
                    RawFace& rf = elem.faces[static_cast<int>(dir)];
                    rf.present = true;
                    rf.texture = fj.value("texture", "");
                    rf.cullFace = fj.contains("cullface") && fj["cullface"].is_string()
                                      ? parseFaceDir(fj["cullface"].get<std::string>())
                                      : FaceDir::None;
                    rf.rotation = fj.value("rotation", 0);
                    rf.tintIndex = fj.value("tintindex", -1);
                    if (fj.contains("uv") && fj["uv"].size() == 4) {
                        rf.hasExplicitUV = true;
                        rf.uv = {fj["uv"][0], fj["uv"][1], fj["uv"][2], fj["uv"][3]};
                    }
                }
            }
            result.elements.push_back(std::move(elem));
        }
    }

    return result;
}

std::string ModelLoader::resolveTextureRef(const std::string& ref, const std::unordered_map<std::string, std::string>& texMap, int depth) const {
    if (ref.empty() || depth > 10) return "";
    if (ref[0] == '#') {
        auto it = texMap.find(ref.substr(1));
        if (it == texMap.end()) return "";
        return resolveTextureRef(it->second, texMap, depth + 1);
    }
    return ref;
}

BakedModel ModelLoader::loadModel(const std::string& modelName, int rotX, int rotY, bool uvLock) {
    (void)uvLock;
    BakedModel out;
    RawModel raw = resolveModelChain(modelName);
    out.ambientOcclusion = raw.ambientOcclusion;

    auto partIt = raw.textures.find("particle");
    if (partIt != raw.textures.end() && atlas_) {
        std::string resolved = resolveTextureRef(partIt->second, raw.textures);
        if (!resolved.empty()) out.particleLayer = atlas_->registerTexture(resolved);
    }

    for (const auto& elem : raw.elements) {
        glm::vec3 f = elem.from / 16.0f;
        glm::vec3 t = elem.to / 16.0f;

        for (int dirIdx = 0; dirIdx < 6; ++dirIdx) {
            const RawFace& rf = elem.faces[dirIdx];
            if (!rf.present) continue;
            FaceDir dir = static_cast<FaceDir>(dirIdx);

            std::string texPath = resolveTextureRef(rf.texture, raw.textures);
            int texLayer = (atlas_ && !texPath.empty()) ? atlas_->registerTexture(texPath) : 0;
            if (out.particleLayer == 0 && texLayer != 0) out.particleLayer = texLayer;

            std::array<glm::vec3, 4> corners{};
            std::array<float, 4> uv16 = rf.uv;
            if (!rf.hasExplicitUV) {
                switch (dir) {
                    case FaceDir::North: uv16 = {16.0f - elem.to.x, 16.0f - elem.to.y, 16.0f - elem.from.x, 16.0f - elem.from.y}; break;
                    case FaceDir::South: uv16 = {elem.from.x, 16.0f - elem.to.y, elem.to.x, 16.0f - elem.from.y}; break;
                    case FaceDir::West:  uv16 = {elem.from.z, 16.0f - elem.to.y, elem.to.z, 16.0f - elem.from.y}; break;
                    case FaceDir::East:  uv16 = {16.0f - elem.to.z, 16.0f - elem.to.y, 16.0f - elem.from.z, 16.0f - elem.from.y}; break;
                    case FaceDir::Up:    uv16 = {elem.from.x, elem.from.z, elem.to.x, elem.to.z}; break;
                    case FaceDir::Down:  uv16 = {elem.from.x, 16.0f - elem.to.z, elem.to.x, 16.0f - elem.from.z}; break;
                    default: break;
                }
            }

            switch (dir) {
                case FaceDir::Down:
                    corners = {glm::vec3(f.x, f.y, t.z), glm::vec3(f.x, f.y, f.z), glm::vec3(t.x, f.y, f.z), glm::vec3(t.x, f.y, t.z)};
                    break;
                case FaceDir::Up:
                    corners = {glm::vec3(f.x, t.y, f.z), glm::vec3(f.x, t.y, t.z), glm::vec3(t.x, t.y, t.z), glm::vec3(t.x, t.y, f.z)};
                    break;
                case FaceDir::North:
                    corners = {glm::vec3(t.x, t.y, f.z), glm::vec3(t.x, f.y, f.z), glm::vec3(f.x, f.y, f.z), glm::vec3(f.x, t.y, f.z)};
                    break;
                case FaceDir::South:
                    corners = {glm::vec3(f.x, t.y, t.z), glm::vec3(f.x, f.y, t.z), glm::vec3(t.x, f.y, t.z), glm::vec3(t.x, t.y, t.z)};
                    break;
                case FaceDir::West:
                    corners = {glm::vec3(f.x, t.y, f.z), glm::vec3(f.x, f.y, f.z), glm::vec3(f.x, f.y, t.z), glm::vec3(f.x, t.y, t.z)};
                    break;
                case FaceDir::East:
                    corners = {glm::vec3(t.x, t.y, t.z), glm::vec3(t.x, f.y, t.z), glm::vec3(t.x, f.y, f.z), glm::vec3(t.x, t.y, f.z)};
                    break;
                default:
                    break;
            }

            float u0 = uv16[0] / 16.0f, v0 = uv16[1] / 16.0f;
            float u1 = uv16[2] / 16.0f, v1 = uv16[3] / 16.0f;
            std::array<glm::vec2, 4> uvs = {
                glm::vec2(u0, v0),
                glm::vec2(u0, v1),
                glm::vec2(u1, v1),
                glm::vec2(u1, v0),
            };

            if (rf.rotation != 0) {
                int steps = ((rf.rotation % 360) + 360) % 360 / 90;
                std::array<glm::vec2, 4> rotated{};
                for (int i = 0; i < 4; ++i) {
                    rotated[i] = uvs[(i + 4 - steps) % 4];
                }
                uvs = rotated;
            }

            if (uvLock && (rotX != 0 || rotY != 0)) {
                auto faceUVAxes = [](FaceDir d, glm::vec3& uAx, glm::vec3& vAx) {
                    switch (d) {
                        case FaceDir::Down:  uAx = { 1, 0, 0}; vAx = { 0, 0,-1}; break;
                        case FaceDir::Up:    uAx = { 1, 0, 0}; vAx = { 0, 0, 1}; break;
                        case FaceDir::North: uAx = {-1, 0, 0}; vAx = { 0,-1, 0}; break;
                        case FaceDir::South: uAx = { 1, 0, 0}; vAx = { 0,-1, 0}; break;
                        case FaceDir::West:  uAx = { 0, 0, 1}; vAx = { 0,-1, 0}; break;
                        case FaceDir::East:  uAx = { 0, 0,-1}; vAx = { 0,-1, 0}; break;
                        default:             uAx = { 1, 0, 0}; vAx = { 0, 1, 0}; break;
                    }
                };
                auto rotateVec = [&](glm::vec3 v) {
                    if (rotX != 0) v = rotatePointX(v + glm::vec3(0.5f), rotX) - glm::vec3(0.5f);
                    if (rotY != 0) v = rotatePointY(v + glm::vec3(0.5f), rotY) - glm::vec3(0.5f);
                    return v;
                };
                FaceDir targetDir = rotateFaceDir(dir, rotX, rotY);
                glm::vec3 uSrc, vSrc, uDst, vDst;
                faceUVAxes(dir, uSrc, vSrc);
                faceUVAxes(targetDir, uDst, vDst);
                glm::vec3 uRot = rotateVec(uSrc);
                glm::vec3 vRot = rotateVec(vSrc);
                float uu = glm::dot(uRot, uDst);
                float vu = glm::dot(vRot, uDst);
                float uvDot = glm::dot(uRot, vDst);
                float vv = glm::dot(vRot, vDst);
                for (auto& uv : uvs) {
                    float du = uv.x - 0.5f;
                    float dv = uv.y - 0.5f;
                    uv.x = 0.5f + du * uu + dv * vu;
                    uv.y = 0.5f + du * uvDot + dv * vv;
                }
            }

            // Apply per-element rotation (e.g. cross flowers/grass 45 deg)
            if (elem.hasRotation && std::abs(elem.rotAngle) > 1e-4f) {
                glm::vec3 org = elem.rotOrigin / 16.0f;
                glm::vec3 axVec(elem.rotAxis == 'x' ? 1.0f : 0.0f,
                                elem.rotAxis == 'y' ? 1.0f : 0.0f,
                                elem.rotAxis == 'z' ? 1.0f : 0.0f);
                glm::mat4 rm = glm::rotate(glm::mat4(1.0f), glm::radians(elem.rotAngle), axVec);
                float scale = elem.rotRescale ? (1.0f / std::max(0.1f, std::abs(std::cos(glm::radians(elem.rotAngle))))) : 1.0f;
                for (auto& c : corners) {
                    glm::vec3 rel = c - org;
                    rel = glm::vec3(rm * glm::vec4(rel, 0.0f));
                    if (elem.rotRescale) {
                        if (elem.rotAxis != 'x') rel.x *= scale;
                        if (elem.rotAxis != 'y') rel.y *= scale;
                        if (elem.rotAxis != 'z') rel.z *= scale;
                    }
                    c = org + rel;
                }
            }

            // Apply blockstate variant rotation (X first, then Y)
            if (rotX != 0 || rotY != 0) {
                for (auto& c : corners) {
                    if (rotX != 0) c = rotatePointX(c, rotX);
                    if (rotY != 0) c = rotatePointY(c, rotY);
                }
            }

            BakedQuad quad;
            quad.pos = corners;
            quad.uv = uvs;
            glm::vec3 e1 = corners[1] - corners[0];
            glm::vec3 e2 = corners[2] - corners[0];
            glm::vec3 n = glm::cross(e1, e2);
            float nlen = glm::length(n);
            quad.normal = (nlen > 1e-6f) ? (n / nlen) : glm::vec3(0.0f, 1.0f, 0.0f);
            quad.cullFace = rotateFaceDir(rf.cullFace, rotX, rotY);
            quad.shadeDir = rotateFaceDir(dir, rotX, rotY);
            quad.textureLayer = texLayer;
            quad.tintIndex = rf.tintIndex;
            quad.shade = elem.shade;
            out.quads.push_back(quad);
        }
    }

    // Check if single 0..1 cube covers full volume
    if (raw.elements.size() == 1 && !raw.elements[0].hasRotation) {
        const auto& e = raw.elements[0];
        if (glm::length(e.from) < 0.01f && glm::length(e.to - glm::vec3(16.0f)) < 0.01f) {
            out.isFullCube = true;
        }
    }

    return out;
}

const nlohmann::json* ModelLoader::readBlockStateJson(const std::string& blockName) const {
    auto it = blockStateJsonCache_.find(blockName);
    if (it != blockStateJsonCache_.end()) return &it->second;

    std::filesystem::path bsPath = assetsDir_ / "blockstates" / (blockName + ".json");
    if (!std::filesystem::is_regular_file(bsPath)) return nullptr;

    try {
        std::ifstream in(bsPath);
        nlohmann::json j;
        in >> j;
        auto [inserted, _] = blockStateJsonCache_.emplace(blockName, std::move(j));
        return &inserted->second;
    } catch (...) {
        return nullptr;
    }
}

BakedModel ModelLoader::loadBlockStateVariant(const std::string& blockName, const std::string& variantKey) {
    const nlohmann::json* jp = readBlockStateJson(blockName);
    if (!jp) {
        return loadModel("block/" + blockName);
    }

    try {
        const nlohmann::json& j = *jp;

        if (j.contains("variants") && j["variants"].is_object()) {
            const auto& vars = j["variants"];
            nlohmann::json chosen;
            if (!variantKey.empty() && vars.contains(variantKey)) {
                chosen = vars[variantKey];
            } else if (!variantKey.empty()) {
                // Match variant whose key contains every comma-separated predicate in variantKey
                std::vector<std::string> reqs;
                size_t start = 0;
                while (start < variantKey.size()) {
                    size_t comma = variantKey.find(',', start);
                    if (comma == std::string::npos) {
                        reqs.push_back(variantKey.substr(start));
                        break;
                    }
                    reqs.push_back(variantKey.substr(start, comma - start));
                    start = comma + 1;
                }
                for (auto it = vars.begin(); it != vars.end(); ++it) {
                    const std::string& k = it.key();
                    bool matchAll = true;
                    for (const auto& r : reqs) {
                        size_t p = k.find(r);
                        if (p == std::string::npos) { matchAll = false; break; }
                        bool leftOk = (p == 0 || k[p - 1] == ',');
                        bool rightOk = (p + r.size() == k.size() || k[p + r.size()] == ',');
                        if (!leftOk || !rightOk) { matchAll = false; break; }
                    }
                    if (matchAll) { chosen = it.value(); break; }
                }
            }
            if (chosen.is_null()) {
                if (vars.contains("")) chosen = vars[""];
                else if (!vars.empty()) chosen = vars.begin().value();
            }
            if (chosen.is_array() && !chosen.empty()) chosen = chosen[0];
            if (chosen.is_object()) {
                std::string model = chosen.value("model", "block/" + blockName);
                int rx = chosen.value("x", 0);
                int ry = chosen.value("y", 0);
                bool uvl = chosen.value("uvlock", false);
                return loadModel(model, rx, ry, uvl);
            }
        } else if (j.contains("multipart") && j["multipart"].is_array() && !j["multipart"].empty()) {
            BakedModel combined;
            auto appendApply = [&](const nlohmann::json& appIn) {
                auto app = appIn;
                if (app.is_array() && !app.empty()) app = app[0];
                if (!app.is_object()) return;
                BakedModel partM = loadModel(app.value("model", "block/" + blockName),
                                             app.value("x", 0), app.value("y", 0), app.value("uvlock", false));
                if (combined.particleLayer == 0) combined.particleLayer = partM.particleLayer;
                combined.ambientOcclusion = partM.ambientOcclusion;
                for (auto& q : partM.quads) combined.quads.push_back(std::move(q));
            };

            // Merge unconditional parts + wall posts + East/West bar/fence/wall arms
            for (const auto& part : j["multipart"]) {
                if (!part.contains("apply")) continue;
                if (!part.contains("when")) {
                    appendApply(part["apply"]);
                } else if (part["when"].is_object()) {
                    const auto& w = part["when"];
                    if (w.size() == 1 &&
                        ((w.contains("up") && w["up"] == "true") ||
                         (w.contains("west") && (w["west"] == "true" || w["west"] == "low")) ||
                         (w.contains("east") && (w["east"] == "true" || w["east"] == "low")))) {
                        appendApply(part["apply"]);
                    }
                }
            }
            if (!combined.quads.empty()) return combined;

            for (const auto& part : j["multipart"]) {
                if (part.contains("apply")) {
                    appendApply(part["apply"]);
                    if (!combined.quads.empty()) return combined;
                }
            }
        }
    } catch (...) {
    }

    return loadModel("block/" + blockName);
}

bool ModelLoader::loadMultipartParts(const std::string& blockName, MultipartBlockModels& out) {
    out = {};
    const nlohmann::json* jp = readBlockStateJson(blockName);
    if (!jp) return false;

    try {
        const nlohmann::json& j = *jp;
        if (!j.contains("multipart") || !j["multipart"].is_array()) return false;

        auto parseVal = [](const nlohmann::json& v) -> int8_t {
            if (v.is_boolean()) return v.get<bool>() ? 1 : 0;
            if (!v.is_string()) return -1;
            const std::string s = v.get<std::string>();
            if (s == "true" || s == "low") return 1;
            if (s == "false" || s == "none") return 0;
            if (s == "tall") return 2;
            return -1;
        };

        for (const auto& part : j["multipart"]) {
            if (!part.contains("apply")) continue;
            auto app = part["apply"];
            if (app.is_array() && !app.empty()) app = app[0];
            if (!app.is_object()) continue;

            MultipartClause cl;
            bool okWhen = true;
            if (part.contains("when")) {
                const auto& w = part["when"];
                if (!w.is_object()) okWhen = false;
                else if (w.contains("OR") || w.contains("AND")) okWhen = false;
                else {
                    for (auto it = w.begin(); it != w.end(); ++it) {
                        int8_t pv = parseVal(it.value());
                        if (pv < 0) { okWhen = false; break; }
                        if (it.key() == "north") cl.reqN = pv;
                        else if (it.key() == "south") cl.reqS = pv;
                        else if (it.key() == "west") cl.reqW = pv;
                        else if (it.key() == "east") cl.reqE = pv;
                        else if (it.key() == "up") { cl.reqUp = pv; out.isWall = true; }
                        else { okWhen = false; break; }
                        if (pv == 2) out.isWall = true;
                    }
                }
            }
            if (!okWhen) continue;

            cl.model = loadModel(app.value("model", "block/" + blockName),
                                 app.value("x", 0), app.value("y", 0), app.value("uvlock", false));
            if (!cl.model.quads.empty()) {
                out.clauses.push_back(std::move(cl));
            }
        }
        return !out.clauses.empty();
    } catch (...) {
        return false;
    }
}

DisplayTransform ModelLoader::getBlockGuiTransform(const std::string& blockName) const {
    DisplayTransform out;
    out.rotation = {30.0f, 225.0f, 0.0f};
    out.scale = {0.625f, 0.625f, 0.625f};
    out.present = true;

    std::vector<std::string> chain;
    std::string cur = "block/" + blockName;
    for (int d = 0; d < 16 && !cur.empty(); ++d) {
        chain.push_back(normalizeModelName(cur));
        const nlohmann::json* jm = readModelJson(cur);
        if (!jm || !jm->contains("parent") || !(*jm)["parent"].is_string()) break;
        std::string par = (*jm)["parent"].get<std::string>();
        if (par == "builtin/generated" || par == "builtin/entity") break;
        cur = par;
    }
    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const nlohmann::json* jm = readModelJson(*it);
        if (jm && jm->contains("display") && (*jm)["display"].is_object() &&
            (*jm)["display"].contains("gui") && (*jm)["display"]["gui"].is_object()) {
            const auto& g = (*jm)["display"]["gui"];
            if (g.contains("rotation") && g["rotation"].size() == 3)
                out.rotation = glm::vec3(g["rotation"][0], g["rotation"][1], g["rotation"][2]);
            if (g.contains("translation") && g["translation"].size() == 3)
                out.translation = glm::vec3(g["translation"][0], g["translation"][1], g["translation"][2]);
            if (g.contains("scale") && g["scale"].size() == 3)
                out.scale = glm::vec3(g["scale"][0], g["scale"][1], g["scale"][2]);
        }
    }
    return out;
}

int ModelLoader::extractModelTextureLayer(const std::string& modelName) {
    if (!atlas_ || modelName.empty()) return 0;
    RawModel raw = resolveModelChain(modelName);
    if (raw.textures.empty()) return 0;

    static const char* kPriority[] = {
        "layer0", "texture", "all", "front", "side", "top", "end",
        "bottom", "wool", "stem", "cross", "particle"
    };
    for (const char* key : kPriority) {
        auto it = raw.textures.find(key);
        if (it == raw.textures.end()) continue;
        std::string resolved = resolveTextureRef(it->second, raw.textures);
        if (!resolved.empty()) {
            int l = atlas_->registerTexture(resolved);
            if (l != 0) return l;
        }
    }
    for (const auto& [k, v] : raw.textures) {
        (void)k;
        std::string resolved = resolveTextureRef(v, raw.textures);
        if (!resolved.empty()) {
            int l = atlas_->registerTexture(resolved);
            if (l != 0) return l;
        }
    }
    return 0;
}

int ModelLoader::extractItemJsonTextureLayer(const std::string& itemId) {
    if (!atlas_ || itemId.empty()) return 0;
    std::filesystem::path itemJsonPath = assetsDir_ / "items" / (itemId + ".json");
    if (std::filesystem::is_regular_file(itemJsonPath)) {
        try {
            std::ifstream in(itemJsonPath);
            nlohmann::json j;
            in >> j;
            std::vector<std::string> modelPaths;
            auto collect = [&](auto& self, const nlohmann::json& node, int depth) -> void {
                if (depth > 16 || !node.is_object()) return;
                static const char* kObjKeys[] = {"fallback", "on_false", "base", "model", "on_true"};
                for (const char* k : kObjKeys) {
                    if (!node.contains(k)) continue;
                    const auto& v = node[k];
                    if (v.is_string()) {
                        modelPaths.push_back(v.get<std::string>());
                    } else if (v.is_object()) {
                        self(self, v, depth + 1);
                    }
                }
                static const char* kArrKeys[] = {"models", "entries", "cases"};
                for (const char* k : kArrKeys) {
                    if (node.contains(k) && node[k].is_array() && !node[k].empty()) {
                        self(self, node[k][0], depth + 1);
                    }
                }
            };
            collect(collect, j, 0);
            for (const auto& mp : modelPaths) {
                int l = extractModelTextureLayer(mp);
                if (l != 0) return l;
            }
        } catch (...) {
        }
    }

    static const char* kSubDirs[] = {"item/", "block/"};
    for (const char* dir : kSubDirs) {
        int l = atlas_->registerTexture(std::string(dir) + itemId);
        if (l != 0) return l;
    }
    int fbTop = atlas_->registerTexture("block/" + itemId + "_top");
    if (fbTop != 0) return fbTop;
    int fbFront = atlas_->registerTexture("block/" + itemId + "_front");
    if (fbFront != 0) return fbFront;
    return atlas_->registerTexture("block/" + itemId + "_side");
}

ItemDisplayProfile ModelLoader::getItemDisplayProfile(const std::string& itemId) const {
    auto cacheIt = displayProfileCache_.find(itemId);
    if (cacheIt != displayProfileCache_.end()) return cacheIt->second;

    ItemDisplayProfile prof;
    auto parseVec3 = [](const nlohmann::json& j, const char* key, glm::vec3& out) {
        if (j.contains(key) && j[key].is_array() && j[key].size() == 3) {
            out = glm::vec3(j[key][0].get<float>(), j[key][1].get<float>(), j[key][2].get<float>());
        }
    };
    auto parseDT = [&](const nlohmann::json& disp, const char* name, DisplayTransform& dst) {
        if (!disp.contains(name) || !disp[name].is_object()) return;
        const auto& dj = disp[name];
        dst.present = true;
        parseVec3(dj, "rotation", dst.rotation);
        parseVec3(dj, "translation", dst.translation);
        parseVec3(dj, "scale", dst.scale);
    };

    std::string modelName = "item/" + itemId;
    std::filesystem::path itemJsonPath = assetsDir_ / "items" / (itemId + ".json");
    if (std::filesystem::is_regular_file(itemJsonPath)) {
        try {
            std::ifstream in(itemJsonPath);
            nlohmann::json ij;
            in >> ij;
            std::function<std::string(const nlohmann::json&, int)> findModel =
                [&](const nlohmann::json& node, int depth) -> std::string {
                if (depth > 16 || !node.is_object()) return "";
                for (const char* k : {"fallback", "on_false", "base", "model"}) {
                    if (!node.contains(k)) continue;
                    if (node[k].is_string()) return node[k].get<std::string>();
                    if (node[k].is_object()) {
                        std::string s = findModel(node[k], depth + 1);
                        if (!s.empty()) return s;
                    }
                }
                for (const char* k : {"models", "entries", "cases"}) {
                    if (node.contains(k) && node[k].is_array() && !node[k].empty()) {
                        std::string s = findModel(node[k][0], depth + 1);
                        if (!s.empty()) return s;
                    }
                }
                return "";
            };
            std::string found = findModel(ij, 0);
            if (!found.empty()) modelName = found;
        } catch (...) {
        }
    }

    // Walk model parent chain from root down so child display entries override parent entries cleanly
    std::vector<std::string> chain;
    std::string cur = modelName;
    for (int d = 0; d < 16 && !cur.empty(); ++d) {
        chain.push_back(normalizeModelName(cur));
        const nlohmann::json* jm = readModelJson(cur);
        if (!jm || !jm->contains("parent") || !(*jm)["parent"].is_string()) break;
        std::string par = (*jm)["parent"].get<std::string>();
        if (par == "builtin/generated" || par == "builtin/entity") break;
        cur = par;
    }
    if (chain.empty() || !readModelJson(chain.front())) {
        std::string blkTest = "block/" + itemId;
        if (readModelJson(blkTest)) {
            chain.clear();
            cur = blkTest;
            for (int d = 0; d < 16 && !cur.empty(); ++d) {
                chain.push_back(normalizeModelName(cur));
                const nlohmann::json* jm = readModelJson(cur);
                if (!jm || !jm->contains("parent") || !(*jm)["parent"].is_string()) break;
                cur = (*jm)["parent"].get<std::string>();
            }
        }
    }

    for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
        const std::string& nm = *it;
        if (nm == "item/shield" || nm == "item/shield_blocking") prof.style = ItemHeldStyle::Shield;
        else if (nm == "item/bow") prof.style = ItemHeldStyle::Bow;
        else if (nm == "item/crossbow") prof.style = ItemHeldStyle::Crossbow;
        else if (nm.rfind("item/handheld", 0) == 0 && prof.style == ItemHeldStyle::Generated) prof.style = ItemHeldStyle::Handheld;
        else if (nm == "block/block" && prof.style == ItemHeldStyle::Generated) prof.style = ItemHeldStyle::Block;

        const nlohmann::json* jm = readModelJson(nm);
        if (jm && jm->contains("display") && (*jm)["display"].is_object()) {
            const auto& disp = (*jm)["display"];
            parseDT(disp, "firstperson_righthand", prof.fpRight);
            parseDT(disp, "firstperson_lefthand", prof.fpLeft);
            parseDT(disp, "thirdperson_righthand", prof.tpRight);
            parseDT(disp, "thirdperson_lefthand", prof.tpLeft);
            parseDT(disp, "gui", prof.gui);
            parseDT(disp, "ground", prof.ground);
            parseDT(disp, "head", prof.head);
        }
    }

    if (itemId == "shield") prof.style = ItemHeldStyle::Shield;
    else if (itemId == "bow") prof.style = ItemHeldStyle::Bow;
    else if (itemId == "crossbow") prof.style = ItemHeldStyle::Crossbow;
    else if (itemId == "trident" || itemId == "blaze_rod" || itemId == "breeze_rod" ||
             itemId == "mace" || itemId == "stick" || itemId == "bone") {
        prof.style = ItemHeldStyle::Handheld;
    }

    displayProfileCache_[itemId] = prof;
    return prof;
}

} // namespace mc
