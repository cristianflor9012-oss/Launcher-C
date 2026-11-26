#pragma once

#include <deque>
#include <filesystem>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace mc {

class BlockRegistry;
class Inventory;
class LanguageManager;

struct AdvancementCriterion {
    std::string name;
    std::string trigger; // normalized without "minecraft:"
    std::unordered_set<std::string> items;
    std::unordered_set<std::string> targetBlocks;
    std::unordered_set<std::string> toolItems;
    std::string targetDim;
    std::string targetEntity;
    std::unordered_set<std::string> biomes;
    std::unordered_set<std::string> structures;
    bool hasConditions = false;
};

struct AdvancementDef {
    std::string id;     // e.g. "story/mine_stone"
    std::string parent; // e.g. "story/root"
    std::string tab;    // story, nether, end, adventure, husbandry
    std::string titleKey;
    std::string descKey;
    std::string iconItem;
    std::string frame = "task"; // task, goal, challenge
    std::string background;
    bool showToast = true;
    bool announceToChat = true;
    std::unordered_map<std::string, AdvancementCriterion> criteria;
    std::vector<std::vector<std::string>> requirements;

    // 2D tree layout coordinates (grid units relative to tab root)
    int depth = 0;
    float treeX = 0.0f;
    float treeY = 0.0f;
};

struct AdvancementToast {
    std::string id;
    std::string iconItem;
    std::string frame;
    std::string headerText;
    std::string titleText;
    float timer = 0.0f;
    float duration = 5.0f;
};

class AdvancementManager {
public:
    void init(const std::filesystem::path& mcDataDir,
              const std::unordered_map<std::string, std::unordered_set<std::string>>& itemTags);
    bool addAdvancementJson(const std::string& aid, const nlohmann::json& j,
                            const std::unordered_map<std::string, std::unordered_set<std::string>>& itemTags);
    void finalizeLayout() { computeTreeLayouts(); }

    void resetProgress();
    bool loadWorldProgress(const std::filesystem::path& worldAdvJson);
    void saveWorldProgress(const std::filesystem::path& worldAdvJson) const;

    // Gameplay triggers -> return IDs of newly completed advancements
    std::vector<std::string> onInventoryChanged(const Inventory& inv, const BlockRegistry& reg,
                                                  const LanguageManager& lang);
    std::vector<std::string> onDimensionChanged(const std::string& dimId, const LanguageManager& lang);
    std::vector<std::string> onLocationTick(const std::string& biomeId, const std::string& structureId,
                                            const std::string& dimId, const LanguageManager& lang);
    std::vector<std::string> onKilledEntity(const std::string& entityId, const LanguageManager& lang,
                                            const std::string& dimId = "");
    std::vector<std::string> onConsumeItem(const std::string& itemId, const LanguageManager& lang);
    std::vector<std::string> onPlacedBlock(const std::string& blockId, const std::string& usedItem,
                                           const LanguageManager& lang);
    std::vector<std::string> onUsedItemOnBlock(const std::string& targetBlockId, const std::string& usedItem,
                                               const LanguageManager& lang);
    std::vector<std::string> onTrigger(const std::string& triggerName, const std::string& subject,
                                       const LanguageManager& lang);
    bool grant(const std::string& id, const LanguageManager& lang);

    void tickToasts(float dt);
    const std::deque<AdvancementToast>& activeToasts() const { return toastQueue_; }

    size_t totalCount() const { return defs_.size(); }
    size_t completedCount() const { return completed_.size(); }
    bool isCompleted(const std::string& id) const { return completed_.count(id) > 0; }
    int metCriteriaCount(const std::string& id) const;

    const std::vector<AdvancementDef>& all() const { return defs_; }
    const AdvancementDef* find(const std::string& id) const;
    std::vector<const AdvancementDef*> byTab(const std::string& tab) const;

private:
    std::vector<AdvancementDef> defs_;
    std::unordered_map<std::string, size_t> idToIdx_;
    std::unordered_map<std::string, std::unordered_set<std::string>> metCriteria_;
    std::unordered_set<std::string> completed_;
    std::deque<AdvancementToast> toastQueue_;

    static std::string stripNamespace(const std::string& s);
    void computeTreeLayouts();
    bool markCriterionMet(const AdvancementDef& def, const std::string& critName,
                          const LanguageManager& lang, std::vector<std::string>& newlyUnlocked);
};

} // namespace mc
