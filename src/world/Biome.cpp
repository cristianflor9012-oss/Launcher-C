#include "world/Biome.hpp"

namespace mc {

void BiomeRegistry::init(const TextureAtlas& atlas) {
    auto set = [&](BiomeID id, const std::string& name, const std::string& music,
                   float temp, float humid, const glm::vec3& water, const glm::vec3& sky) {
        BiomeInfo& b = biomes_[static_cast<size_t>(id)];
        b.id = id;
        b.name = name;
        b.musicEvent = music;
        b.temperature = temp;
        b.humidity = humid;
        b.waterColor = water;
        b.skyTint = sky;
        b.grassColor = atlas.sampleGrassColor(temp, humid);
        b.foliageColor = atlas.sampleFoliageColor(temp, humid);
    };

    set(BiomeID::Ocean,       "Ocean",        "music.under_water",                0.50f, 0.50f, {0.18f, 0.42f, 0.85f}, {0.47f, 0.66f, 1.0f});
    set(BiomeID::River,       "River",        "music.game",                       0.50f, 0.50f, {0.22f, 0.48f, 0.88f}, {0.47f, 0.66f, 1.0f});
    set(BiomeID::Beach,       "Beach",        "music.game",                       0.80f, 0.40f, {0.22f, 0.50f, 0.90f}, {0.49f, 0.68f, 1.0f});
    set(BiomeID::Plains,      "Plains",       "music.game",                       0.80f, 0.40f, {0.24f, 0.46f, 0.89f}, {0.47f, 0.66f, 1.0f});
    set(BiomeID::Meadow,      "Meadow",       "music.overworld.meadow",           0.50f, 0.80f, {0.22f, 0.48f, 0.86f}, {0.48f, 0.67f, 1.0f});
    set(BiomeID::Forest,      "Forest",       "music.overworld.forest",           0.70f, 0.80f, {0.24f, 0.46f, 0.89f}, {0.47f, 0.66f, 1.0f});
    set(BiomeID::BirchForest, "Birch Forest", "music.overworld.flower_forest",    0.60f, 0.60f, {0.24f, 0.46f, 0.89f}, {0.48f, 0.67f, 1.0f});
    set(BiomeID::CherryGrove, "Cherry Grove", "music.overworld.cherry_grove",     0.50f, 0.80f, {0.36f, 0.72f, 0.88f}, {0.54f, 0.72f, 1.0f});
    set(BiomeID::Taiga,       "Taiga",        "music.overworld.old_growth_taiga", 0.25f, 0.80f, {0.20f, 0.40f, 0.78f}, {0.46f, 0.63f, 0.96f});
    set(BiomeID::SnowyPeaks,  "Snowy Peaks",  "music.overworld.snowy_slopes",     0.00f, 0.30f, {0.18f, 0.36f, 0.75f}, {0.45f, 0.62f, 0.95f});
    set(BiomeID::Desert,      "Desert",       "music.overworld.desert",           1.00f, 0.00f, {0.28f, 0.58f, 0.86f}, {0.52f, 0.71f, 1.0f});
    set(BiomeID::Savanna,     "Savanna",      "music.overworld.badlands",         1.00f, 0.00f, {0.26f, 0.52f, 0.84f}, {0.50f, 0.69f, 1.0f});
    set(BiomeID::Jungle,      "Jungle",       "music.overworld.jungle",           0.95f, 0.90f, {0.20f, 0.56f, 0.86f}, {0.48f, 0.68f, 1.0f});
    set(BiomeID::Swamp,       "Swamp",        "music.overworld.swamp",            0.80f, 0.90f, {0.32f, 0.44f, 0.36f}, {0.42f, 0.55f, 0.64f});

    // Nether & End Biomes (authentic Mojang fog colors & music events)
    set(BiomeID::NetherWastes,   "Nether Wastes",    "music.nether.nether_wastes",    1.0f, 0.0f, {0.24f, 0.46f, 0.89f}, {0.22f, 0.04f, 0.04f});
    set(BiomeID::CrimsonForest,  "Crimson Forest",   "music.nether.crimson_forest",   1.0f, 0.0f, {0.24f, 0.46f, 0.89f}, {0.26f, 0.04f, 0.04f});
    set(BiomeID::WarpedForest,   "Warped Forest",    "music.nether.warped_forest",    1.0f, 0.0f, {0.24f, 0.46f, 0.89f}, {0.10f, 0.04f, 0.22f});
    set(BiomeID::SoulSandValley, "Soul Sand Valley", "music.nether.soul_sand_valley", 1.0f, 0.0f, {0.24f, 0.46f, 0.89f}, {0.10f, 0.20f, 0.24f});
    set(BiomeID::BasaltDeltas,   "Basalt Deltas",    "music.nether.basalt_deltas",    1.0f, 0.0f, {0.24f, 0.46f, 0.89f}, {0.22f, 0.19f, 0.24f});
    set(BiomeID::TheEnd,         "The End",          "music.end",                     0.5f, 0.5f, {0.24f, 0.46f, 0.89f}, {0.06f, 0.04f, 0.10f});

    // Extended Official Overworld Biomes
    set(BiomeID::DeepOcean,       "Deep Ocean",       "music.under_water",             0.50f, 0.50f, {0.15f, 0.35f, 0.78f}, {0.46f, 0.65f, 1.0f});
    set(BiomeID::FrozenOcean,     "Frozen Ocean",     "music.under_water",             0.00f, 0.50f, {0.19f, 0.34f, 0.78f}, {0.45f, 0.62f, 0.95f});
    set(BiomeID::Badlands,        "Badlands",         "music.overworld.badlands",      1.00f, 0.00f, {0.26f, 0.52f, 0.84f}, {0.52f, 0.71f, 1.0f});
    set(BiomeID::DarkForest,      "Dark Forest",      "music.overworld.forest",        0.70f, 0.80f, {0.23f, 0.44f, 0.86f}, {0.47f, 0.66f, 1.0f});
    set(BiomeID::StonyPeaks,      "Stony Peaks",      "music.overworld.stony_peaks",   1.00f, 0.30f, {0.22f, 0.45f, 0.87f}, {0.48f, 0.67f, 1.0f});
    set(BiomeID::SunflowerPlains, "Sunflower Plains", "music.game",                    0.80f, 0.40f, {0.24f, 0.46f, 0.89f}, {0.47f, 0.66f, 1.0f});
    set(BiomeID::WindsweptHills,  "Windswept Hills",  "music.game",                    0.20f, 0.30f, {0.21f, 0.43f, 0.84f}, {0.46f, 0.64f, 0.98f});

    // Authentic Mojang hardcoded/adjusted tints
    biomes_[static_cast<size_t>(BiomeID::Swamp)].grassColor = glm::vec3(0.41f, 0.46f, 0.25f);
    biomes_[static_cast<size_t>(BiomeID::Swamp)].foliageColor = glm::vec3(0.40f, 0.45f, 0.23f);
    biomes_[static_cast<size_t>(BiomeID::CherryGrove)].grassColor = glm::vec3(0.71f, 0.85f, 0.43f);
    biomes_[static_cast<size_t>(BiomeID::Savanna)].grassColor = glm::vec3(0.74f, 0.70f, 0.33f);
    biomes_[static_cast<size_t>(BiomeID::Savanna)].foliageColor = glm::vec3(0.68f, 0.62f, 0.26f);
    biomes_[static_cast<size_t>(BiomeID::Jungle)].grassColor = glm::vec3(0.35f, 0.78f, 0.22f);
    biomes_[static_cast<size_t>(BiomeID::Jungle)].foliageColor = glm::vec3(0.28f, 0.71f, 0.16f);
    biomes_[static_cast<size_t>(BiomeID::Badlands)].grassColor = glm::vec3(0.56f, 0.51f, 0.26f);
    biomes_[static_cast<size_t>(BiomeID::Badlands)].foliageColor = glm::vec3(0.62f, 0.50f, 0.22f);
    biomes_[static_cast<size_t>(BiomeID::DarkForest)].grassColor = glm::vec3(0.31f, 0.48f, 0.20f);
    biomes_[static_cast<size_t>(BiomeID::DarkForest)].foliageColor = glm::vec3(0.34f, 0.56f, 0.22f);
}

} // namespace mc
