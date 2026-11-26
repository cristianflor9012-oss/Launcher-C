#include "assets/AdvancementManager.hpp"
#include "assets/LanguageManager.hpp"
#include "core/Logger.hpp"
#include "entity/Inventory.hpp"
#include "world/Block.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <nlohmann/json.hpp>
#include <unordered_map>

namespace mc {

std::string AdvancementManager::stripNamespace(const std::string& s) {
    if (s.rfind("minecraft:", 0) == 0) return s.substr(10);
    return s;
}

void AdvancementManager::init(
    const std::filesystem::path& mcDataDir,
    const std::unordered_map<std::string, std::unordered_set<std::string>>& itemTags) {
    defs_.clear();
    idToIdx_.clear();
    resetProgress();

    std::filesystem::path advDir = mcDataDir / "advancement";
    if (!std::filesystem::is_directory(advDir)) return;

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(advDir)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());

    std::unordered_map<std::string, std::unordered_set<std::string>> combinedTags = itemTags;
    std::filesystem::path blockTagDir = mcDataDir / "tags" / "block";
    if (std::filesystem::is_directory(blockTagDir)) {
        std::unordered_map<std::string, std::vector<std::string>> rawBlockTags;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(blockTagDir)) {
            if (!entry.is_regular_file() || entry.path().extension() != ".json") continue;
            try {
                std::ifstream in(entry.path());
                nlohmann::json tj;
                in >> tj;
                if (!tj.contains("values") || !tj["values"].is_array()) continue;
                std::string rel = std::filesystem::relative(entry.path(), blockTagDir).generic_string();
                if (rel.size() <= 5) continue;
                std::string tname = rel.substr(0, rel.size() - 5);
                auto& vec = rawBlockTags[tname];
                for (const auto& el : tj["values"]) {
                    if (el.is_string()) vec.push_back(el.get<std::string>());
                    else if (el.is_object() && el.contains("id") && el["id"].is_string()) {
                        vec.push_back(el["id"].get<std::string>());
                    }
                }
            } catch (...) {
            }
        }
        auto resolveTag = [&](auto& self, const std::string& tname, int depth) -> const std::unordered_set<std::string>& {
            auto ex = combinedTags.find(tname);
            if (ex != combinedTags.end()) return ex->second;
            auto& dst = combinedTags[tname];
            if (depth > 8) return dst;
            auto rit = rawBlockTags.find(tname);
            if (rit == rawBlockTags.end()) return dst;
            for (const auto& v : rit->second) {
                if (v.empty()) continue;
                if (v[0] == '#') {
                    std::string sub = stripNamespace(v.substr(1));
                    const auto& subSet = self(self, sub, depth + 1);
                    dst.insert(subSet.begin(), subSet.end());
                } else {
                    dst.insert(stripNamespace(v));
                }
            }
            return dst;
        };
        for (const auto& [tname, _] : rawBlockTags) {
            resolveTag(resolveTag, tname, 0);
        }
    }

    for (const auto& fpath : files) {
        try {
            std::ifstream in(fpath);
            nlohmann::json j;
            in >> j;
            std::string rel = std::filesystem::relative(fpath, advDir).generic_string();
            if (rel.size() <= 5) continue;
            addAdvancementJson(rel.substr(0, rel.size() - 5), j, combinedTags);
        } catch (...) {
        }
    }

    computeTreeLayouts();
    Logger::info("AdvancementManager loaded " + std::to_string(defs_.size()) + " advancements");
}

bool AdvancementManager::addAdvancementJson(
    const std::string& aid, const nlohmann::json& j,
    const std::unordered_map<std::string, std::unordered_set<std::string>>& itemTags) {
    if (!j.is_object() || !j.contains("display") || !j["display"].is_object() || aid.empty()) return false;
    if (idToIdx_.count(aid)) return false;

    auto addItemOrTag = [&](const std::string& s, std::unordered_set<std::string>& out) {
        if (s.empty()) return;
        if (s[0] == '#') {
            std::string tag = stripNamespace(s.substr(1));
            auto it = itemTags.find(tag);
            if (it != itemTags.end()) out.insert(it->second.begin(), it->second.end());
        } else {
            out.insert(stripNamespace(s));
        }
    };

    auto parseItemExpr = [&](const nlohmann::json& jj, std::unordered_set<std::string>& out) {
        if (jj.is_string()) {
            addItemOrTag(jj.get<std::string>(), out);
        } else if (jj.is_array()) {
            for (const auto& el : jj) {
                if (el.is_string()) addItemOrTag(el.get<std::string>(), out);
                else if (el.is_object() && el.contains("items")) {
                    const auto& itms = el["items"];
                    if (itms.is_string()) addItemOrTag(itms.get<std::string>(), out);
                    else if (itms.is_array()) {
                        for (const auto& x : itms) {
                            if (x.is_string()) addItemOrTag(x.get<std::string>(), out);
                        }
                    }
                }
            }
        } else if (jj.is_object() && jj.contains("items")) {
            const auto& itms = jj["items"];
            if (itms.is_string()) addItemOrTag(itms.get<std::string>(), out);
            else if (itms.is_array()) {
                for (const auto& x : itms) {
                    if (x.is_string()) addItemOrTag(x.get<std::string>(), out);
                }
            }
        }
    };

    AdvancementDef def;
    def.id = aid;
    auto slash = aid.find('/');
    def.tab = (slash != std::string::npos) ? aid.substr(0, slash) : "story";
    def.parent = j.contains("parent") && j["parent"].is_string()
                     ? stripNamespace(j["parent"].get<std::string>())
                     : "";

    const auto& d = j["display"];
    if (d.contains("title")) {
        if (d["title"].is_object()) def.titleKey = d["title"].value("translate", aid);
        else if (d["title"].is_string()) def.titleKey = d["title"].get<std::string>();
    }
    if (d.contains("description")) {
        if (d["description"].is_object()) def.descKey = d["description"].value("translate", "");
        else if (d["description"].is_string()) def.descKey = d["description"].get<std::string>();
    }
    if (d.contains("icon") && d["icon"].is_object()) {
        def.iconItem = stripNamespace(d["icon"].value("id", "grass_block"));
    } else if (d.contains("icon") && d["icon"].is_string()) {
        def.iconItem = stripNamespace(d["icon"].get<std::string>());
    } else {
        def.iconItem = "grass_block";
    }
    def.frame = d.value("frame", "task");
    def.background = d.contains("background") && d["background"].is_string()
                         ? stripNamespace(d["background"].get<std::string>())
                         : "";
    def.showToast = d.value("show_toast", true);
    def.announceToChat = d.value("announce_to_chat", true);

    if (j.contains("criteria") && j["criteria"].is_object()) {
        for (auto it = j["criteria"].begin(); it != j["criteria"].end(); ++it) {
            const auto& cj = it.value();
            AdvancementCriterion crit;
            crit.name = it.key();
            crit.trigger = stripNamespace(cj.value("trigger", ""));
            if (cj.contains("conditions") && cj["conditions"].is_object() && !cj["conditions"].empty()) {
                const auto& cond = cj["conditions"];
                crit.hasConditions = true;
                if (cond.contains("items")) parseItemExpr(cond["items"], crit.items);
                if (cond.contains("item")) parseItemExpr(cond["item"], crit.items);
                if (cond.contains("recipe_id") && cond["recipe_id"].is_string()) {
                    crit.items.insert(stripNamespace(cond["recipe_id"].get<std::string>()));
                }
                if (cond.contains("block") && cond["block"].is_string()) {
                    crit.targetBlocks.insert(stripNamespace(cond["block"].get<std::string>()));
                }
                if (cond.contains("to") && cond["to"].is_string()) {
                    crit.targetDim = stripNamespace(cond["to"].get<std::string>());
                }
                auto addLocSet = [&](const nlohmann::json& obj, const char* k, std::unordered_set<std::string>& dst) {
                    if (!obj.contains(k)) return;
                    if (obj[k].is_string()) addItemOrTag(obj[k].get<std::string>(), dst);
                    else if (obj[k].is_array()) {
                        for (const auto& el : obj[k]) {
                            if (el.is_string()) addItemOrTag(el.get<std::string>(), dst);
                        }
                    }
                };
                auto extractLoc = [&](auto& self, const nlohmann::json& loc, int depth) -> void {
                    if (depth > 12) return;
                    if (loc.is_array()) {
                        for (const auto& el : loc) self(self, el, depth + 1);
                        return;
                    }
                    if (!loc.is_object()) return;

                    std::string ctype = loc.contains("type") && loc["type"].is_string()
                        ? stripNamespace(loc["type"].get<std::string>())
                        : (loc.contains("condition") && loc["condition"].is_string()
                           ? stripNamespace(loc["condition"].get<std::string>())
                           : "");
                    if (ctype == "inverted") return;

                    if (loc.contains("predicate")) {
                        self(self, loc["predicate"], depth + 1);
                    }
                    if (loc.contains("terms") && loc["terms"].is_array()) {
                        for (const auto& term : loc["terms"]) {
                            self(self, term, depth + 1);
                        }
                    }

                    if (loc.contains("dimension") && loc["dimension"].is_string()) {
                        crit.targetDim = stripNamespace(loc["dimension"].get<std::string>());
                    }
                    addLocSet(loc, "biomes", crit.biomes);
                    addLocSet(loc, "structures", crit.structures);

                    // Loot conditions: block_state_property / match_block ("blocks": ...), location_check ("block": {"blocks": ...}), match_tool ("items": ...)
                    if ((ctype == "match_block" || ctype == "block_state_property") && loc.contains("blocks")) {
                        parseItemExpr(loc["blocks"], crit.targetBlocks);
                    }
                    if (loc.contains("block")) {
                        const auto& blk = loc["block"];
                        if (blk.is_string()) addItemOrTag(blk.get<std::string>(), crit.targetBlocks);
                        else if (blk.is_object() && blk.contains("blocks")) parseItemExpr(blk["blocks"], crit.targetBlocks);
                    }
                    if (ctype == "match_tool" && loc.contains("predicate") && loc["predicate"].is_object()) {
                        const auto& tp = loc["predicate"];
                        if (tp.contains("items")) parseItemExpr(tp["items"], crit.toolItems);
                    }
                    if (loc.contains("location")) {
                        self(self, loc["location"], depth + 1);
                    }
                    if (loc.contains("minecraft:location")) {
                        self(self, loc["minecraft:location"], depth + 1);
                    }
                };
                if (cond.contains("location")) {
                    extractLoc(extractLoc, cond["location"], 0);
                }
                auto extractPred = [&](const nlohmann::json& p) {
                    if (!p.is_object()) return;
                    extractLoc(extractLoc, p, 0);
                    if (p.contains("type") && p["type"].is_string()) {
                        crit.targetEntity = stripNamespace(p["type"].get<std::string>());
                    } else if (p.contains("minecraft:entity_type") && p["minecraft:entity_type"].is_string()) {
                        crit.targetEntity = stripNamespace(p["minecraft:entity_type"].get<std::string>());
                    }
                };
                if (cond.contains("player")) {
                    const auto& pl = cond["player"];
                    if (pl.is_array()) {
                        for (const auto& pe : pl) {
                            if (pe.is_object() && pe.contains("predicate")) extractPred(pe["predicate"]);
                        }
                    } else if (pl.is_object() && pl.contains("predicate")) {
                        extractPred(pl["predicate"]);
                    }
                }
                if (cond.contains("entity")) {
                    const auto& en = cond["entity"];
                    auto scanEnt = [&](const nlohmann::json& ej) {
                        if (ej.is_object() && ej.contains("predicate")) {
                            extractPred(ej["predicate"]);
                        }
                    };
                    if (en.is_array()) {
                        for (const auto& ee : en) scanEnt(ee);
                    } else {
                        scanEnt(en);
                    }
                }
            }
            def.criteria[crit.name] = std::move(crit);
        }
    }

    if (j.contains("requirements") && j["requirements"].is_array()) {
        for (const auto& group : j["requirements"]) {
            if (!group.is_array()) continue;
            std::vector<std::string> g;
            for (const auto& name : group) {
                if (name.is_string()) g.push_back(name.get<std::string>());
            }
            if (!g.empty()) def.requirements.push_back(std::move(g));
        }
    }
    if (def.requirements.empty()) {
        for (const auto& [cname, _] : def.criteria) {
            def.requirements.push_back({cname});
        }
    }

    idToIdx_[def.id] = defs_.size();
    defs_.push_back(std::move(def));
    return true;
}

void AdvancementManager::computeTreeLayouts() {
    static const char* kTabs[] = {"story", "nether", "end", "adventure", "husbandry"};
    for (const char* tabName : kTabs) {
        std::vector<size_t> tabIdx;
        for (size_t i = 0; i < defs_.size(); ++i) {
            if (defs_[i].tab == tabName) tabIdx.push_back(i);
        }
        if (tabIdx.empty()) continue;

        std::unordered_map<std::string, std::vector<size_t>> children;
        std::vector<size_t> roots;
        for (size_t i : tabIdx) {
            const std::string& par = defs_[i].parent;
            if (!par.empty() && idToIdx_.count(par) && defs_[idToIdx_[par]].tab == tabName) {
                children[par].push_back(i);
            } else {
                roots.push_back(i);
            }
        }

        // Compute depth & clean non-overlapping vertical slot per leaf
        float nextRowY = 0.0f;
        auto layoutSubtree = [&](auto& self, size_t idx, int d) -> float {
            defs_[idx].depth = d;
            defs_[idx].treeX = static_cast<float>(d);
            auto cit = children.find(defs_[idx].id);
            if (cit == children.end() || cit->second.empty()) {
                defs_[idx].treeY = nextRowY;
                nextRowY += 1.0f;
                return defs_[idx].treeY;
            }
            float minY = 1e9f, maxY = -1e9f;
            for (size_t ch : cit->second) {
                float cy = self(self, ch, d + 1);
                minY = std::min(minY, cy);
                maxY = std::max(maxY, cy);
            }
            defs_[idx].treeY = (minY + maxY) * 0.5f;
            return defs_[idx].treeY;
        };

        for (size_t r : roots) {
            layoutSubtree(layoutSubtree, r, 0);
            nextRowY += 0.5f;
        }
    }
}

void AdvancementManager::resetProgress() {
    metCriteria_.clear();
    completed_.clear();
    toastQueue_.clear();
}

bool AdvancementManager::loadWorldProgress(const std::filesystem::path& worldAdvJson) {
    resetProgress();
    if (!std::filesystem::is_regular_file(worldAdvJson)) return false;
    try {
        std::ifstream in(worldAdvJson);
        nlohmann::json j;
        in >> j;
        if (j.contains("completed") && j["completed"].is_array()) {
            for (const auto& c : j["completed"]) {
                if (c.is_string() && idToIdx_.count(c.get<std::string>())) {
                    completed_.insert(c.get<std::string>());
                }
            }
        }
        if (j.contains("criteria") && j["criteria"].is_object()) {
            for (auto it = j["criteria"].begin(); it != j["criteria"].end(); ++it) {
                if (!it.value().is_array()) continue;
                auto& s = metCriteria_[it.key()];
                for (const auto& c : it.value()) {
                    if (c.is_string()) s.insert(c.get<std::string>());
                }
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

void AdvancementManager::saveWorldProgress(const std::filesystem::path& worldAdvJson) const {
    try {
        nlohmann::json j;
        nlohmann::json compArr = nlohmann::json::array();
        for (const auto& id : completed_) compArr.push_back(id);
        j["completed"] = std::move(compArr);

        nlohmann::json critObj = nlohmann::json::object();
        for (const auto& [aid, cset] : metCriteria_) {
            if (completed_.count(aid) || cset.empty()) continue;
            nlohmann::json arr = nlohmann::json::array();
            for (const auto& c : cset) arr.push_back(c);
            critObj[aid] = std::move(arr);
        }
        j["criteria"] = std::move(critObj);

        std::ofstream out(worldAdvJson);
        out << j.dump(2);
    } catch (...) {
    }
}

bool AdvancementManager::markCriterionMet(const AdvancementDef& def, const std::string& critName,
                                          const LanguageManager& lang, std::vector<std::string>& newlyUnlocked) {
    if (completed_.count(def.id)) return false;
    auto& met = metCriteria_[def.id];
    if (!met.insert(critName).second) return false;

    for (const auto& group : def.requirements) {
        bool anyMet = false;
        for (const auto& req : group) {
            if (met.count(req) > 0) {
                anyMet = true;
                break;
            }
        }
        if (!anyMet) return false;
    }

    completed_.insert(def.id);
    newlyUnlocked.push_back(def.id);

    if (def.showToast) {
        AdvancementToast toast;
        toast.id = def.id;
        toast.iconItem = def.iconItem;
        toast.frame = def.frame;
        std::string hdrKey = (def.frame == "challenge") ? "advancements.toast.challenge"
                           : (def.frame == "goal" ? "advancements.toast.goal" : "advancements.toast.task");
        std::string fallbackHdr = (def.frame == "challenge") ? "Desafio completado!"
                                : (def.frame == "goal" ? "Objetivo alcanzado!" : "Progreso realizado!");
        toast.headerText = lang.translate(hdrKey, fallbackHdr);
        toast.titleText = lang.translate(def.titleKey, def.id);
        toast.timer = 0.0f;
        toast.duration = 5.0f;
        toastQueue_.push_back(std::move(toast));
    }
    return true;
}

bool AdvancementManager::grant(const std::string& id, const LanguageManager& lang) {
    const AdvancementDef* def = find(id);
    if (!def || completed_.count(id)) return false;
    std::vector<std::string> unlocked;
    for (const auto& [cname, _] : def->criteria) {
        if (markCriterionMet(*def, cname, lang, unlocked)) return true;
    }
    if (def->criteria.empty()) {
        completed_.insert(id);
        return true;
    }
    return false;
}

std::vector<std::string> AdvancementManager::onInventoryChanged(
    const Inventory& inv, const BlockRegistry& reg, const LanguageManager& lang) {
    (void)reg;
    std::unordered_set<std::string> invItems;
    for (const auto& s : inv.slots) if (!s.empty()) invItems.insert(s.itemId);
    for (const auto& s : inv.armorSlots) if (!s.empty()) invItems.insert(s.itemId);
    if (!inv.offhand.empty()) invItems.insert(inv.offhand.itemId);
    if (invItems.empty()) return {};

    std::vector<std::string> unlocked;
    for (const auto& def : defs_) {
        if (completed_.count(def.id)) continue;
        for (const auto& [cname, crit] : def.criteria) {
            if (crit.trigger != "inventory_changed" && crit.trigger != "recipe_crafted") continue;
            if (crit.items.empty()) continue;
            bool matched = false;
            for (const auto& reqItem : crit.items) {
                if (invItems.count(reqItem) > 0) {
                    matched = true;
                    break;
                }
            }
            if (matched) markCriterionMet(def, cname, lang, unlocked);
        }
    }
    return unlocked;
}

std::vector<std::string> AdvancementManager::onDimensionChanged(const std::string& dimId, const LanguageManager& lang) {
    std::vector<std::string> unlocked;
    for (const auto& def : defs_) {
        if (completed_.count(def.id)) continue;
        for (const auto& [cname, crit] : def.criteria) {
            if ((crit.trigger == "changed_dimension" || crit.trigger == "location") && crit.targetDim == dimId) {
                markCriterionMet(def, cname, lang, unlocked);
            }
        }
    }
    return unlocked;
}

std::vector<std::string> AdvancementManager::onLocationTick(
    const std::string& biomeId, const std::string& structureId, const std::string& dimId, const LanguageManager& lang) {
    std::string bLow = biomeId;
    for (char& c : bLow) c = (c == ' ') ? '_' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    std::vector<std::string> unlocked;
    for (const auto& def : defs_) {
        if (completed_.count(def.id)) continue;
        for (const auto& [cname, crit] : def.criteria) {
            if (crit.trigger != "location") continue;
            if (!crit.targetDim.empty() && crit.targetDim != dimId) continue;
            if (!crit.biomes.empty() && crit.biomes.count(bLow) > 0) {
                markCriterionMet(def, cname, lang, unlocked);
            } else if (!crit.structures.empty() && !structureId.empty() && crit.structures.count(structureId) > 0) {
                markCriterionMet(def, cname, lang, unlocked);
            } else if (crit.biomes.empty() && crit.structures.empty() && !crit.targetDim.empty() && crit.targetDim == dimId) {
                markCriterionMet(def, cname, lang, unlocked);
            }
        }
    }
    return unlocked;
}

std::vector<std::string> AdvancementManager::onKilledEntity(
    const std::string& entityId, const LanguageManager& lang, const std::string& dimId) {
    std::vector<std::string> unlocked;
    for (const auto& def : defs_) {
        if (completed_.count(def.id)) continue;
        for (const auto& [cname, crit] : def.criteria) {
            if (crit.trigger != "player_killed_entity") continue;
            if (!crit.targetDim.empty() && !dimId.empty() && crit.targetDim != dimId) continue;
            bool matchEnt = (!crit.hasConditions && crit.targetEntity.empty()) ||
                            (!crit.targetEntity.empty() && crit.targetEntity == entityId);
            if (matchEnt) {
                markCriterionMet(def, cname, lang, unlocked);
            }
        }
    }
    return unlocked;
}

std::vector<std::string> AdvancementManager::onConsumeItem(const std::string& itemId, const LanguageManager& lang) {
    std::vector<std::string> unlocked;
    for (const auto& def : defs_) {
        if (completed_.count(def.id)) continue;
        for (const auto& [cname, crit] : def.criteria) {
            if (crit.trigger != "consume_item") continue;
            bool match = (!crit.hasConditions && crit.items.empty()) ||
                         (!crit.items.empty() && crit.items.count(itemId) > 0);
            if (match) {
                markCriterionMet(def, cname, lang, unlocked);
            }
        }
    }
    return unlocked;
}

std::vector<std::string> AdvancementManager::onPlacedBlock(
    const std::string& blockId, const std::string& usedItem, const LanguageManager& lang) {
    (void)usedItem;
    std::vector<std::string> unlocked;
    for (const auto& def : defs_) {
        if (completed_.count(def.id)) continue;
        for (const auto& [cname, crit] : def.criteria) {
            if (crit.trigger != "placed_block") continue;
            bool matchBlock = (!crit.hasConditions && crit.targetBlocks.empty() && crit.items.empty()) ||
                              (!crit.targetBlocks.empty() && crit.targetBlocks.count(blockId) > 0) ||
                              (!crit.items.empty() && crit.items.count(blockId) > 0);
            if (matchBlock) {
                markCriterionMet(def, cname, lang, unlocked);
            }
        }
    }
    return unlocked;
}

std::vector<std::string> AdvancementManager::onUsedItemOnBlock(
    const std::string& targetBlockId, const std::string& usedItem, const LanguageManager& lang) {
    if (targetBlockId.empty() || usedItem.empty()) return {};
    std::vector<std::string> unlocked;
    for (const auto& def : defs_) {
        if (completed_.count(def.id)) continue;
        for (const auto& [cname, crit] : def.criteria) {
            if (crit.trigger != "item_used_on_block") continue;
            if (crit.hasConditions && crit.targetBlocks.empty() && crit.toolItems.empty() && crit.items.empty()) continue;
            bool blkOk = crit.targetBlocks.empty() || crit.targetBlocks.count(targetBlockId) > 0;
            bool toolOk = (crit.toolItems.empty() && crit.items.empty()) ||
                          (crit.toolItems.count(usedItem) > 0) ||
                          (crit.items.count(usedItem) > 0);
            if (blkOk && toolOk) {
                markCriterionMet(def, cname, lang, unlocked);
            }
        }
    }
    return unlocked;
}

std::vector<std::string> AdvancementManager::onTrigger(
    const std::string& triggerName, const std::string& subject, const LanguageManager& lang) {
    std::vector<std::string> unlocked;
    for (const auto& def : defs_) {
        if (completed_.count(def.id)) continue;
        for (const auto& [cname, crit] : def.criteria) {
            if (crit.trigger != triggerName) continue;
            bool match = !crit.hasConditions ||
                         (!subject.empty() && (crit.items.count(subject) > 0 || crit.targetEntity == subject));
            if (match) {
                markCriterionMet(def, cname, lang, unlocked);
            }
        }
    }
    return unlocked;
}

void AdvancementManager::tickToasts(float dt) {
    if (toastQueue_.empty()) return;
    toastQueue_.front().timer += dt;
    if (toastQueue_.front().timer >= toastQueue_.front().duration) {
        toastQueue_.pop_front();
    }
}

int AdvancementManager::metCriteriaCount(const std::string& id) const {
    auto it = metCriteria_.find(id);
    return (it != metCriteria_.end()) ? static_cast<int>(it->second.size()) : 0;
}

const AdvancementDef* AdvancementManager::find(const std::string& id) const {
    auto it = idToIdx_.find(id);
    return (it != idToIdx_.end()) ? &defs_[it->second] : nullptr;
}

std::vector<const AdvancementDef*> AdvancementManager::byTab(const std::string& tab) const {
    std::vector<const AdvancementDef*> out;
    for (const auto& d : defs_) {
        if (d.tab == tab) out.push_back(&d);
    }
    return out;
}

} // namespace mc
