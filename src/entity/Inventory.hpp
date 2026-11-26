#pragma once

#include "assets/RecipeManager.hpp"
#include "world/Block.hpp"
#include <array>
#include <string>
#include <vector>

namespace mc {

struct ItemStack {
    std::string itemId;
    int count = 0;

    bool empty() const { return itemId.empty() || count <= 0; }
    void clear() {
        itemId.clear();
        count = 0;
    }
};

class Inventory {
public:
    static constexpr int HOTBAR_SIZE = 9;
    static constexpr int MAIN_SIZE = 36;

    std::array<ItemStack, MAIN_SIZE> slots{};
    std::array<ItemStack, 4> armorSlots{}; // 0=Helmet, 1=Chestplate, 2=Leggings, 3=Boots
    ItemStack offhand{};
    ItemStack cursor{};
    std::array<ItemStack, 9> craftGrid{};
    ItemStack craftResult{};
    int craftDim = 2; // 2 in inventory, 3 in crafting table

    // Furnace slots
    ItemStack furnaceInput{};
    ItemStack furnaceFuel{};
    ItemStack furnaceOutput{};
    float furnaceCookProgress = 0.0f; // 0..1
    float furnaceBurnLeft = 0.0f;     // seconds

    // Stonecutter & Smithing slots
    ItemStack stonecutterInput{};
    int stonecutterSelected = 0;
    ItemStack smithingTemplate{};
    ItemStack smithingBase{};
    ItemStack smithingAddition{};
    ItemStack smithingOutput{};

    int selectedHotbar = 0;

    void setupCreativeDefaults();
    void setupSurvivalDefaults();

    const ItemStack& heldStack() const { return slots[selectedHotbar]; }
    ItemStack& heldStack() { return slots[selectedHotbar]; }

    bool addItem(const std::string& itemId, int count, const BlockRegistry& reg);
    int countItem(const std::string& itemId) const;
    bool consumeItem(const std::string& itemId, int amount = 1);
    void consumeHeld(int amount = 1);
    int totalArmorPoints(const BlockRegistry& reg) const;

    void updateCraftingResult(const RecipeManager& recipes);
    void takeCraftResult(const RecipeManager& recipes, const BlockRegistry& reg, bool takeAll);
    void returnCraftGridToInventory(const BlockRegistry& reg);

    void tickFurnace(float dt, const RecipeManager& recipes, const BlockRegistry& reg);
};

} // namespace mc
