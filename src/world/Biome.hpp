#pragma once

#include "assets/TextureAtlas.hpp"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <string>

namespace mc {

enum class BiomeID : uint8_t {
    Ocean = 0,
    River,
    Beach,
    Plains,
    Meadow,
    Forest,
    BirchForest,
    CherryGrove,
    Taiga,
    SnowyPeaks,
    Desert,
    Savanna,
    Jungle,
    Swamp,
    NetherWastes,
    CrimsonForest,
    WarpedForest,
    SoulSandValley,
    BasaltDeltas,
    TheEnd,
    DeepOcean,
    FrozenOcean,
    Badlands,
    DarkForest,
    StonyPeaks,
    SunflowerPlains,
    WindsweptHills,
    Count
};

struct BiomeInfo {
    BiomeID id = BiomeID::Plains;
    std::string name;
    std::string musicEvent;
    float temperature = 0.8f;
    float humidity = 0.4f;
    glm::vec3 waterColor{0.24f, 0.46f, 0.89f};
    glm::vec3 skyTint{0.47f, 0.65f, 1.0f};
    glm::vec3 grassColor{0.48f, 0.74f, 0.34f};
    glm::vec3 foliageColor{0.42f, 0.68f, 0.28f};
};

class BiomeRegistry {
public:
    void init(const TextureAtlas& atlas);
    const BiomeInfo& get(BiomeID id) const {
        size_t idx = static_cast<size_t>(id);
        return biomes_[idx < biomes_.size() ? idx : static_cast<size_t>(BiomeID::Plains)];
    }

private:
    std::array<BiomeInfo, static_cast<size_t>(BiomeID::Count)> biomes_{};
};

} // namespace mc
