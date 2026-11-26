#include "assets/RecipeManager.hpp"
#include "core/Logger.hpp"

#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

namespace mc {

std::string RecipeManager::stripNamespace(const std::string& id) {
    if (id.rfind("minecraft:", 0) == 0) return id.substr(10);
    return id;
}

void RecipeManager::init(const std::filesystem::path& mcDataDir) {
    dataDir_ = mcDataDir;
    itemTags_.clear();
    craftingRecipes_.clear();
    smeltingRecipes_.clear();
    stonecuttingRecipes_.clear();
    smithingRecipes_.clear();
    hasRepairRecipe_ = false;

    loadAllTags();

    std::filesystem::path recDir = dataDir_ / "recipe";
    if (!std::filesystem::is_directory(recDir)) return;

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(recDir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());

    for (const auto& fpath : files) {
        try {
            std::ifstream in(fpath);
            nlohmann::json j;
            in >> j;
            parseRecipeJson(j, fpath.stem().string());
        } catch (...) {
        }
    }

    Logger::info("RecipeManager loaded: " + std::to_string(craftingRecipes_.size()) +
                 " crafting, " + std::to_string(smeltingRecipes_.size()) +
                 " smelting, " + std::to_string(stonecuttingRecipes_.size()) +
                 " stonecutting, " + std::to_string(smithingRecipes_.size()) +
                 " smithing (total=" + std::to_string(totalRecipeCount() + (hasRepairRecipe_ ? 1 : 0)) + ")");
}

bool RecipeManager::parseRecipeJson(const nlohmann::json& j, const std::string& rname) {
    if (!j.is_object()) return false;
    std::string type = stripNamespace(j.value("type", "crafting_shaped"));

    auto extractResult = [&](const nlohmann::json& res, std::string& outId, int& outCount) {
        if (res.is_string()) {
            outId = stripNamespace(res.get<std::string>());
            outCount = 1;
        } else if (res.is_object()) {
            outId = stripNamespace(res.value("id", res.value("item", "")));
            outCount = res.value("count", 1);
        }
    };

    if (type == "crafting_shaped") {
        if (!j.contains("pattern") || !j.contains("key") || !j.contains("result")) return false;
        const auto& pat = j["pattern"];
        const auto& key = j["key"];
        if (!pat.is_array() || pat.empty()) return false;

        CraftingRecipe r;
        r.recipeId = rname;
        r.shaped = true;
        r.height = static_cast<int>(pat.size());
        r.width = 0;
        for (const auto& row : pat) {
            if (row.is_string()) r.width = std::max(r.width, static_cast<int>(row.get<std::string>().size()));
        }
        if (r.width <= 0 || r.width > 3 || r.height > 3) return false;

        r.pattern.resize(static_cast<size_t>(r.width * r.height));
        r.hasSlot.assign(static_cast<size_t>(r.width * r.height), false);

        for (int y = 0; y < r.height; ++y) {
            std::string row = pat[y].get<std::string>();
            for (int x = 0; x < static_cast<int>(row.size()); ++x) {
                char ch = row[x];
                if (ch == ' ') continue;
                std::string chStr(1, ch);
                if (!key.contains(chStr)) return false;
                size_t idx = static_cast<size_t>(y * r.width + x);
                r.hasSlot[idx] = true;
                r.pattern[idx] = parseIngredient(key[chStr]);
                if (r.pattern[idx].acceptedIds.empty()) return false;
            }
        }
        extractResult(j["result"], r.resultId, r.resultCount);
        if (r.resultId.empty()) return false;
        craftingRecipes_.push_back(std::move(r));
        return true;

    } else if (type == "crafting_shapeless") {
        if (!j.contains("ingredients") || !j.contains("result")) return false;
        const auto& ings = j["ingredients"];
        if (!ings.is_array() || ings.empty() || ings.size() > 9) return false;

        CraftingRecipe r;
        r.recipeId = rname;
        r.shaped = false;
        for (const auto& ing : ings) {
            RecipeIngredient ri = parseIngredient(ing);
            if (ri.acceptedIds.empty()) return false;
            r.pattern.push_back(std::move(ri));
        }
        extractResult(j["result"], r.resultId, r.resultCount);
        if (r.resultId.empty()) return false;
        craftingRecipes_.push_back(std::move(r));
        return true;

    } else if (type == "crafting_transmute" || type == "crafting_dye" ||
               type == "crafting_special_bookcloning" || type == "crafting_special_firework_star_fade" ||
               type == "crafting_special_shielddecoration" || type == "crafting_special_mapextending" ||
               type == "crafting_special_bannerduplicate" || type == "crafting_special_firework_rocket" ||
               type == "crafting_special_firework_star") {
        CraftingRecipe r;
        r.recipeId = rname;
        r.shaped = false;
        if (type == "crafting_transmute") {
            if (j.contains("input")) r.pattern.push_back(parseIngredient(j["input"]));
            if (j.contains("material")) r.pattern.push_back(parseIngredient(j["material"]));
        } else if (type == "crafting_dye" || type == "crafting_special_firework_star_fade") {
            if (j.contains("target")) r.pattern.push_back(parseIngredient(j["target"]));
            if (j.contains("dye")) r.pattern.push_back(parseIngredient(j["dye"]));
        } else if (type == "crafting_special_bookcloning") {
            if (j.contains("source")) r.pattern.push_back(parseIngredient(j["source"]));
            if (j.contains("material")) r.pattern.push_back(parseIngredient(j["material"]));
        } else if (type == "crafting_special_shielddecoration") {
            if (j.contains("target")) r.pattern.push_back(parseIngredient(j["target"]));
            if (j.contains("banner")) r.pattern.push_back(parseIngredient(j["banner"]));
        } else if (type == "crafting_special_mapextending") {
            if (j.contains("map")) r.pattern.push_back(parseIngredient(j["map"]));
            if (j.contains("material")) r.pattern.push_back(parseIngredient(j["material"]));
            r.resultId = "filled_map";
            r.resultCount = 1;
        } else if (type == "crafting_special_bannerduplicate") {
            if (j.contains("banner")) {
                RecipeIngredient bIng = parseIngredient(j["banner"]);
                r.pattern.push_back(bIng);
                r.pattern.push_back(bIng);
            }
        } else if (type == "crafting_special_firework_rocket") {
            if (j.contains("shell")) r.pattern.push_back(parseIngredient(j["shell"]));
            if (j.contains("fuel")) r.pattern.push_back(parseIngredient(j["fuel"]));
        } else if (type == "crafting_special_firework_star") {
            if (j.contains("fuel")) r.pattern.push_back(parseIngredient(j["fuel"]));
            if (j.contains("dye")) r.pattern.push_back(parseIngredient(j["dye"]));
        }
        if (j.contains("result") && r.resultId.empty()) {
            extractResult(j["result"], r.resultId, r.resultCount);
        }
        if (!r.pattern.empty() && !r.resultId.empty()) {
            craftingRecipes_.push_back(std::move(r));
            return true;
        }

    } else if (type == "crafting_decorated_pot") {
        CraftingRecipe r;
        r.recipeId = rname;
        r.shaped = true;
        r.width = 3;
        r.height = 3;
        r.pattern.resize(9);
        r.hasSlot.assign(9, false);
        r.hasSlot[1] = true; r.pattern[1] = parseIngredient(j["back"]);
        r.hasSlot[3] = true; r.pattern[3] = parseIngredient(j["left"]);
        r.hasSlot[5] = true; r.pattern[5] = parseIngredient(j["right"]);
        r.hasSlot[7] = true; r.pattern[7] = parseIngredient(j["front"]);
        extractResult(j["result"], r.resultId, r.resultCount);
        if (!r.resultId.empty()) {
            craftingRecipes_.push_back(std::move(r));
            return true;
        }

    } else if (type == "crafting_imbue") {
        CraftingRecipe r;
        r.recipeId = rname;
        r.shaped = true;
        r.width = 3;
        r.height = 3;
        r.pattern.resize(9);
        r.hasSlot.assign(9, true);
        RecipeIngredient matIng = parseIngredient(j["material"]);
        RecipeIngredient srcIng = parseIngredient(j["source"]);
        for (int i = 0; i < 9; ++i) r.pattern[i] = (i == 4) ? srcIng : matIng;
        extractResult(j["result"], r.resultId, r.resultCount);
        if (!r.resultId.empty()) {
            craftingRecipes_.push_back(std::move(r));
            return true;
        }

    } else if (type == "crafting_special_repairitem") {
        hasRepairRecipe_ = true;
        return true;

    } else if (type == "smelting" || type == "blasting" || type == "smoking" || type == "campfire_cooking") {
        if (!j.contains("ingredient") || !j.contains("result")) return false;
        SmeltingRecipe sr;
        sr.kind = (type == "smelting") ? CookKind::Smelting
                : (type == "blasting") ? CookKind::Blasting
                : (type == "smoking") ? CookKind::Smoking
                                      : CookKind::Campfire;
        sr.input = parseIngredient(j["ingredient"]);
        extractResult(j["result"], sr.resultId, sr.resultCount);
        if (!sr.input.acceptedIds.empty() && !sr.resultId.empty()) {
            smeltingRecipes_.push_back(std::move(sr));
            return true;
        }

    } else if (type == "stonecutting") {
        if (!j.contains("ingredient") || !j.contains("result")) return false;
        StonecuttingRecipe sc;
        sc.input = parseIngredient(j["ingredient"]);
        extractResult(j["result"], sc.resultId, sc.resultCount);
        if (!sc.input.acceptedIds.empty() && !sc.resultId.empty()) {
            stonecuttingRecipes_.push_back(std::move(sc));
            return true;
        }

    } else if (type == "smithing_transform" || type == "smithing_trim") {
        SmithingRecipe sm;
        sm.isTrim = (type == "smithing_trim");
        if (j.contains("template")) sm.tmpl = parseIngredient(j["template"]);
        if (j.contains("base")) sm.base = parseIngredient(j["base"]);
        if (j.contains("addition")) sm.addition = parseIngredient(j["addition"]);
        if (sm.isTrim) {
            sm.pattern = stripNamespace(j.value("pattern", rname));
            if (!sm.tmpl.acceptedIds.empty() && !sm.base.acceptedIds.empty() && !sm.addition.acceptedIds.empty()) {
                smithingRecipes_.push_back(std::move(sm));
                return true;
            }
        } else {
            if (j.contains("result")) {
                int tmpCount = 1;
                extractResult(j["result"], sm.resultId, tmpCount);
            }
            if (!sm.tmpl.acceptedIds.empty() && !sm.base.acceptedIds.empty() &&
                !sm.addition.acceptedIds.empty() && !sm.resultId.empty()) {
                smithingRecipes_.push_back(std::move(sm));
                return true;
            }
        }
    }
    return false;
}

void RecipeManager::loadAllTags() {
    std::filesystem::path tagDir = dataDir_ / "tags" / "item";
    if (!std::filesystem::is_directory(tagDir)) return;

    std::unordered_map<std::string, nlohmann::json> rawTags;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(tagDir)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
        std::string rel = std::filesystem::relative(entry.path(), tagDir).generic_string();
        std::string tagName = rel.substr(0, rel.size() - 5);
        try {
            std::ifstream in(entry.path());
            nlohmann::json j;
            in >> j;
            rawTags[tagName] = std::move(j);
        } catch (...) {
        }
    }

    auto resolve = [&](auto& self, const std::string& tagName, std::unordered_set<std::string>& out, int depth) -> void {
        if (depth > 8) return;
        auto cached = itemTags_.find(tagName);
        if (cached != itemTags_.end()) {
            out.insert(cached->second.begin(), cached->second.end());
            return;
        }
        auto rawIt = rawTags.find(tagName);
        if (rawIt == rawTags.end() || !rawIt->second.contains("values")) return;
        std::unordered_set<std::string> resolved;
        for (const auto& val : rawIt->second["values"]) {
            std::string s;
            if (val.is_string()) s = val.get<std::string>();
            else if (val.is_object() && val.contains("id")) s = val["id"].get<std::string>();
            if (s.empty()) continue;
            if (s[0] == '#') {
                std::string subTag = stripNamespace(s.substr(1));
                self(self, subTag, resolved, depth + 1);
            } else {
                resolved.insert(stripNamespace(s));
            }
        }
        itemTags_[tagName] = resolved;
        out.insert(resolved.begin(), resolved.end());
    };

    for (const auto& [name, _] : rawTags) {
        std::unordered_set<std::string> tmp;
        resolve(resolve, name, tmp, 0);
    }
}

void RecipeManager::resolveTagRecursive(const std::string& tagName, std::unordered_set<std::string>& out, int depth) {
    (void)depth;
    auto it = itemTags_.find(tagName);
    if (it != itemTags_.end()) {
        out.insert(it->second.begin(), it->second.end());
    }
}

RecipeIngredient RecipeManager::parseIngredient(const nlohmann::json& j) const {
    RecipeIngredient ri;
    auto addOne = [&](const std::string& item) {
        if (!item.empty() && ri.acceptedIds.insert(item).second) {
            ri.displayIds.push_back(item);
        }
    };
    auto addStr = [&](const std::string& s) {
        if (s.empty()) return;
        if (s[0] == '#') {
            std::string tag = stripNamespace(s.substr(1));
            auto it = itemTags_.find(tag);
            if (it != itemTags_.end()) {
                std::vector<std::string> sorted(it->second.begin(), it->second.end());
                std::sort(sorted.begin(), sorted.end());
                for (const auto& item : sorted) addOne(item);
            }
        } else {
            addOne(stripNamespace(s));
        }
    };

    if (j.is_string()) {
        addStr(j.get<std::string>());
    } else if (j.is_array()) {
        for (const auto& elem : j) {
            if (elem.is_string()) addStr(elem.get<std::string>());
            else if (elem.is_object()) {
                if (elem.contains("item")) addStr(elem["item"].get<std::string>());
                if (elem.contains("tag")) addStr("#" + elem["tag"].get<std::string>());
            }
        }
    } else if (j.is_object()) {
        if (j.contains("item")) addStr(j["item"].get<std::string>());
        if (j.contains("tag")) addStr("#" + j["tag"].get<std::string>());
    }
    return ri;
}

bool RecipeManager::matchShapedAt(const CraftingRecipe& r, const std::vector<std::string>& grid, int gridDim, int ox, int oy, bool mirror) const {
    for (int gy = 0; gy < gridDim; ++gy) {
        for (int gx = 0; gx < gridDim; ++gx) {
            const std::string& item = grid[static_cast<size_t>(gy * gridDim + gx)];
            int rx = gx - ox;
            int ry = gy - oy;
            bool inBox = (rx >= 0 && rx < r.width && ry >= 0 && ry < r.height);
            if (!inBox) {
                if (!item.empty()) return false;
                continue;
            }
            int px = mirror ? (r.width - 1 - rx) : rx;
            size_t pidx = static_cast<size_t>(ry * r.width + px);
            if (r.hasSlot[pidx]) {
                if (!r.pattern[pidx].matches(item)) return false;
            } else {
                if (!item.empty()) return false;
            }
        }
    }
    return true;
}

RecipeManager::MatchResult RecipeManager::matchCrafting(const std::vector<std::string>& grid, int gridDim) const {
    std::vector<std::string> nonEmpty;
    for (const auto& s : grid) {
        if (!s.empty()) nonEmpty.push_back(s);
    }
    if (nonEmpty.empty()) return {};

    for (const auto& r : craftingRecipes_) {
        if (r.shaped) {
            if (r.width > gridDim || r.height > gridDim) continue;
            for (int oy = 0; oy <= gridDim - r.height; ++oy) {
                for (int ox = 0; ox <= gridDim - r.width; ++ox) {
                    if (matchShapedAt(r, grid, gridDim, ox, oy, false) ||
                        (r.width > 1 && matchShapedAt(r, grid, gridDim, ox, oy, true))) {
                        return {true, r.resultId, r.resultCount};
                    }
                }
            }
        } else {
            if (r.pattern.size() != nonEmpty.size()) continue;
            std::vector<bool> used(nonEmpty.size(), false);
            bool allMatched = true;
            for (const auto& ing : r.pattern) {
                bool foundIng = false;
                for (size_t i = 0; i < nonEmpty.size(); ++i) {
                    if (!used[i] && ing.matches(nonEmpty[i])) {
                        used[i] = true;
                        foundIng = true;
                        break;
                    }
                }
                if (!foundIng) {
                    allMatched = false;
                    break;
                }
            }
            if (allMatched) {
                return {true, r.resultId, r.resultCount};
            }
        }
    }

    if (hasRepairRecipe_ && nonEmpty.size() == 2 && nonEmpty[0] == nonEmpty[1]) {
        const std::string& s = nonEmpty[0];
        auto ew = [&](const char* suf) {
            size_t len = std::char_traits<char>::length(suf);
            return s.size() >= len && s.compare(s.size() - len, len, suf) == 0;
        };
        if (ew("_pickaxe") || ew("_axe") || ew("_shovel") || ew("_hoe") || ew("_sword") ||
            ew("_spear") || ew("_helmet") || ew("_chestplate") || ew("_leggings") || ew("_boots") ||
            s == "bow" || s == "crossbow" || s == "shield" || s == "shears" || s == "trident" ||
            s == "mace" || s == "fishing_rod" || s == "elytra" || s == "flint_and_steel" ||
            s == "brush" || s == "turtle_helmet") {
            return {true, s, 1};
        }
    }
    return {};
}

RecipeManager::MatchResult RecipeManager::matchSmelting(const std::string& inputId) const {
    if (inputId.empty()) return {};
    for (const auto& sr : smeltingRecipes_) {
        if (sr.kind == CookKind::Smelting && sr.input.matches(inputId)) {
            return {true, sr.resultId, sr.resultCount};
        }
    }
    for (const auto& sr : smeltingRecipes_) {
        if (sr.input.matches(inputId)) {
            return {true, sr.resultId, sr.resultCount};
        }
    }
    return {};
}

std::vector<RecipeManager::MatchResult> RecipeManager::matchStonecutting(const std::string& inputId) const {
    std::vector<MatchResult> out;
    if (inputId.empty()) return out;
    for (const auto& sc : stonecuttingRecipes_) {
        if (sc.input.matches(inputId)) {
            out.push_back({true, sc.resultId, sc.resultCount});
        }
    }
    return out;
}

RecipeManager::MatchResult RecipeManager::matchSmithing(const std::string& tmplId, const std::string& baseId, const std::string& addId) const {
    if (tmplId.empty() || baseId.empty() || addId.empty()) return {};
    for (const auto& sm : smithingRecipes_) {
        if (sm.tmpl.matches(tmplId) && sm.base.matches(baseId) && sm.addition.matches(addId)) {
            if (sm.isTrim) {
                return {true, baseId, 1};
            }
            return {true, sm.resultId, 1};
        }
    }
    return {};
}

} // namespace mc
