#include "world/WorldGen.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <unordered_map>

namespace mc {

namespace {

struct StructureSpec {
    StructureType type;
    const char* id;
    const char* displayName;
    DimensionID dim;
    int cellSize;
    int maxRadius;
    uint64_t salt;
};

static constexpr StructureSpec kSpecs[static_cast<size_t>(StructureType::Count)] = {
    {StructureType::DesertTemple,    "desert_temple",    "Templo del Desierto",  DimensionID::Overworld, 112, 16, 0xD35E4711ULL},
    {StructureType::Village,         "village",          "Aldea",                DimensionID::Overworld, 144, 56, 0xA1DEA002ULL},
    {StructureType::Stronghold,      "stronghold",       "Stronghold",           DimensionID::Overworld, 256, 52, 0x57F04903ULL},
    {StructureType::JungleTemple,    "jungle_temple",    "Templo de la Jungla",  DimensionID::Overworld, 112, 12, 0x91A61E04ULL},
    {StructureType::Igloo,           "igloo",            "Iglu",                 DimensionID::Overworld, 112,  8, 0x16100005ULL},
    {StructureType::WitchHut,        "witch_hut",        "Cabana de Bruja",      DimensionID::Overworld, 112,  8, 0xB417C806ULL},
    {StructureType::PillagerOutpost, "pillager_outpost", "Puesto de Pillagers",  DimensionID::Overworld, 176, 26, 0x0A790507ULL},
    {StructureType::RuinedPortal,    "ruined_portal",    "Portal en Ruinas",     DimensionID::Overworld, 144, 14, 0x4A1DED08ULL},
    {StructureType::WoodlandMansion, "woodland_mansion", "Mansion del Bosque",   DimensionID::Overworld, 288, 28, 0x3A451009ULL},
    {StructureType::OceanMonument,   "ocean_monument",   "Monumento Oceanico",   DimensionID::Overworld, 224, 32, 0x0CE4400AULL},
    {StructureType::NetherFortress,  "nether_fortress",  "Fortaleza del Nether", DimensionID::Nether,    176, 44, 0x4E7F040BULL},
    {StructureType::BastionRemnant,  "bastion_remnant",  "Bastion",              DimensionID::Nether,    208, 42, 0xBA57100CULL},
    {StructureType::EndCity,         "end_city",         "Ciudad del End",       DimensionID::End,       160, 42, 0xE7DC170DULL},
    {StructureType::AncientCity,     "ancient_city",     "Ciudad Antigua",       DimensionID::Overworld, 288, 64, 0xA4C1E471ULL},
    {StructureType::TrialChambers,   "trial_chambers",   "Camaras de Prueba",    DimensionID::Overworld, 224, 52, 0x741A1C42ULL},
    {StructureType::TrailRuins,      "trail_ruins",      "Ruinas del Sendero",   DimensionID::Overworld, 192, 34, 0x74A11401ULL},
    {StructureType::Shipwreck,       "shipwreck",        "Barco Hundido",        DimensionID::Overworld, 128, 16, 0x5419B4ECULL},
    {StructureType::OceanRuin,       "ocean_ruin",       "Ruina Oceanica",       DimensionID::Overworld, 128, 16, 0x0CE4A401ULL},
    {StructureType::Mineshaft,       "mineshaft",        "Mina Abandonada",      DimensionID::Overworld, 128, 36, 0x414E584FULL},
    {StructureType::DesertWell,      "desert_well",      "Pozo del Desierto",    DimensionID::Overworld, 112,  6, 0xDE5E4700ULL},
};

inline int floorDiv(int a, int b) {
    int d = a / b;
    int r = a % b;
    if (r != 0 && ((r < 0) != (b < 0))) --d;
    return d;
}

inline uint64_t makeCacheKey(StructureType type, DimensionID dim, int gx, int gz) {
    uint64_t h = (static_cast<uint64_t>(gx) * 0x9E3779B97F4A7C15ULL) ^
                 (static_cast<uint64_t>(gz) * 0xBF58476D1CE4E5B9ULL);
    h ^= h >> 30;
    h *= 0xBF58476D1CE4E5B9ULL;
    h ^= h >> 27;
    return (static_cast<uint64_t>(type) << 58) ^
           (static_cast<uint64_t>(dim) << 54) ^
           (h & 0x003FFFFFFFFFFFFFULL);
}

inline std::string oppositeFacing(const std::string& dir) {
    if (dir == "north") return "south";
    if (dir == "south") return "north";
    if (dir == "east") return "west";
    if (dir == "west") return "east";
    if (dir == "up") return "down";
    if (dir == "down") return "up";
    return dir;
}

inline bool isVerticalDir(const std::string& dir) {
    return dir == "up" || dir == "down";
}

inline std::pair<std::string, std::string> splitOrientation(const std::string& orient) {
    size_t us = orient.find('_');
    if (us == std::string::npos) return {orient.empty() ? "north" : orient, "up"};
    return {orient.substr(0, us), orient.substr(us + 1)};
}

std::string resolvePoolAlias(const std::string& pool, uint32_t seedHash) {
    if (pool == "trial_chambers/spawner/contents/melee") {
        static constexpr const char* kOpts[] = {
            "trial_chambers/spawner/melee/zombie",
            "trial_chambers/spawner/melee/husk",
            "trial_chambers/spawner/melee/spider"
        };
        return kOpts[seedHash % 3];
    }
    if (pool == "trial_chambers/spawner/contents/ranged") {
        static constexpr const char* kOpts[] = {
            "trial_chambers/spawner/ranged/skeleton",
            "trial_chambers/spawner/ranged/stray",
            "trial_chambers/spawner/ranged/poison_skeleton"
        };
        return kOpts[(seedHash >> 3) % 3];
    }
    if (pool == "trial_chambers/spawner/contents/slow_ranged") {
        static constexpr const char* kOpts[] = {
            "trial_chambers/spawner/slow_ranged/skeleton",
            "trial_chambers/spawner/slow_ranged/stray",
            "trial_chambers/spawner/slow_ranged/poison_skeleton"
        };
        return kOpts[(seedHash >> 3) % 3];
    }
    if (pool == "trial_chambers/spawner/contents/small_melee") {
        static constexpr const char* kOpts[] = {
            "trial_chambers/spawner/small_melee/slime",
            "trial_chambers/spawner/small_melee/cave_spider",
            "trial_chambers/spawner/small_melee/silverfish",
            "trial_chambers/spawner/small_melee/baby_zombie"
        };
        return kOpts[(seedHash >> 6) % 4];
    }
    return pool;
}

const TemplatePoolElement& pickWeightedElement(const TemplatePool& pool, uint32_t r) {
    int target = static_cast<int>(r % static_cast<uint32_t>(std::max(1, pool.totalWeight)));
    int acc = 0;
    for (const auto& el : pool.elements) {
        acc += el.weight;
        if (target < acc) return el;
    }
    return pool.elements.back();
}

struct PieceBox {
    int x0, y0, z0;
    int x1, y1, z1;
    bool isAirContainer = false;

    bool contains(int x, int y, int z) const {
        return x >= x0 && x <= x1 && y >= y0 && y <= y1 && z >= z0 && z <= z1;
    }

    bool overlapsInterior(const PieceBox& o) const {
        int ix = std::min(x1, o.x1) - std::max(x0, o.x0);
        int iy = std::min(y1, o.y1) - std::max(y0, o.y0);
        int iz = std::min(z1, o.z1) - std::max(z0, o.z0);
        return ix >= 1 && iy >= 1 && iz >= 1;
    }
};

inline bool templateIsAirContainer(const NbtTemplate& tpl) {
    const auto& pal = !tpl.palettes.empty() ? tpl.palettes[0] : tpl.palette;
    for (const NbtBlockEntry& b : tpl.blocks) {
        if (b.paletteIdx < 0 || static_cast<size_t>(b.paletteIdx) >= pal.size()) continue;
        const std::string& bn = pal[static_cast<size_t>(b.paletteIdx)].blockName;
        if (bn != "air" && bn != "cave_air" && bn != "void_air" &&
            bn != "structure_void" && bn != "structure_block" && bn != "jigsaw") {
            return false;
        }
    }
    return true;
}

struct PlacedJigsawNode {
    std::string tplName;
    int wx = 0, wy = 0, wz = 0;
    int rot = 0;
    int depth = 0;
    bool terrainMatching = false;
};

} // namespace

const char* structureId(StructureType type) {
    size_t idx = static_cast<size_t>(type);
    return idx < static_cast<size_t>(StructureType::Count) ? kSpecs[idx].id : "unknown";
}

const char* structureDisplayName(StructureType type) {
    size_t idx = static_cast<size_t>(type);
    return idx < static_cast<size_t>(StructureType::Count) ? kSpecs[idx].displayName : "Desconocida";
}

DimensionID structureDefaultDimension(StructureType type) {
    size_t idx = static_cast<size_t>(type);
    return idx < static_cast<size_t>(StructureType::Count) ? kSpecs[idx].dim : DimensionID::Overworld;
}

bool parseStructureName(const std::string& input, StructureType& outType) {
    std::string s;
    s.reserve(input.size());
    for (char c : input) {
        if (c == '-' || c == ' ') s.push_back('_');
        else s.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (s.rfind("minecraft:", 0) == 0) s = s.substr(10);

    if (s == "desert_temple" || s == "temple" || s == "templo" || s == "templo_desierto" || s == "desert_pyramid") {
        outType = StructureType::DesertTemple; return true;
    }
    if (s == "village" || s == "aldea" || s == "pueblo") {
        outType = StructureType::Village; return true;
    }
    if (s == "stronghold" || s == "fortaleza_end" || s == "portal_end") {
        outType = StructureType::Stronghold; return true;
    }
    if (s == "jungle_temple" || s == "jungle_pyramid" || s == "templo_jungla") {
        outType = StructureType::JungleTemple; return true;
    }
    if (s == "igloo" || s == "iglu") {
        outType = StructureType::Igloo; return true;
    }
    if (s == "witch_hut" || s == "swamp_hut" || s == "cabana" || s == "bruja") {
        outType = StructureType::WitchHut; return true;
    }
    if (s == "pillager_outpost" || s == "outpost" || s == "pillager" || s == "torre") {
        outType = StructureType::PillagerOutpost; return true;
    }
    if (s == "ruined_portal" || s == "portal" || s == "portal_ruinas") {
        outType = StructureType::RuinedPortal; return true;
    }
    if (s == "woodland_mansion" || s == "mansion") {
        outType = StructureType::WoodlandMansion; return true;
    }
    if (s == "ocean_monument" || s == "monument" || s == "monumento") {
        outType = StructureType::OceanMonument; return true;
    }
    if (s == "nether_fortress" || s == "fortress" || s == "fortaleza" || s == "fortaleza_nether") {
        outType = StructureType::NetherFortress; return true;
    }
    if (s == "bastion_remnant" || s == "bastion") {
        outType = StructureType::BastionRemnant; return true;
    }
    if (s == "end_city" || s == "endcity" || s == "ciudad_end") {
        outType = StructureType::EndCity; return true;
    }
    if (s == "ancient_city" || s == "ciudad_antigua" || s == "warden") {
        outType = StructureType::AncientCity; return true;
    }
    if (s == "trial_chambers" || s == "trial_chamber" || s == "camaras" || s == "camara") {
        outType = StructureType::TrialChambers; return true;
    }
    if (s == "trail_ruins" || s == "trail_ruin" || s == "ruinas_sendero") {
        outType = StructureType::TrailRuins; return true;
    }
    if (s == "shipwreck" || s == "barco" || s == "naufragio") {
        outType = StructureType::Shipwreck; return true;
    }
    if (s == "ocean_ruin" || s == "ocean_ruins" || s == "underwater_ruin" || s == "ruina_oceanica") {
        outType = StructureType::OceanRuin; return true;
    }
    if (s == "mineshaft" || s == "mina") {
        outType = StructureType::Mineshaft; return true;
    }
    if (s == "desert_well" || s == "well" || s == "pozo") {
        outType = StructureType::DesertWell; return true;
    }
    return false;
}

bool WorldGen::sampleStructureInCell(StructureType type, int gx, int gz, DimensionID dim, StructureInfo& outInfo) const {
    const StructureSpec& spec = kSpecs[static_cast<size_t>(type)];
    if (type == StructureType::RuinedPortal) {
        if (dim != DimensionID::Overworld && dim != DimensionID::Nether) return false;
    } else if (spec.dim != dim) {
        return false;
    }

    uint64_t saltedSeed = seed_ ^ spec.salt ^ (dim == DimensionID::Nether ? 0x998877ULL : 0ULL);
    uint32_t h = hash3D(gx, static_cast<int>(type) + 17, gz, saltedSeed);

    int margin = std::min(16, spec.cellSize / 5);
    int span = std::max(8, spec.cellSize - 2 * margin);
    int cx = gx * spec.cellSize + margin + static_cast<int>((h >> 4) % static_cast<uint32_t>(span));
    int cz = gz * spec.cellSize + margin + static_cast<int>((h >> 14) % static_cast<uint32_t>(span));

    int cy = 64;
    if (dim == DimensionID::Overworld) {
        ColumnParams cp = sampleColumn(cx, cz);
        int surfY = static_cast<int>(std::round(cp.baseHeight));

        auto isOceanB = [](BiomeID b) {
            return b == BiomeID::Ocean || b == BiomeID::DeepOcean || b == BiomeID::FrozenOcean;
        };

        switch (type) {
            case StructureType::DesertTemple:
                if (cp.biome != BiomeID::Desert || surfY < SEA_LEVEL + 1 || surfY > 92 || (h % 3 == 0)) return false;
                cy = surfY;
                break;

            case StructureType::Village: {
                bool validBiome = (cp.biome == BiomeID::Plains || cp.biome == BiomeID::SunflowerPlains ||
                                   cp.biome == BiomeID::Meadow || cp.biome == BiomeID::Desert ||
                                   cp.biome == BiomeID::Savanna || cp.biome == BiomeID::Taiga ||
                                   cp.biome == BiomeID::SnowyPeaks);
                if (!validBiome || surfY < SEA_LEVEL + 2 || surfY > 96 || (h % 2 != 0)) return false;
                float hE = sampleColumn(cx + 12, cz).baseHeight;
                float hW = sampleColumn(cx - 12, cz).baseHeight;
                float hN = sampleColumn(cx, cz - 12).baseHeight;
                float hS = sampleColumn(cx, cz + 12).baseHeight;
                if (std::abs(hE - hW) > 7.5f || std::abs(hN - hS) > 7.5f) return false;
                cy = surfY;
                break;
            }

            case StructureType::Stronghold: {
                float dist = std::hypot(static_cast<float>(cx), static_cast<float>(cz));
                if (dist < 140.0f || surfY < 42 || (h % 5 == 0)) return false;
                cy = 24 + static_cast<int>((h >> 22) % 10);
                break;
            }

            case StructureType::JungleTemple:
                if (cp.biome != BiomeID::Jungle || surfY < SEA_LEVEL + 1 || surfY > 96 || (h % 3 == 0)) return false;
                cy = surfY;
                break;

            case StructureType::Igloo:
                if ((cp.biome != BiomeID::SnowyPeaks && cp.biome != BiomeID::Taiga) ||
                    surfY < SEA_LEVEL + 2 || surfY > 112 || (h % 2 != 0)) return false;
                cy = surfY;
                break;

            case StructureType::WitchHut:
                if (cp.biome != BiomeID::Swamp || surfY > SEA_LEVEL + 5 || (h % 3 == 0)) return false;
                cy = std::max(SEA_LEVEL + 3, surfY + 3);
                break;

            case StructureType::PillagerOutpost: {
                bool validBiome = (cp.biome == BiomeID::Plains || cp.biome == BiomeID::SunflowerPlains ||
                                   cp.biome == BiomeID::Meadow || cp.biome == BiomeID::Desert ||
                                   cp.biome == BiomeID::Savanna || cp.biome == BiomeID::Taiga ||
                                   cp.biome == BiomeID::SnowyPeaks || cp.biome == BiomeID::WindsweptHills);
                if (!validBiome || surfY < SEA_LEVEL + 2 || surfY > 98 || (h % 3 != 0)) return false;
                cy = surfY;
                break;
            }

            case StructureType::RuinedPortal:
                if (isOceanB(cp.biome) || surfY < SEA_LEVEL + 1 || surfY > 104 || (h % 3 != 0)) return false;
                cy = surfY;
                break;

            case StructureType::WoodlandMansion: {
                bool validBiome = (cp.biome == BiomeID::DarkForest || cp.biome == BiomeID::Forest ||
                                   cp.biome == BiomeID::BirchForest || cp.biome == BiomeID::Taiga ||
                                   cp.biome == BiomeID::Meadow);
                if (!validBiome || surfY < SEA_LEVEL + 2 || surfY > 92 || (h % 2 != 0)) return false;
                cy = surfY;
                break;
            }

            case StructureType::OceanMonument:
                if ((cp.biome != BiomeID::Ocean && cp.biome != BiomeID::DeepOcean) || surfY > SEA_LEVEL - 7 || (h % 3 == 0)) return false;
                cy = surfY;
                break;

            case StructureType::AncientCity:
                if (isOceanB(cp.biome) || surfY < 60 || (h % 3 == 0)) return false;
                cy = 14 + static_cast<int>((h >> 20) % 6);
                break;

            case StructureType::TrialChambers:
                if (isOceanB(cp.biome) || surfY < 50 || (h % 2 != 0)) return false;
                cy = 18 + static_cast<int>((h >> 20) % 8);
                break;

            case StructureType::TrailRuins: {
                bool validBiome = (cp.biome == BiomeID::Taiga || cp.biome == BiomeID::BirchForest ||
                                   cp.biome == BiomeID::Forest || cp.biome == BiomeID::DarkForest ||
                                   cp.biome == BiomeID::Jungle || cp.biome == BiomeID::SnowyPeaks);
                if (!validBiome || surfY < SEA_LEVEL + 4 || surfY > 96 || (h % 3 != 0)) return false;
                cy = std::max(24, surfY - 10);
                break;
            }

            case StructureType::Shipwreck:
                if ((!isOceanB(cp.biome) && cp.biome != BiomeID::Beach) ||
                    surfY > SEA_LEVEL + 2 || (h % 2 != 0)) return false;
                cy = std::max(12, surfY - 1);
                break;

            case StructureType::OceanRuin:
                if (!isOceanB(cp.biome) || surfY > SEA_LEVEL - 3 || (h % 2 != 0)) return false;
                cy = std::max(12, surfY - 1);
                break;

            case StructureType::Mineshaft:
                if (isOceanB(cp.biome) || (h % 2 != 0)) return false;
                cy = 22 + static_cast<int>((h >> 20) % 14);
                break;

            case StructureType::DesertWell:
                if (cp.biome != BiomeID::Desert || surfY < SEA_LEVEL + 1 || surfY > 92 || (h % 3 != 0)) return false;
                cy = surfY;
                break;

            default:
                return false;
        }
    } else if (dim == DimensionID::Nether) {
        if (type == StructureType::NetherFortress) {
            if (h % 3 == 0) return false;
            cy = 48 + static_cast<int>((h >> 22) % 8);
        } else if (type == StructureType::BastionRemnant) {
            if (h % 2 != 0) return false;
            cy = 46 + static_cast<int>((h >> 22) % 8);
        } else if (type == StructureType::RuinedPortal) {
            if (h % 3 != 0) return false;
            cy = 36 + static_cast<int>((h >> 22) % 10);
        } else {
            return false;
        }
    } else { // End
        if (type != StructureType::EndCity || (h % 4 == 0)) return false;
        float dist = std::hypot(static_cast<float>(cx), static_cast<float>(cz));
        if (dist < 268.0f) return false;
        float edgeFade = std::clamp((dist - 230.0f) / 36.0f, 0.0f, 1.0f);
        float isle = static_cast<float>(continentalNoise_.fbm2D(cx * 0.011, cz * 0.011, 3)) +
                     static_cast<float>(weirdnessNoise_.fbm2D(cx * 0.028, cz * 0.028, 2)) * 0.35f;
        if (isle * edgeFade <= 0.16f) return false;
        float t = std::clamp((isle * edgeFade - 0.14f) / 0.36f, 0.0f, 1.0f);
        cy = 56 + static_cast<int>(std::round(detailNoise_.noise2D(cx * 0.04, cz * 0.04) * 5.0f + t * 10.0f));
    }

    outInfo.type = type;
    outInfo.dim = dim;
    outInfo.wx = cx;
    outInfo.wy = cy;
    outInfo.wz = cz;
    outInfo.radius = spec.maxRadius;
    outInfo.variantHash = h;
    outInfo.id = spec.id;
    outInfo.displayName = spec.displayName;
    return true;
}

bool WorldGen::findNearestStructure(StructureType type, int originX, int originZ, DimensionID dim, StructureInfo& outInfo) const {
    const StructureSpec& spec = kSpecs[static_cast<size_t>(type)];
    int ogx = floorDiv(originX, spec.cellSize);
    int ogz = floorDiv(originZ, spec.cellSize);

    double bestDistSq = 1e30;
    bool found = false;

    for (int ring = 0; ring <= 28; ++ring) {
        for (int dz = -ring; dz <= ring; ++dz) {
            for (int dx = -ring; dx <= ring; ++dx) {
                if (ring > 0 && std::abs(dx) != ring && std::abs(dz) != ring) continue;
                StructureInfo cand;
                if (!sampleStructureInCell(type, ogx + dx, ogz + dz, dim, cand)) continue;
                double ddx = static_cast<double>(cand.wx - originX);
                double ddz = static_cast<double>(cand.wz - originZ);
                double d2 = ddx * ddx + ddz * ddz;
                if (d2 < bestDistSq) {
                    bestDistSq = d2;
                    outInfo = cand;
                    found = true;
                }
            }
        }
        if (found && ring >= 1) break;
    }
    return found;
}

void WorldGen::stampNbtPiece(AssembledStructure& out, const std::string& tplName, int wx, int wy, int wz, int rot,
                             const BlockRegistry& reg, uint32_t seedHash, bool terrainMatch, int baseSurfY,
                             bool mirrorAir, const std::string& processor) const {
    if (!nbtLib_) return;
    const NbtTemplate* tpl = nbtLib_->getTemplate(tplName);
    if (!tpl || !tpl->valid) return;

    const std::vector<NbtPaletteEntry>& activePal =
        !tpl->palettes.empty() ? tpl->palettes[seedHash % tpl->palettes.size()] : tpl->palette;
    if (activePal.empty()) return;

    int rotSX = 0, rotSZ = 0;
    NbtStructureLibrary::rotatedSize(tpl->sizeX, tpl->sizeZ, rot, rotSX, rotSZ);

    std::vector<int> colSurfCache;
    if (terrainMatch && rotSX > 0 && rotSZ > 0) {
        colSurfCache.resize(static_cast<size_t>(rotSX * rotSZ), baseSurfY);
        for (int rx = 0; rx < rotSX; ++rx) {
            for (int rz = 0; rz < rotSZ; ++rz) {
                colSurfCache[static_cast<size_t>(rx * rotSZ + rz)] =
                    static_cast<int>(std::floor(sampleColumn(wx + rx, wz + rz).baseHeight));
            }
        }
    }

    const bool isOutpostRot = (processor == "outpost_rot");
    const bool isStreet = (processor.rfind("street_", 0) == 0);
    const bool isMoss10 = (processor == "mossify_10_percent");
    const bool isMoss20 = (processor == "mossify_20_percent");
    const bool isMoss70 = (processor == "mossify_70_percent");
    const bool isBastion = (processor == "bastion_generic_degradation" || processor == "rampart_degradation" ||
                            processor == "high_rampart" || processor == "high_wall" || processor == "bridge" ||
                            processor == "housing" || processor == "stable_degradation" || processor == "side_wall_degradation");
    const bool isAncient = (processor.rfind("ancient_city", 0) == 0);
    const bool isTrial = (processor == "trial_chambers_copper_bulb_degradation");

    for (const NbtBlockEntry& b : tpl->blocks) {
        if (b.paletteIdx < 0 || static_cast<size_t>(b.paletteIdx) >= activePal.size()) continue;
        const NbtPaletteEntry& entry = activePal[static_cast<size_t>(b.paletteIdx)];

        if (entry.blockName == "structure_void" || entry.blockName == "structure_block") continue;

        int rx = 0, rz = 0;
        NbtStructureLibrary::rotatePos(b.x, b.z, tpl->sizeX, tpl->sizeZ, rot, rx, rz);
        int worldX = wx + rx;
        int worldZ = wz + rz;
        int worldY = terrainMatch
            ? (colSurfCache[static_cast<size_t>(rx * rotSZ + rz)] + b.y)
            : (wy + b.y);
        if (worldY <= 1 || worldY >= CHUNK_H - 1) continue;

        uint32_t bh = hash3D(worldX, worldY, worldZ, static_cast<uint64_t>(seedHash) ^ 0x5A179ULL);

        if (isOutpostRot && (bh % 20 != 0)) continue;

        NbtPaletteEntry resolvedEntry = entry;
        if (b.hasJigsaw) {
            resolvedEntry = NbtStructureLibrary::parseBlockStateString(
                b.jigsaw.finalState.empty() ? "minecraft:air" : b.jigsaw.finalState);
        }

        // Authentic Mojang processor transforms
        if (isStreet) {
            if (resolvedEntry.blockName == "dirt_path") {
                if (worldY <= SEA_LEVEL) resolvedEntry.blockName = "oak_planks";
                else if (bh % 10 == 0) resolvedEntry.blockName = "grass_block";
            } else if ((resolvedEntry.blockName == "grass_block" || resolvedEntry.blockName == "dirt") &&
                       worldY <= SEA_LEVEL) {
                continue;
            }
        } else if (isMoss10 || isMoss20 || isMoss70) {
            uint32_t chance = isMoss70 ? 70u : (isMoss20 ? 20u : 10u);
            if ((bh % 100u) < chance) {
                if (resolvedEntry.blockName == "stone_bricks") resolvedEntry.blockName = "mossy_stone_bricks";
                else if (resolvedEntry.blockName == "cobblestone") resolvedEntry.blockName = "mossy_cobblestone";
            }
        } else if (isBastion) {
            if (resolvedEntry.blockName == "polished_blackstone_bricks" && (bh % 10u) < 3u) {
                resolvedEntry.blockName = "cracked_polished_blackstone_bricks";
            } else if (resolvedEntry.blockName == "blackstone" && (bh % 16u) == 0u) {
                resolvedEntry.blockName = "gilded_blackstone";
            }
        } else if (isAncient) {
            if (resolvedEntry.blockName == "deepslate_bricks" && (bh % 5u) == 0u) {
                resolvedEntry.blockName = "cracked_deepslate_bricks";
            } else if (resolvedEntry.blockName == "deepslate_tiles" && (bh % 5u) == 0u) {
                resolvedEntry.blockName = "cracked_deepslate_tiles";
            }
        } else if (isTrial) {
            if (resolvedEntry.blockName == "waxed_copper_bulb" && (bh % 4u) == 0u) {
                resolvedEntry.blockName = "waxed_oxidized_copper_bulb";
            }
        }

        auto [bid, meta] = NbtStructureLibrary::resolveBlockState(resolvedEntry, rot, reg);
        if (bid == Blocks::Air) {
            if (mirrorAir && (resolvedEntry.blockName == "air" || resolvedEntry.blockName == "cave_air")) {
                out.addVoxel(worldX, worldY, worldZ, Blocks::Air, 0, false);
            }
            continue;
        }
        out.addVoxel(worldX, worldY, worldZ, bid, meta, false);
    }
}

void WorldGen::assembleJigsawStructure(AssembledStructure& out, const StructureInfo& info,
                                       const std::string& startPool, int maxDepth, int maxPieces,
                                       bool surfaceSnap, const BlockRegistry& reg) const {
    if (!nbtLib_) return;
    const TemplatePool* sPool = nbtLib_->getPool(resolvePoolAlias(startPool, info.variantHash));
    if (!sPool || !sPool->valid) return;

    uint32_t rng = info.variantHash ^ 0xA53C9E21U;
    auto nextRng = [&]() -> uint32_t {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };

    const TemplatePoolElement& rootEl = pickWeightedElement(*sPool, nextRng());
    const NbtTemplate* rootTpl = nbtLib_->getTemplate(rootEl.location);
    if (!rootTpl || !rootTpl->valid) return;

    int rootRot = static_cast<int>(nextRng() & 3u);
    int rSX = 0, rSZ = 0;
    NbtStructureLibrary::rotatedSize(rootTpl->sizeX, rootTpl->sizeZ, rootRot, rSX, rSZ);
    int rootX = info.wx - rSX / 2;
    int rootZ = info.wz - rSZ / 2;
    int rootY = std::clamp(info.wy, 4, CHUNK_H - rootTpl->sizeY - 4);

    stampNbtPiece(out, rootEl.location, rootX, rootY, rootZ, rootRot, reg,
                  info.variantHash, rootEl.terrainMatching && surfaceSnap, rootY, true, rootEl.processors);
    for (const auto& extra : rootEl.extraLocations) {
        stampNbtPiece(out, extra.location, rootX, rootY, rootZ, rootRot, reg,
                      info.variantHash, rootEl.terrainMatching && surfaceSnap, rootY, true, extra.processors);
    }

    std::vector<PieceBox> placedBoxes;
    placedBoxes.reserve(static_cast<size_t>(maxPieces));
    placedBoxes.push_back({rootX, rootY, rootZ, rootX + rSX - 1, rootY + rootTpl->sizeY - 1, rootZ + rSZ - 1,
                           templateIsAirContainer(*rootTpl)});

    std::deque<PlacedJigsawNode> queue;
    queue.push_back({rootEl.location, rootX, rootY, rootZ, rootRot, 0, rootEl.terrainMatching});

    int piecesPlaced = 1;
    const int maxSpread = std::max(32, info.radius);

    while (!queue.empty() && piecesPlaced < maxPieces) {
        PlacedJigsawNode cur = std::move(queue.front());
        queue.pop_front();
        if (cur.depth >= maxDepth) continue;

        const NbtTemplate* pTpl = nbtLib_->getTemplate(cur.tplName);
        if (!pTpl || pTpl->jigsaws.empty()) continue;

        // Deterministic shuffled order of parent jigsaws
        std::vector<size_t> jOrder(pTpl->jigsaws.size());
        for (size_t i = 0; i < jOrder.size(); ++i) jOrder[i] = i;
        for (size_t i = jOrder.size(); i > 1; --i) {
            std::swap(jOrder[i - 1], jOrder[nextRng() % i]);
        }

        for (size_t ji : jOrder) {
            if (piecesPlaced >= maxPieces) break;
            const NbtBlockEntry& pb = pTpl->jigsaws[ji];
            if (pb.paletteIdx < 0 || static_cast<size_t>(pb.paletteIdx) >= pTpl->palette.size()) continue;
            if (pb.jigsaw.pool.empty() || pb.jigsaw.pool == "empty") continue;

            std::string poolName = resolvePoolAlias(pb.jigsaw.pool, info.variantHash ^ static_cast<uint32_t>(piecesPlaced * 31));
            const TemplatePool* cPool = nbtLib_->getPool(poolName);
            if (!cPool || !cPool->valid) continue;

            int pLocX = 0, pLocZ = 0;
            NbtStructureLibrary::rotatePos(pb.x, pb.z, pTpl->sizeX, pTpl->sizeZ, cur.rot, pLocX, pLocZ);
            int pRSX = 0, pRSZ = 0;
            NbtStructureLibrary::rotatedSize(pTpl->sizeX, pTpl->sizeZ, cur.rot, pRSX, pRSZ);

            int pBaseY = cur.wy;
            if (cur.terrainMatching && surfaceSnap) {
                pBaseY = static_cast<int>(std::floor(sampleColumn(cur.wx + pLocX, cur.wz + pLocZ).baseHeight));
            }
            int jwX = cur.wx + pLocX;
            int jwY = pBaseY + pb.y;
            int jwZ = cur.wz + pLocZ;

            std::string rawPOrient = pTpl->palette[static_cast<size_t>(pb.paletteIdx)].getProp("orientation");
            std::string rotPOrient = NbtStructureLibrary::rotateOrientation(
                rawPOrient.empty() ? "north_up" : rawPOrient, cur.rot);
            auto [pFront, pTop] = splitOrientation(rotPOrient);

            int offX = 0, offY = 0, offZ = 0;
            NbtStructureLibrary::facingToOffset(pFront, offX, offY, offZ);
            int targetWX = jwX + offX;
            int targetWY = jwY + offY;
            int targetWZ = jwZ + offZ;

            if (std::abs(targetWX - info.wx) > maxSpread || std::abs(targetWZ - info.wz) > maxSpread) continue;

            std::string needFront = oppositeFacing(pFront);
            const TemplatePool* activePool = cPool;

            auto tryPool = [&](const TemplatePool* poolPtr) -> bool {
                if (!poolPtr || !poolPtr->valid) return false;
                const int tries = std::min<int>(8, static_cast<int>(poolPtr->elements.size()) * 2);
                for (int t = 0; t < tries; ++t) {
                    const TemplatePoolElement& el = pickWeightedElement(*poolPtr, nextRng());
                    const NbtTemplate* cTpl = nbtLib_->getTemplate(el.location);
                    if (!cTpl || !cTpl->valid || cTpl->jigsaws.empty()) continue;

                    std::vector<size_t> cOrder(cTpl->jigsaws.size());
                    for (size_t i = 0; i < cOrder.size(); ++i) cOrder[i] = i;
                    for (size_t i = cOrder.size(); i > 1; --i) {
                        std::swap(cOrder[i - 1], cOrder[nextRng() % i]);
                    }

                    for (size_t ci : cOrder) {
                        const NbtBlockEntry& cb = cTpl->jigsaws[ci];
                        if (cb.paletteIdx < 0 || static_cast<size_t>(cb.paletteIdx) >= cTpl->palette.size()) continue;
                        if (cb.jigsaw.name != pb.jigsaw.target) continue;

                        std::string rawCOrient = cTpl->palette[static_cast<size_t>(cb.paletteIdx)].getProp("orientation");
                        auto [rawCFront, rawCTop] = splitOrientation(rawCOrient.empty() ? "north_up" : rawCOrient);
                        if (isVerticalDir(needFront) != isVerticalDir(rawCFront)) continue;

                        int startRot = static_cast<int>(nextRng() & 3u);
                        for (int rStep = 0; rStep < 4; ++rStep) {
                            int cRot = (startRot + rStep) & 3;
                            std::string rotCOrient = NbtStructureLibrary::rotateOrientation(
                                rawCOrient.empty() ? "north_up" : rawCOrient, cRot);
                            auto [cFront, cTop] = splitOrientation(rotCOrient);
                            if (cFront != needFront) continue;
                            if (pb.jigsaw.joint == "aligned" && cTop != pTop) continue;

                            int cLocX = 0, cLocZ = 0;
                            NbtStructureLibrary::rotatePos(cb.x, cb.z, cTpl->sizeX, cTpl->sizeZ, cRot, cLocX, cLocZ);
                            int cWX = targetWX - cLocX;
                            int cWY = targetWY - cb.y;
                            int cWZ = targetWZ - cLocZ;

                            int cRSX = 0, cRSZ = 0;
                            NbtStructureLibrary::rotatedSize(cTpl->sizeX, cTpl->sizeZ, cRot, cRSX, cRSZ);

                            if (cWX + cRSX / 2 < info.wx - maxSpread || cWX + cRSX / 2 > info.wx + maxSpread ||
                                cWZ + cRSZ / 2 < info.wz - maxSpread || cWZ + cRSZ / 2 > info.wz + maxSpread) {
                                continue;
                            }
                            if (cWY < 3 || cWY + cTpl->sizeY >= CHUNK_H - 2) continue;

                            PieceBox cBox{cWX, cWY, cWZ, cWX + cRSX - 1, cWY + cTpl->sizeY - 1, cWZ + cRSZ - 1,
                                          templateIsAirContainer(*cTpl)};
                            bool singleBlockRollable = (cTpl->sizeX <= 2 && cTpl->sizeZ <= 2 && pb.jigsaw.joint != "aligned");
                            bool blocked = false;
                            if (!singleBlockRollable) {
                                for (const PieceBox& existing : placedBoxes) {
                                    if (existing.isAirContainer && existing.contains(targetWX, targetWY, targetWZ)) {
                                        continue;
                                    }
                                    if (cBox.overlapsInterior(existing)) {
                                        blocked = true;
                                        break;
                                    }
                                }
                            }
                            if (blocked) continue;

                            // Stamp piece (+ optional foundation under rigid buildings on terrain slopes)
                            if (surfaceSnap && !el.terrainMatching && cur.depth > 0 && cTpl->sizeX >= 4 && cTpl->sizeZ >= 4) {
                                ColumnParams cpFound = sampleColumn(cWX + cRSX / 2, cWZ + cRSZ / 2);
                                BlockID foundMat = (cpFound.biome == BiomeID::Desert) ? Blocks::Sandstone : Blocks::Cobblestone;
                                for (int fx = 0; fx < cRSX; ++fx) {
                                    for (int fz = 0; fz < cRSZ; ++fz) {
                                        int sy = static_cast<int>(std::floor(sampleColumn(cWX + fx, cWZ + fz).baseHeight));
                                        for (int fy = std::max(4, sy - 4); fy < cWY; ++fy) {
                                            out.addVoxel(cWX + fx, fy, cWZ + fz, foundMat, 0, false);
                                        }
                                    }
                                }
                            }

                            stampNbtPiece(out, el.location, cWX, cWY, cWZ, cRot, reg,
                                          info.variantHash ^ static_cast<uint32_t>(piecesPlaced * 97),
                                          el.terrainMatching && surfaceSnap, cWY, !singleBlockRollable, el.processors);
                            for (const auto& extra : el.extraLocations) {
                                stampNbtPiece(out, extra.location, cWX, cWY, cWZ, cRot, reg,
                                              info.variantHash ^ static_cast<uint32_t>(piecesPlaced * 97),
                                              el.terrainMatching && surfaceSnap, cWY, !singleBlockRollable, extra.processors);
                            }

                            if (!singleBlockRollable) {
                                placedBoxes.push_back(cBox);
                            }
                            ++piecesPlaced;
                            queue.push_back({el.location, cWX, cWY, cWZ, cRot, cur.depth + 1, el.terrainMatching});
                            return true;
                        }
                    }
                }
                return false;
            };

            if (!tryPool(activePool) && !activePool->fallback.empty() && activePool->fallback != "empty") {
                const TemplatePool* fbPool = nbtLib_->getPool(resolvePoolAlias(activePool->fallback, info.variantHash));
                (void)tryPool(fbPool);
            }
        }
    }
}

std::shared_ptr<const AssembledStructure> WorldGen::getOrBuildStructure(const StructureInfo& info, int gx, int gz,
                                                                          const BlockRegistry& reg) const {
    const uint64_t key = makeCacheKey(info.type, info.dim, gx, gz);
    if (structCache_) {
        std::lock_guard<std::mutex> lock(structCache_->mutex);
        auto it = structCache_->map.find(key);
        if (it != structCache_->map.end()) {
            return it->second;
        }
    }

    auto assembled = std::make_shared<AssembledStructure>();
    int rot = static_cast<int>(info.variantHash & 3u);

    switch (info.type) {
        case StructureType::DesertTemple:
            assembleDesertPyramid(*assembled, info, reg);
            break;

        case StructureType::JungleTemple:
            assembleJungleTemple(*assembled, info, reg);
            break;

        case StructureType::WitchHut:
            assembleSwampHut(*assembled, info, reg);
            break;

        case StructureType::Stronghold:
            assembleStronghold(*assembled, info, reg);
            break;

        case StructureType::NetherFortress:
            assembleNetherFortress(*assembled, info, reg);
            break;

        case StructureType::OceanMonument:
            assembleOceanMonument(*assembled, info, reg);
            break;

        case StructureType::Mineshaft:
            assembleMineshaft(*assembled, info, reg);
            break;

        case StructureType::Igloo:
            assembleIgloo(*assembled, info, reg);
            break;

        case StructureType::EndCity:
            assembleEndCity(*assembled, info, reg);
            break;

        case StructureType::WoodlandMansion:
            assembleWoodlandMansion(*assembled, info, reg);
            break;

        case StructureType::Village: {
            BiomeID b = sampleBiome(info.wx, info.wz, info.dim);
            std::string startPool = "village/plains/town_centers";
            if (b == BiomeID::Desert) startPool = "village/desert/town_centers";
            else if (b == BiomeID::Savanna) startPool = "village/savanna/town_centers";
            else if (b == BiomeID::Taiga) startPool = "village/taiga/town_centers";
            else if (b == BiomeID::SnowyPeaks) startPool = "village/snowy/town_centers";
            assembleJigsawStructure(*assembled, info, startPool, 5, 28, true, reg);
            break;
        }

        case StructureType::PillagerOutpost:
            assembleJigsawStructure(*assembled, info, "pillager_outpost/base_plates", 4, 12, true, reg);
            break;

        case StructureType::BastionRemnant:
            assembleJigsawStructure(*assembled, info, "bastion/starts", 5, 22, false, reg);
            break;

        case StructureType::AncientCity:
            assembleJigsawStructure(*assembled, info, "ancient_city/city_center", 5, 24, false, reg);
            break;

        case StructureType::TrialChambers:
            assembleJigsawStructure(*assembled, info, "trial_chambers/chamber/end", 6, 24, false, reg);
            break;

        case StructureType::TrailRuins:
            assembleJigsawStructure(*assembled, info, "trail_ruins/tower", 5, 18, false, reg);
            break;

        case StructureType::RuinedPortal: {
            static constexpr const char* kPortals[13] = {
                "ruined_portal/portal_1", "ruined_portal/portal_2", "ruined_portal/portal_3",
                "ruined_portal/portal_4", "ruined_portal/portal_5", "ruined_portal/portal_6",
                "ruined_portal/portal_7", "ruined_portal/portal_8", "ruined_portal/portal_9",
                "ruined_portal/portal_10", "ruined_portal/giant_portal_1", "ruined_portal/giant_portal_2",
                "ruined_portal/giant_portal_3"
            };
            const char* tpl = kPortals[(info.variantHash >> 6) % 13];
            stampNbtPiece(*assembled, tpl, info.wx - 5, info.wy - 2, info.wz - 5, rot, reg,
                          info.variantHash, false, info.wy, false, "");
            break;
        }

        case StructureType::Shipwreck: {
            static constexpr const char* kShips[8] = {
                "shipwreck/with_mast", "shipwreck/with_mast_degraded",
                "shipwreck/rightsideup_full", "shipwreck/rightsideup_full_degraded",
                "shipwreck/sideways_full", "shipwreck/upsidedown_full",
                "shipwreck/rightsideup_fronthalf", "shipwreck/rightsideup_backhalf"
            };
            const char* tpl = kShips[(info.variantHash >> 6) % 8];
            stampNbtPiece(*assembled, tpl, info.wx - 6, info.wy, info.wz - 10, rot, reg,
                          info.variantHash, false, info.wy, false, "");
            break;
        }

        case StructureType::OceanRuin: {
            static constexpr const char* kRuins[10] = {
                "underwater_ruin/mossy_1", "underwater_ruin/mossy_2", "underwater_ruin/mossy_3",
                "underwater_ruin/brick_1", "underwater_ruin/brick_2", "underwater_ruin/cracked_1",
                "underwater_ruin/big_mossy_1", "underwater_ruin/big_brick_1",
                "underwater_ruin/warm_1", "underwater_ruin/big_warm_4"
            };
            const char* tpl = kRuins[(info.variantHash >> 6) % 10];
            stampNbtPiece(*assembled, tpl, info.wx - 4, info.wy, info.wz - 4, rot, reg,
                          info.variantHash, false, info.wy, false, "mossify_20_percent");
            break;
        }

        case StructureType::DesertWell:
            stampNbtPiece(*assembled, "desert_well/well", info.wx - 2, info.wy - 1, info.wz - 2, rot, reg,
                          info.variantHash, false, info.wy, false, "");
            break;

        default:
            break;
    }

    if (structCache_) {
        std::lock_guard<std::mutex> lock(structCache_->mutex);
        auto [it, inserted] = structCache_->map.emplace(key, assembled);
        if (!inserted) {
            return it->second;
        }
        structCache_->lru.push_back(key);
        while (structCache_->lru.size() > 48) {
            uint64_t evict = structCache_->lru.front();
            structCache_->lru.pop_front();
            structCache_->map.erase(evict);
        }
    }
    return assembled;
}

void WorldGen::applyStructuresToChunk(Chunk& chunk, DimensionID dim, const BlockRegistry& reg) const {
    const int baseX = chunk.coord().x * CHUNK_W;
    const int baseZ = chunk.coord().z * CHUNK_D;

    for (size_t i = 0; i < static_cast<size_t>(StructureType::Count); ++i) {
        const StructureSpec& spec = kSpecs[i];
        if (spec.type == StructureType::RuinedPortal) {
            if (dim != DimensionID::Overworld && dim != DimensionID::Nether) continue;
        } else if (spec.dim != dim) {
            continue;
        }

        int gx0 = floorDiv(baseX - spec.maxRadius, spec.cellSize);
        int gx1 = floorDiv(baseX + CHUNK_W - 1 + spec.maxRadius, spec.cellSize);
        int gz0 = floorDiv(baseZ - spec.maxRadius, spec.cellSize);
        int gz1 = floorDiv(baseZ + CHUNK_D - 1 + spec.maxRadius, spec.cellSize);

        for (int gz = gz0; gz <= gz1; ++gz) {
            for (int gx = gx0; gx <= gx1; ++gx) {
                StructureInfo info;
                if (!sampleStructureInCell(spec.type, gx, gz, dim, info)) continue;
                if (info.wx + info.radius < baseX || info.wx - info.radius >= baseX + CHUNK_W ||
                    info.wz + info.radius < baseZ || info.wz - info.radius >= baseZ + CHUNK_D) {
                    continue;
                }
                auto assembled = getOrBuildStructure(info, gx, gz, reg);
                if (assembled) {
                    assembled->applyToChunk(chunk);
                }
            }
        }
    }
}

} // namespace mc
