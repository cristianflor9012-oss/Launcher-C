#pragma once

#include <filesystem>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mc {

struct RecipeIngredient {
    std::unordered_set<std::string> acceptedIds; // normalized (without "minecraft:")
    std::vector<std::string> displayIds;         // deterministic order for recipe book cycle

    bool matches(const std::string& itemId) const {
        return !itemId.empty() && acceptedIds.count(itemId) > 0;
    }

    std::string pickDisplay(int cycleIdx = 0) const {
        if (displayIds.empty()) return "";
        return displayIds[static_cast<size_t>(cycleIdx) % displayIds.size()];
    }
};

struct CraftingRecipe {
    std::string recipeId;
    bool shaped = true;
    int width = 0;
    int height = 0;
    std::vector<RecipeIngredient> pattern; // size width*height (shaped) or ingredients (shapeless)
    std::vector<bool> hasSlot;             // shaped only: whether slot requires an ingredient
    std::string resultId;
    int resultCount = 1;
};

enum class CookKind : uint8_t {
    Smelting = 0,
    Blasting = 1,
    Smoking = 2,
    Campfire = 3
};

struct SmeltingRecipe {
    CookKind kind = CookKind::Smelting;
    RecipeIngredient input;
    std::string resultId;
    int resultCount = 1;
};

struct StonecuttingRecipe {
    RecipeIngredient input;
    std::string resultId;
    int resultCount = 1;
};

struct SmithingRecipe {
    bool isTrim = false;
    RecipeIngredient tmpl;
    RecipeIngredient base;
    RecipeIngredient addition;
    std::string resultId;
    std::string pattern;
};

class RecipeManager {
public:
    void init(const std::filesystem::path& mcDataDir);
    bool parseRecipeJson(const nlohmann::json& j, const std::string& rname);

    struct MatchResult {
        bool found = false;
        std::string resultId;
        int count = 0;
    };

    // grid has size gridDim * gridDim (gridDim == 2 or 3). Empty slots are "".
    MatchResult matchCrafting(const std::vector<std::string>& grid, int gridDim) const;
    MatchResult matchSmelting(const std::string& inputId) const;
    std::vector<MatchResult> matchStonecutting(const std::string& inputId) const;
    MatchResult matchSmithing(const std::string& tmplId, const std::string& baseId, const std::string& addId) const;

    size_t craftingRecipeCount() const { return craftingRecipes_.size(); }
    size_t smeltingRecipeCount() const { return smeltingRecipes_.size(); }
    size_t stonecuttingRecipeCount() const { return stonecuttingRecipes_.size(); }
    size_t smithingRecipeCount() const { return smithingRecipes_.size(); }
    size_t totalRecipeCount() const {
        return craftingRecipes_.size() + smeltingRecipes_.size() +
               stonecuttingRecipes_.size() + smithingRecipes_.size();
    }

    const std::vector<CraftingRecipe>& craftingRecipes() const { return craftingRecipes_; }
    const std::vector<SmeltingRecipe>& smeltingRecipes() const { return smeltingRecipes_; }
    const std::vector<StonecuttingRecipe>& stonecuttingRecipes() const { return stonecuttingRecipes_; }
    const std::vector<SmithingRecipe>& smithingRecipes() const { return smithingRecipes_; }
    const std::unordered_map<std::string, std::unordered_set<std::string>>& itemTags() const { return itemTags_; }

private:
    std::filesystem::path dataDir_;
    std::unordered_map<std::string, std::unordered_set<std::string>> itemTags_;
    std::vector<CraftingRecipe> craftingRecipes_;
    std::vector<SmeltingRecipe> smeltingRecipes_;
    std::vector<StonecuttingRecipe> stonecuttingRecipes_;
    std::vector<SmithingRecipe> smithingRecipes_;
    bool hasRepairRecipe_ = false;

    static std::string stripNamespace(const std::string& id);
    void loadAllTags();
    void resolveTagRecursive(const std::string& tagName, std::unordered_set<std::string>& out, int depth = 0);
    RecipeIngredient parseIngredient(const nlohmann::json& j) const;
    bool matchShapedAt(const CraftingRecipe& r, const std::vector<std::string>& grid, int gridDim, int ox, int oy, bool mirror) const;
};

} // namespace mc
