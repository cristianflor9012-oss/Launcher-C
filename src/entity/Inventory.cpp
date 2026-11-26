#include "entity/Inventory.hpp"

#include <algorithm>

namespace mc {

void Inventory::setupCreativeDefaults() {
    for (auto& s : slots) s.clear();
    for (auto& a : armorSlots) a.clear();
    offhand.clear();
    slots[0] = {"grass_block", 64};
    slots[1] = {"obsidian", 64};
    slots[2] = {"flint_and_steel", 1};
    slots[3] = {"end_portal_frame", 64};
    slots[4] = {"ender_eye", 64};
    slots[5] = {"tnt", 64};
    slots[6] = {"diamond_pickaxe", 1};
    slots[7] = {"diamond_sword", 1};
    slots[8] = {"torch", 64};

    slots[9]  = {"oak_log", 64};
    slots[10] = {"oak_planks", 64};
    slots[11] = {"cobblestone", 64};
    slots[12] = {"glass", 64};
    slots[13] = {"crafting_table", 64};
    slots[14] = {"furnace", 64};
    slots[15] = {"jukebox", 64};
    slots[16] = {"music_disc_pigstep", 1};
    slots[17] = {"ender_pearl", 16};
    slots[18] = {"shield", 1};
    slots[19] = {"diamond_helmet", 1};
    slots[20] = {"diamond_chestplate", 1};
    slots[21] = {"diamond_leggings", 1};
    slots[22] = {"diamond_boots", 1};
    slots[23] = {"bow", 1};
    slots[24] = {"arrow", 64};
}

void Inventory::setupSurvivalDefaults() {
    for (auto& s : slots) s.clear();
    for (auto& a : armorSlots) a.clear();
    offhand.clear();
    slots[0] = {"wooden_pickaxe", 1};
    slots[1] = {"torch", 12};
    slots[2] = {"apple", 4};
}

bool Inventory::addItem(const std::string& itemId, int count, const BlockRegistry& reg) {
    if (itemId.empty() || count <= 0) return false;
    const ItemDef* def = reg.findItem(itemId);
    int maxStack = def ? def->maxStack : 64;

    int rem = count;
    // Stack into existing matching slots first
    for (auto& s : slots) {
        if (!s.empty() && s.itemId == itemId && s.count < maxStack) {
            int add = std::min(rem, maxStack - s.count);
            s.count += add;
            rem -= add;
            if (rem <= 0) return true;
        }
    }
    // Put into empty slots
    for (auto& s : slots) {
        if (s.empty()) {
            int add = std::min(rem, maxStack);
            s.itemId = itemId;
            s.count = add;
            rem -= add;
            if (rem <= 0) return true;
        }
    }
    return rem < count;
}

int Inventory::countItem(const std::string& itemId) const {
    int total = 0;
    for (const auto& s : slots) {
        if (!s.empty() && s.itemId == itemId) total += s.count;
    }
    if (!offhand.empty() && offhand.itemId == itemId) total += offhand.count;
    return total;
}

bool Inventory::consumeItem(const std::string& itemId, int amount) {
    if (countItem(itemId) < amount) return false;
    int rem = amount;
    for (auto& s : slots) {
        if (!s.empty() && s.itemId == itemId) {
            int take = std::min(rem, s.count);
            s.count -= take;
            if (s.count <= 0) s.clear();
            rem -= take;
            if (rem <= 0) return true;
        }
    }
    if (!offhand.empty() && offhand.itemId == itemId && rem > 0) {
        int take = std::min(rem, offhand.count);
        offhand.count -= take;
        if (offhand.count <= 0) offhand.clear();
    }
    return true;
}

void Inventory::consumeHeld(int amount) {
    ItemStack& s = slots[selectedHotbar];
    if (s.empty()) return;
    s.count -= amount;
    if (s.count <= 0) s.clear();
}

int Inventory::totalArmorPoints(const BlockRegistry& reg) const {
    int pts = 0;
    for (int i = 0; i < 4; ++i) {
        if (armorSlots[i].empty()) continue;
        const ItemDef* def = reg.findItem(armorSlots[i].itemId);
        if (def && static_cast<int>(def->armorSlot) == i + 1) {
            pts += def->armorDefense;
        }
    }
    return pts;
}

void Inventory::updateCraftingResult(const RecipeManager& recipes) {
    std::vector<std::string> grid(static_cast<size_t>(craftDim * craftDim));
    for (int y = 0; y < craftDim; ++y) {
        for (int x = 0; x < craftDim; ++x) {
            const auto& st = craftGrid[static_cast<size_t>(y * 3 + x)];
            grid[static_cast<size_t>(y * craftDim + x)] = st.empty() ? "" : st.itemId;
        }
    }
    auto res = recipes.matchCrafting(grid, craftDim);
    if (res.found) {
        craftResult.itemId = res.resultId;
        craftResult.count = res.count;
    } else {
        craftResult.clear();
    }
}

void Inventory::takeCraftResult(const RecipeManager& recipes, const BlockRegistry& reg, bool takeAll) {
    updateCraftingResult(recipes);
    if (craftResult.empty()) return;

    const ItemDef* def = reg.findItem(craftResult.itemId);
    int maxStack = def ? def->maxStack : 64;

    int loops = takeAll ? 64 : 1;
    for (int iter = 0; iter < loops; ++iter) {
        updateCraftingResult(recipes);
        if (craftResult.empty()) break;

        if (!takeAll) {
            if (!cursor.empty() && (cursor.itemId != craftResult.itemId || cursor.count + craftResult.count > maxStack)) {
                break;
            }
            if (cursor.empty()) {
                cursor = craftResult;
            } else {
                cursor.count += craftResult.count;
            }
        } else {
            if (!addItem(craftResult.itemId, craftResult.count, reg)) break;
        }

        for (int y = 0; y < craftDim; ++y) {
            for (int x = 0; x < craftDim; ++x) {
                auto& s = craftGrid[static_cast<size_t>(y * 3 + x)];
                if (!s.empty()) {
                    s.count -= 1;
                    if (s.count <= 0) s.clear();
                }
            }
        }
    }
    updateCraftingResult(recipes);
}

void Inventory::returnCraftGridToInventory(const BlockRegistry& reg) {
    for (auto& s : craftGrid) {
        if (!s.empty()) {
            addItem(s.itemId, s.count, reg);
            s.clear();
        }
    }
    craftResult.clear();
    if (!stonecutterInput.empty()) {
        addItem(stonecutterInput.itemId, stonecutterInput.count, reg);
        stonecutterInput.clear();
    }
    if (!smithingTemplate.empty()) {
        addItem(smithingTemplate.itemId, smithingTemplate.count, reg);
        smithingTemplate.clear();
    }
    if (!smithingBase.empty()) {
        addItem(smithingBase.itemId, smithingBase.count, reg);
        smithingBase.clear();
    }
    if (!smithingAddition.empty()) {
        addItem(smithingAddition.itemId, smithingAddition.count, reg);
        smithingAddition.clear();
    }
    smithingOutput.clear();
}

void Inventory::tickFurnace(float dt, const RecipeManager& recipes, const BlockRegistry& reg) {
    if (furnaceBurnLeft > 0.0f) {
        furnaceBurnLeft = std::max(0.0f, furnaceBurnLeft - dt);
    }

    if (furnaceInput.empty()) {
        furnaceCookProgress = 0.0f;
        return;
    }

    auto res = recipes.matchSmelting(furnaceInput.itemId);
    if (!res.found) {
        furnaceCookProgress = 0.0f;
        return;
    }

    const ItemDef* outDef = reg.findItem(res.resultId);
    int maxStack = outDef ? outDef->maxStack : 64;
    if (!furnaceOutput.empty() && (furnaceOutput.itemId != res.resultId || furnaceOutput.count + res.count > maxStack)) {
        furnaceCookProgress = 0.0f;
        return;
    }

    if (furnaceBurnLeft <= 0.0f && !furnaceFuel.empty()) {
        float fuelSec = 0.0f;
        if (furnaceFuel.itemId == "coal" || furnaceFuel.itemId == "charcoal") fuelSec = 40.0f;
        else if (furnaceFuel.itemId == "coal_block") fuelSec = 360.0f;
        else if (furnaceFuel.itemId.find("planks") != std::string::npos || furnaceFuel.itemId.find("log") != std::string::npos) fuelSec = 12.0f;
        else if (furnaceFuel.itemId == "stick") fuelSec = 5.0f;
        if (fuelSec > 0.0f) {
            furnaceBurnLeft = fuelSec;
            furnaceFuel.count--;
            if (furnaceFuel.count <= 0) furnaceFuel.clear();
        }
    }

    if (furnaceBurnLeft > 0.0f) {
        furnaceCookProgress += dt / 3.5f;
        if (furnaceCookProgress >= 1.0f) {
            furnaceCookProgress = 0.0f;
            if (furnaceOutput.empty()) {
                furnaceOutput = {res.resultId, res.count};
            } else {
                furnaceOutput.count += res.count;
            }
            furnaceInput.count--;
            if (furnaceInput.count <= 0) furnaceInput.clear();
        }
    } else {
        furnaceCookProgress = std::max(0.0f, furnaceCookProgress - dt * 0.5f);
    }
}

} // namespace mc
