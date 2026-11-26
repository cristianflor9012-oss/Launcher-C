#include "assets/ModLoader.hpp"
#include "core/Logger.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <nlohmann/json.hpp>

namespace mc {

namespace {
void parseHexColor(const std::string& hex, uint8_t& r, uint8_t& g, uint8_t& b) {
    r = 180; g = 110; b = 220;
    std::string s = hex;
    if (!s.empty() && s[0] == '#') s = s.substr(1);
    if (s.size() == 6) {
        try {
            unsigned long v = std::stoul(s, nullptr, 16);
            r = static_cast<uint8_t>((v >> 16) & 0xFF);
            g = static_cast<uint8_t>((v >> 8) & 0xFF);
            b = static_cast<uint8_t>(v & 0xFF);
        } catch (...) {
        }
    }
}

int registerModTexture(TextureAtlas& atlas, const std::string& key,
                       const std::filesystem::path& baseDir, const nlohmann::json& j, bool gemShape) {
    if (j.contains("texture") && j["texture"].is_string()) {
        std::string rel = j["texture"].get<std::string>();
        std::filesystem::path p = baseDir / rel;
        if (std::filesystem::is_regular_file(p)) {
            int l = atlas.registerExternalPng(key, p);
            if (l != 0) return l;
        }
        int vanilla = atlas.registerTexture(rel);
        if (vanilla != 0) return vanilla;
    }
    uint8_t r = 200, g = 80, b = 120;
    parseHexColor(j.value("color", "#D946EF"), r, g, b);
    return atlas.registerProceduralTile(key, r, g, b, gemShape);
}

void processManifest(const nlohmann::json& j, const std::filesystem::path& baseDir,
                     const std::string& fallbackId, LoadedMod& meta,
                     BlockRegistry& blocks, TextureAtlas& atlas,
                     RecipeManager& recipes, AdvancementManager& advancements) {
    meta.id = j.value("id", fallbackId);
    meta.name = j.value("name", meta.id);
    meta.version = j.value("version", "1.0");
    meta.description = j.value("description", "");

    if (j.contains("blocks") && j["blocks"].is_array()) {
        for (const auto& bj : j["blocks"]) {
            if (!bj.is_object()) continue;
            std::string bid = bj.value("id", "");
            if (bid.empty()) continue;
            if (auto c = bid.find(':'); c != std::string::npos) bid = bid.substr(c + 1);
            int texLayer = registerModTexture(atlas, "modblock/" + meta.id + "/" + bid, baseDir, bj, false);
            BlockDef bd;
            bd.name = bid;
            bd.langKey = bj.value("name", bid);
            bd.soundGroup = bj.value("sound", "stone");
            bd.hardness = bj.value("hardness", 2.0f);
            bd.resistance = bj.value("resistance", 6.0f);
            bd.solid = bj.value("solid", true);
            bd.opaque = bj.value("opaque", bd.solid);
            bd.lightFilter = bd.opaque ? 15 : 0;
            bd.lightEmit = static_cast<uint8_t>(std::clamp(bj.value("light", 0), 0, 15));
            bd.dropItem = bj.value("drop", bid);
            bd.dropCount = bj.value("dropCount", 1);
            blocks.registerCustomBlock(std::move(bd), texLayer, true, &atlas);
            ++meta.blocksAdded;
        }
    }

    if (j.contains("items") && j["items"].is_array()) {
        for (const auto& ij : j["items"]) {
            if (!ij.is_object()) continue;
            std::string iid = ij.value("id", "");
            if (iid.empty()) continue;
            if (auto c = iid.find(':'); c != std::string::npos) iid = iid.substr(c + 1);
            int texLayer = registerModTexture(atlas, "moditem/" + meta.id + "/" + iid, baseDir, ij, true);
            ItemDef it;
            it.id = iid;
            it.langKey = ij.value("name", iid);
            it.maxStack = std::clamp(ij.value("maxStack", 64), 1, 64);
            it.attackDamage = ij.value("attackDamage", 1.0f);
            it.miningSpeed = ij.value("miningSpeed", 1.0f);
            it.foodRestore = ij.value("food", 0);
            it.category = ij.value("category", "Resources");
            blocks.registerCustomItem(std::move(it), texLayer);
            ++meta.itemsAdded;
        }
    }

    if (j.contains("recipes") && j["recipes"].is_array()) {
        int rIdx = 0;
        for (const auto& rj : j["recipes"]) {
            std::string rname = "mod:" + meta.id + "/r_" + std::to_string(rIdx++);
            if (rj.is_object() && recipes.parseRecipeJson(rj, rname)) {
                ++meta.recipesAdded;
            }
        }
    }

    if (j.contains("advancements") && j["advancements"].is_array()) {
        int aIdx = 0;
        for (const auto& aj : j["advancements"]) {
            if (!aj.is_object()) continue;
            std::string aid = aj.value("id", "adventure/mod_" + meta.id + "_" + std::to_string(aIdx++));
            nlohmann::json norm = aj;
            if (!norm.contains("display")) {
                norm["display"] = {
                    {"title", aj.value("title", aid)},
                    {"description", aj.value("description", "")},
                    {"icon", {{"id", aj.value("icon", "diamond")}}},
                    {"frame", aj.value("frame", "task")}
                };
            }
            if (!norm.contains("criteria") && aj.contains("item") && aj["item"].is_string()) {
                norm["criteria"] = {
                    {"has_mod_item", {
                        {"trigger", "minecraft:inventory_changed"},
                        {"conditions", {{"items", {aj["item"].get<std::string>()}}}}
                    }}
                };
            }
            if (advancements.addAdvancementJson(aid, norm, recipes.itemTags())) {
                ++meta.advancementsAdded;
            }
        }
    }
}

void scanDatapackTree(const std::filesystem::path& dataDir, LoadedMod& meta,
                      RecipeManager& recipes, AdvancementManager& advancements) {
    if (!std::filesystem::is_directory(dataDir)) return;
    std::error_code ec;
    for (const auto& nsEntry : std::filesystem::directory_iterator(dataDir, ec)) {
        if (!nsEntry.is_directory()) continue;
        std::filesystem::path recDir = nsEntry.path() / "recipe";
        if (std::filesystem::is_directory(recDir, ec)) {
            for (const auto& rf : std::filesystem::recursive_directory_iterator(recDir, ec)) {
                if (!rf.is_regular_file() || rf.path().extension() != ".json") continue;
                try {
                    std::ifstream in(rf.path());
                    nlohmann::json rj;
                    in >> rj;
                    if (recipes.parseRecipeJson(rj, rf.path().stem().string())) ++meta.recipesAdded;
                } catch (...) {
                }
            }
        }
        std::filesystem::path advDir = nsEntry.path() / "advancement";
        if (std::filesystem::is_directory(advDir, ec)) {
            for (const auto& af : std::filesystem::recursive_directory_iterator(advDir, ec)) {
                if (!af.is_regular_file() || af.path().extension() != ".json") continue;
                try {
                    std::ifstream in(af.path());
                    nlohmann::json aj;
                    in >> aj;
                    std::string rel = std::filesystem::relative(af.path(), advDir).generic_string();
                    if (rel.size() > 5 &&
                        advancements.addAdvancementJson(rel.substr(0, rel.size() - 5), aj, recipes.itemTags())) {
                        ++meta.advancementsAdded;
                    }
                } catch (...) {
                }
            }
        }
    }
}
} // namespace

std::vector<LoadedMod> ModLoader::loadAll(const std::filesystem::path& modsDir,
                                          BlockRegistry& blocks,
                                          TextureAtlas& atlas,
                                          RecipeManager& recipes,
                                          AdvancementManager& advancements) {
    std::vector<LoadedMod> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(modsDir, ec)) {
        return out;
    }

    std::vector<std::filesystem::path> entries;
    for (const auto& e : std::filesystem::directory_iterator(modsDir, ec)) {
        entries.push_back(e.path());
    }
    std::sort(entries.begin(), entries.end());

    for (const auto& p : entries) {
        if (std::filesystem::is_regular_file(p, ec) && p.extension() == ".json") {
            try {
                std::ifstream in(p);
                nlohmann::json j;
                in >> j;
                LoadedMod m;
                m.sourcePath = p.filename().string();
                processManifest(j, modsDir, p.stem().string(), m, blocks, atlas, recipes, advancements);
                out.push_back(std::move(m));
            } catch (...) {
            }
        } else if (std::filesystem::is_directory(p, ec)) {
            LoadedMod m;
            m.id = p.filename().string();
            m.name = m.id;
            m.sourcePath = p.filename().string() + "/";
            bool valid = false;

            std::filesystem::path modJson = p / "mod.json";
            if (std::filesystem::is_regular_file(modJson, ec)) {
                try {
                    std::ifstream in(modJson);
                    nlohmann::json j;
                    in >> j;
                    processManifest(j, p, m.id, m, blocks, atlas, recipes, advancements);
                    valid = true;
                } catch (...) {
                }
            }
            if (std::filesystem::is_directory(p / "data", ec)) {
                scanDatapackTree(p / "data", m, recipes, advancements);
                valid = true;
            }
            if (valid) out.push_back(std::move(m));
        }
    }

    if (!out.empty()) {
        advancements.finalizeLayout();
        Logger::info("ModLoader loaded " + std::to_string(out.size()) + " mod/datapack entry(s)");
    }
    return out;
}

} // namespace mc
