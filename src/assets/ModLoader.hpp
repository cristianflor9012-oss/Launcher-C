#pragma once

#include "assets/AdvancementManager.hpp"
#include "assets/RecipeManager.hpp"
#include "assets/TextureAtlas.hpp"
#include "world/Block.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace mc {

struct LoadedMod {
    std::string id;
    std::string name;
    std::string version = "1.0";
    std::string description;
    std::string sourcePath;
    int blocksAdded = 0;
    int itemsAdded = 0;
    int recipesAdded = 0;
    int advancementsAdded = 0;
};

class ModLoader {
public:
    static std::vector<LoadedMod> loadAll(const std::filesystem::path& modsDir,
                                          BlockRegistry& blocks,
                                          TextureAtlas& atlas,
                                          RecipeManager& recipes,
                                          AdvancementManager& advancements);
};

} // namespace mc
