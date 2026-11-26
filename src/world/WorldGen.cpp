#include "world/WorldGen.hpp"
#include "core/PathUtils.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace mc {

WorldGen::WorldGen(uint64_t seed) {
    nbtLib_ = std::make_shared<NbtStructureLibrary>();
    nbtLib_->init(PathUtils::findResourcesDir() / "data" / "minecraft");
    structCache_ = std::make_shared<StructureCacheState>();
    reseed(seed);
}

void WorldGen::reseed(uint64_t seed) {
    seed_ = seed;
    if (structCache_) {
        std::lock_guard<std::mutex> lock(structCache_->mutex);
        structCache_->map.clear();
        structCache_->lru.clear();
    }
    continentalNoise_.reseed(splitmix64(seed ^ 0x1111ULL));
    erosionNoise_.reseed(splitmix64(seed ^ 0x2222ULL));
    weirdnessNoise_.reseed(splitmix64(seed ^ 0x3333ULL));
    detailNoise_.reseed(splitmix64(seed ^ 0x4444ULL));
    jaggedNoise_.reseed(splitmix64(seed ^ 0x5555ULL));
    tempNoise_.reseed(splitmix64(seed ^ 0x6666ULL));
    humidNoise_.reseed(splitmix64(seed ^ 0x7777ULL));
    terrain3DNoise_.reseed(splitmix64(seed ^ 0x8888ULL));
    caveCheeseNoise_.reseed(splitmix64(seed ^ 0x9999ULL));
    caveSpaghettiA_.reseed(splitmix64(seed ^ 0xAAAAULL));
    caveSpaghettiB_.reseed(splitmix64(seed ^ 0xBBBBULL));
    aquiferNoise_.reseed(splitmix64(seed ^ 0xCCCCULL));
    oreNoise_.reseed(splitmix64(seed ^ 0xDDDDULL));
}

float WorldGen::evalSpline(float x, const std::pair<float, float>* pts, int count) {
    if (x <= pts[0].first) return pts[0].second;
    for (int i = 1; i < count; ++i) {
        if (x <= pts[i].first) {
            float t = (x - pts[i - 1].first) / std::max(1e-5f, pts[i].first - pts[i - 1].first);
            float s = t * t * (3.0f - 2.0f * t);
            return pts[i - 1].second + (pts[i].second - pts[i - 1].second) * s;
        }
    }
    return pts[count - 1].second;
}

WorldGen::ExtraGenBlocks WorldGen::resolveExtraGenBlocks(const BlockRegistry& reg) {
    ExtraGenBlocks eb;
    eb.darkOakLeaves = reg.findBlockByName("dark_oak_leaves");
    eb.azaleaLeaves = reg.findBlockByName("azalea_leaves");
    eb.floweringAzaleaLeaves = reg.findBlockByName("flowering_azalea_leaves");
    eb.azalea = reg.findBlockByName("azalea");
    eb.floweringAzalea = reg.findBlockByName("flowering_azalea");
    eb.mossBlock = reg.findBlockByName("moss_block");
    eb.mossCarpet = reg.findBlockByName("moss_carpet");
    eb.dripstoneBlock = reg.findBlockByName("dripstone_block");
    eb.pointedDripstone = reg.findBlockByName("pointed_dripstone");
    eb.tuff = reg.findBlockByName("tuff");
    eb.calcite = reg.findBlockByName("calcite");
    eb.smoothBasalt = reg.findBlockByName("smooth_basalt");
    eb.amethystBlock = reg.findBlockByName("amethyst_block");
    eb.buddingAmethyst = reg.findBlockByName("budding_amethyst");
    eb.amethystCluster = reg.findBlockByName("amethyst_cluster");
    eb.redMushroomBlock = reg.findBlockByName("red_mushroom_block");
    eb.brownMushroomBlock = reg.findBlockByName("brown_mushroom_block");
    eb.mushroomStem = reg.findBlockByName("mushroom_stem");
    eb.mud = reg.findBlockByName("mud");
    eb.blueIce = reg.findBlockByName("blue_ice");
    eb.sculk = reg.findBlockByName("sculk");
    eb.redTerracotta = reg.findBlockByName("red_terracotta");
    eb.yellowTerracotta = reg.findBlockByName("yellow_terracotta");
    eb.whiteTerracotta = reg.findBlockByName("white_terracotta");
    eb.brownTerracotta = reg.findBlockByName("brown_terracotta");
    eb.lightGrayTerracotta = reg.findBlockByName("light_gray_terracotta");
    eb.deepslateCoalOre = reg.findBlockByName("deepslate_coal_ore");
    eb.deepslateCopperOre = reg.findBlockByName("deepslate_copper_ore");
    eb.deepslateGoldOre = reg.findBlockByName("deepslate_gold_ore");
    eb.deepslateRedstoneOre = reg.findBlockByName("deepslate_redstone_ore");
    eb.deepslateLapisOre = reg.findBlockByName("deepslate_lapis_ore");
    eb.deepslateEmeraldOre = reg.findBlockByName("deepslate_emerald_ore");
    eb.seagrass = reg.findBlockByName("seagrass");
    eb.tallSeagrass = reg.findBlockByName("tall_seagrass");
    eb.kelp = reg.findBlockByName("kelp");
    eb.kelpPlant = reg.findBlockByName("kelp_plant");
    eb.seaPickle = reg.findBlockByName("sea_pickle");
    eb.lilyPad = reg.findBlockByName("lily_pad");
    eb.caveVines = reg.findBlockByName("cave_vines");
    eb.caveVinesPlant = reg.findBlockByName("cave_vines_plant");
    eb.glowLichen = reg.findBlockByName("glow_lichen");
    eb.tallGrass = reg.findBlockByName("tall_grass");
    eb.largeFern = reg.findBlockByName("large_fern");
    eb.sunflower = reg.findBlockByName("sunflower");
    eb.roseBush = reg.findBlockByName("rose_bush");
    eb.lilac = reg.findBlockByName("lilac");
    eb.peony = reg.findBlockByName("peony");
    eb.azureBluet = reg.findBlockByName("azure_bluet");
    eb.allium = reg.findBlockByName("allium");
    eb.redTulip = reg.findBlockByName("red_tulip");
    eb.orangeTulip = reg.findBlockByName("orange_tulip");
    eb.whiteTulip = reg.findBlockByName("white_tulip");
    eb.pinkTulip = reg.findBlockByName("pink_tulip");
    eb.lilyOfTheValley = reg.findBlockByName("lily_of_the_valley");
    eb.pinkPetals = reg.findBlockByName("pink_petals");
    eb.sweetBerryBush = reg.findBlockByName("sweet_berry_bush");
    eb.cactusFlower = reg.findBlockByName("cactus_flower");
    eb.shortDryGrass = reg.findBlockByName("short_dry_grass");
    eb.leafLitter = reg.findBlockByName("leaf_litter");
    return eb;
}

WorldGen::ColumnParams WorldGen::sampleColumn(int wx, int wz) const {
    ColumnParams p;
    const double wxD = static_cast<double>(wx);
    const double wzD = static_cast<double>(wz);

    // Organic domain warp (Mojang shiftA / shiftB style) so coastlines and mountain ranges snake naturally
    const double shiftX = detailNoise_.fbm2D(wxD * 0.0020 + 19.3, wzD * 0.0020 - 31.7, 3) * 32.0;
    const double shiftZ = detailNoise_.fbm2D(wxD * 0.0020 - 53.1, wzD * 0.0020 + 71.9, 3) * 32.0;
    const double qx = wxD + shiftX;
    const double qz = wzD + shiftZ;

    // Soft-saturated Mojang multi-noise parameters in [-1, 1] (avoids harsh plateau clipping)
    p.cont = std::tanh(continentalNoise_.fbm2D(qx * 0.00088, qz * 0.00088, 5) * 1.85f);
    p.erosion = std::tanh(erosionNoise_.fbm2D(qx * 0.00120 + 41.2, qz * 0.00120 - 17.8, 4) * 1.85f);
    p.weird = std::tanh(weirdnessNoise_.fbm2D(qx * 0.00155 - 13.7, qz * 0.00155 + 29.4, 4) * 1.85f);
    p.pv = std::clamp(1.0f - std::abs(3.0f * std::abs(p.weird) - 2.0f), -1.0f, 1.0f);

    p.temp = std::tanh(tempNoise_.fbm2D(qx * 0.00098 + 73.1, qz * 0.00098 - 51.4, 3) * 1.80f);
    p.humid = std::tanh(humidNoise_.fbm2D(qx * 0.00098 - 22.9, qz * 0.00098 + 64.5, 3) * 1.80f);

    // Smooth Hermite Continentalness elevation spline (deep oceans -> coasts -> inland plateaus)
    static constexpr std::pair<float, float> contSpline[] = {
        {-1.00f, 27.0f},
        {-0.62f, 34.0f},
        {-0.38f, 45.0f},
        {-0.20f, 56.0f},
        {-0.11f, 62.6f},
        {-0.02f, 65.2f},
        { 0.16f, 69.5f},
        { 0.42f, 82.0f},
        { 0.72f, 108.0f},
        { 1.00f, 134.0f},
    };
    float baseH = evalSpline(p.cont, contSpline, 10);

    // Erosion shaping: negative erosion -> jagged towering alpine ridges, positive -> rolling plains & basins
    static constexpr std::pair<float, float> erosionAmpSpline[] = {
        {-1.00f, 2.05f},
        {-0.45f, 1.45f},
        {-0.05f, 0.80f},
        { 0.35f, 0.30f},
        { 1.00f, 0.12f},
    };
    float eroScale = evalSpline(p.erosion, erosionAmpSpline, 5);

    if (p.cont > -0.14f) {
        // Uplifted alpine peaks & rolling ridge hills
        if (p.pv > -0.05f) {
            float ridgeT = std::max(0.0f, (p.pv + 0.05f) / 1.05f);
            float inlandT = std::clamp((p.cont + 0.14f) * 2.4f, 0.0f, 1.0f);
            baseH += std::pow(ridgeT, 1.45f) * 54.0f * eroScale * inlandT;
        }

        // Sharp windswept crests where erosion is strongly negative
        if (p.erosion < -0.15f && p.pv > 0.05f) {
            float crag = detailNoise_.ridged2D(wxD * 0.0085, wzD * 0.0085, 3);
            float crestT = std::clamp((-0.15f - p.erosion) * 1.4f, 0.0f, 1.0f) * std::clamp(p.pv, 0.0f, 1.0f);
            baseH += crag * 18.0f * crestT;
        }

        // Badlands stepped mesa plateaus
        if (p.temp > 0.34f && p.humid < -0.26f && p.cont > 0.02f && baseH > 72.0f) {
            float mesaCap = std::min(baseH, 114.0f);
            float stepY = 72.0f + std::floor((mesaCap - 72.0f) / 6.5f) * 6.5f;
            baseH = stepY + (mesaCap - stepY) * 0.28f;
        }

        // Winding carved rivers & dramatic gorges when crossing highlands
        if (p.pv < -0.74f) {
            float rRaw = std::clamp((-0.74f - p.pv) / 0.20f, 0.0f, 1.0f);
            float rSmooth = rRaw * rRaw * (3.0f - 2.0f * rRaw);
            p.riverMask = rSmooth;
            float riverFloor = 55.8f + detailNoise_.fbm2D(wxD * 0.014, wzD * 0.014, 2) * 2.1f;
            float gorgeDepth = std::clamp((baseH - 76.0f) * 0.22f, 0.0f, 10.0f);
            float targetFloor = (baseH > 84.0f) ? (riverFloor + gorgeDepth * 0.4f) : riverFloor;
            float blend = std::pow(rSmooth, (baseH > 82.0f) ? 1.35f : 1.15f);
            baseH = baseH * (1.0f - blend) + targetFloor * blend;
        }
    }

    // Swamp marshlands flattened near SEA_LEVEL with shallow pools
    if (p.cont > -0.10f && p.humid > 0.34f && p.erosion > 0.22f && p.temp > -0.15f && p.temp < 0.35f && baseH < 72.5f) {
        float marshDetail = detailNoise_.fbm2D(wxD * 0.032, wzD * 0.032, 2);
        float marshH = 62.3f + marshDetail * 2.1f;
        float mBlend = std::clamp((p.humid - 0.34f) * 4.0f, 0.0f, 0.85f);
        baseH = baseH * (1.0f - mBlend) + marshH * mBlend;
    }

    // Multi-scale surface rolling relief & desert dunes
    float detail = detailNoise_.fbm2D(wxD * 0.0072, wzD * 0.0072, 4);
    float micro = detailNoise_.noise2D(wxD * 0.028, wzD * 0.028);
    if (p.temp > 0.30f && p.humid < -0.08f && p.humid >= -0.30f && baseH > 64.5f && p.riverMask < 0.3f) {
        // Sweeping wind-rippled sand dunes in deserts
        float dune = std::abs(detailNoise_.noise2D(wxD * 0.014 + wzD * 0.006, wzD * 0.018));
        baseH += dune * 5.2f * eroScale + detail * 4.5f;
    } else {
        baseH += detail * (4.0f + 7.5f * eroScale) + micro * 1.35f;
    }

    p.baseHeight = std::clamp(baseH, 10.0f, static_cast<float>(CHUNK_H - 34));
    p.squashFactor = (p.cont < -0.14f) ? 0.24f : std::clamp(0.19f - eroScale * 0.055f, 0.062f, 0.22f);
    p.overhangAmp = (p.cont < -0.14f || p.pv < -0.68f) ? 0.14f : std::clamp(0.20f + eroScale * 0.56f, 0.16f, 1.25f);
    p.jaggedAmp = (p.pv > 0.25f && p.erosion < -0.10f) ? (p.pv - 0.25f) * 1.75f : 0.0f;

    // Rich Mojang 1.18+ Multi-Noise Biome Classification
    if (p.cont < -0.45f) {
        p.biome = (p.temp < -0.35f) ? BiomeID::FrozenOcean : BiomeID::DeepOcean;
    } else if (p.cont < -0.16f) {
        p.biome = (p.temp < -0.35f) ? BiomeID::FrozenOcean : BiomeID::Ocean;
    } else if (p.cont > -0.14f && p.riverMask > 0.45f && p.baseHeight < 68.5f) {
        p.biome = BiomeID::River;
    } else if (p.cont < -0.09f && p.baseHeight <= 66.5f) {
        p.biome = BiomeID::Beach;
    } else if (p.baseHeight > 114.0f || (p.baseHeight > 98.0f && p.pv > 0.35f && p.erosion < 0.0f)) {
        if (p.temp < 0.08f) p.biome = BiomeID::SnowyPeaks;
        else if (p.temp > 0.45f && p.humid < -0.26f) p.biome = BiomeID::Badlands;
        else p.biome = BiomeID::StonyPeaks;
    } else if (p.baseHeight > 88.0f && p.humid > 0.14f && p.temp > -0.15f && p.temp < 0.35f) {
        p.biome = BiomeID::CherryGrove;
    } else if (p.baseHeight > 80.0f && p.erosion > 0.05f && p.temp > -0.20f && p.temp < 0.32f) {
        p.biome = BiomeID::Meadow;
    } else if (p.baseHeight > 84.0f && p.erosion < -0.20f && p.temp >= -0.24f && p.temp <= 0.32f) {
        p.biome = BiomeID::WindsweptHills;
    } else if (p.temp > 0.30f) {
        if (p.humid < -0.30f && p.cont > 0.02f) p.biome = BiomeID::Badlands;
        else if (p.humid < -0.06f) p.biome = BiomeID::Desert;
        else if (p.humid < 0.24f) p.biome = BiomeID::Savanna;
        else p.biome = BiomeID::Jungle;
    } else if (p.temp < -0.24f) {
        p.biome = (p.baseHeight > 96.0f) ? BiomeID::SnowyPeaks : BiomeID::Taiga;
    } else {
        if (p.humid > 0.34f && p.erosion > 0.22f && p.baseHeight < 69.5f) p.biome = BiomeID::Swamp;
        else if (p.humid > 0.24f && p.weird > 0.08f) p.biome = BiomeID::CherryGrove;
        else if (p.humid > 0.16f && p.erosion < 0.10f) p.biome = BiomeID::DarkForest;
        else if (p.humid > 0.14f) p.biome = BiomeID::Forest;
        else if (p.humid > -0.05f) p.biome = (p.temp < 0.06f) ? BiomeID::BirchForest : BiomeID::Forest;
        else if (p.weird > 0.28f) p.biome = BiomeID::SunflowerPlains;
        else p.biome = BiomeID::Plains;
    }

    return p;
}

BiomeID WorldGen::sampleNetherBiome(int wx, int wz) const {
    float t = static_cast<float>(tempNoise_.fbm2D(wx * 0.0042 + 12.3, wz * 0.0042 - 9.1, 3));
    float h = static_cast<float>(humidNoise_.fbm2D(wx * 0.0042 - 31.7, wz * 0.0042 + 17.5, 3));
    float w = static_cast<float>(weirdnessNoise_.fbm2D(wx * 0.0045 + 5.1, wz * 0.0045 + 8.9, 3));
    if (w > 0.22f) return BiomeID::BasaltDeltas;
    if (t < -0.18f && h < 0.05f) return BiomeID::SoulSandValley;
    if (h > 0.14f) return BiomeID::WarpedForest;
    if (t > 0.14f) return BiomeID::CrimsonForest;
    return BiomeID::NetherWastes;
}

BiomeID WorldGen::sampleBiome(int wx, int wz) const {
    return sampleBiome(wx, wz, dimension_);
}

BiomeID WorldGen::sampleBiome(int wx, int wz, DimensionID dim) const {
    if (dim == DimensionID::Nether) return sampleNetherBiome(wx, wz);
    if (dim == DimensionID::End) return BiomeID::TheEnd;
    if (worldType_ == WorldType::Flat || worldType_ == WorldType::Debug) return BiomeID::Plains;
    return sampleColumn(wx, wz).biome;
}

int WorldGen::sampleSurfaceHeight(int wx, int wz, BiomeID* outBiome) const {
    if (dimension_ == DimensionID::Nether) {
        if (outBiome) *outBiome = sampleNetherBiome(wx, wz);
        return 64;
    }
    if (dimension_ == DimensionID::End) {
        if (outBiome) *outBiome = BiomeID::TheEnd;
        return 62;
    }
    if (worldType_ == WorldType::Flat) {
        if (outBiome) *outBiome = BiomeID::Plains;
        return 3;
    }
    if (worldType_ == WorldType::Debug) {
        if (outBiome) *outBiome = BiomeID::Plains;
        return 70;
    }
    if (worldType_ == WorldType::Old) {
        ColumnParams p = sampleColumn(wx, wz);
        if (outBiome) *outBiome = p.biome;
        float h = 63.0f + detailNoise_.fbm2D(wx * 0.010, wz * 0.010, 4) * 14.0f +
                  continentalNoise_.fbm2D(wx * 0.004, wz * 0.004, 3) * 12.0f;
        return std::clamp(static_cast<int>(std::round(h)), 42, 118);
    }
    ColumnParams p = sampleColumn(wx, wz);
    if (outBiome) *outBiome = p.biome;
    return static_cast<int>(std::round(p.baseHeight));
}

void WorldGen::stampBlockInChunk(Chunk& chunk, int wx, int wy, int wz, BlockID bid, uint8_t meta, bool replaceOnlyAir) const {
    if (wy < 1 || wy >= CHUNK_H) return;
    int lx = wx - chunk.coord().x * CHUNK_W;
    int lz = wz - chunk.coord().z * CHUNK_D;
    if (lx < 0 || lx >= CHUNK_W || lz < 0 || lz >= CHUNK_D) return;
    if (replaceOnlyAir) {
        BlockID cur = chunk.getBlock(lx, wy, lz);
        if (cur != Blocks::Air && cur != Blocks::ShortGrass && cur != Blocks::Fern && cur != Blocks::SnowLayer) return;
    }
    chunk.setBlock(lx, wy, lz, bid, meta);
}

void WorldGen::fillBoxInChunk(Chunk& chunk, int x0, int y0, int z0, int x1, int y1, int z1,
                              BlockID bid, uint8_t meta, bool replaceOnlyAir) const {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    if (z0 > z1) std::swap(z0, z1);
    const int minX = std::max(x0, chunk.coord().x * CHUNK_W);
    const int maxX = std::min(x1, chunk.coord().x * CHUNK_W + CHUNK_W - 1);
    const int minZ = std::max(z0, chunk.coord().z * CHUNK_D);
    const int maxZ = std::min(z1, chunk.coord().z * CHUNK_D + CHUNK_D - 1);
    const int minY = std::max(1, y0);
    const int maxY = std::min(CHUNK_H - 1, y1);
    if (minX > maxX || minZ > maxZ || minY > maxY) return;
    const int baseX = chunk.coord().x * CHUNK_W;
    const int baseZ = chunk.coord().z * CHUNK_D;
    for (int wz = minZ; wz <= maxZ; ++wz) {
        int lz = wz - baseZ;
        for (int wx = minX; wx <= maxX; ++wx) {
            int lx = wx - baseX;
            for (int wy = minY; wy <= maxY; ++wy) {
                if (replaceOnlyAir) {
                    BlockID cur = chunk.getBlock(lx, wy, lz);
                    if (cur != Blocks::Air && cur != Blocks::ShortGrass && cur != Blocks::Fern && cur != Blocks::SnowLayer) {
                        continue;
                    }
                }
                chunk.setBlock(lx, wy, lz, bid, meta);
            }
        }
    }
}

void WorldGen::placeTreeIfInside(Chunk& chunk, int rootWX, int rootY, int rootWZ, BiomeID biome, uint32_t treeRng,
                                 const ExtraGenBlocks* extra) const {
    if (biome == BiomeID::Ocean || biome == BiomeID::DeepOcean || biome == BiomeID::FrozenOcean ||
        biome == BiomeID::Beach || biome == BiomeID::River || biome == BiomeID::SnowyPeaks ||
        biome == BiomeID::StonyPeaks) {
        return;
    }

    auto stampLeavesBall = [&](int cx, int cy, int cz, int yMin, int yMax, int baseRad, BlockID leafBid, bool taperTop, bool raggedCorners) {
        for (int dy = yMin; dy <= yMax; ++dy) {
            int rad = (taperTop && (dy == yMax || dy == yMin)) ? std::max(1, baseRad - 1) : baseRad;
            for (int dz = -rad; dz <= rad; ++dz) {
                for (int dx = -rad; dx <= rad; ++dx) {
                    if (dx * dx + dz * dz <= rad * rad + 1) {
                        if (raggedCorners && std::abs(dx) == rad && std::abs(dz) == rad && ((dx + dz + dy + static_cast<int>(treeRng)) & 1)) continue;
                        stampBlockInChunk(chunk, cx + dx, cy + dy, cz + dz, leafBid, 0, true);
                    }
                }
            }
        }
    };

    if (biome == BiomeID::Desert || biome == BiomeID::Badlands) {
        int h = (biome == BiomeID::Badlands ? 1 : 2) + static_cast<int>(treeRng % 3);
        for (int dy = 0; dy < h; ++dy) {
            stampBlockInChunk(chunk, rootWX, rootY + dy, rootWZ, Blocks::Cactus, 0, true);
        }
        if (extra && extra->cactusFlower != Blocks::Air && (treeRng % 5 == 0)) {
            stampBlockInChunk(chunk, rootWX, rootY + h, rootWZ, extra->cactusFlower, 0, true);
        }
        return;
    }

    if (biome == BiomeID::CherryGrove) {
        int trunkH = 5 + static_cast<int>(treeRng % 3);
        for (int dy = 0; dy < trunkH; ++dy) {
            stampBlockInChunk(chunk, rootWX, rootY + dy, rootWZ, Blocks::CherryLog, 0, false);
        }
        int dirX = (treeRng & 1) ? 1 : -1;
        int dirZ = (treeRng & 2) ? 1 : -1;
        for (int b = 1; b <= 3; ++b) {
            stampBlockInChunk(chunk, rootWX + dirX * b, rootY + trunkH - 1 + b / 2, rootWZ, Blocks::CherryLog, 1, false);
            stampBlockInChunk(chunk, rootWX - dirX * std::min(b, 2), rootY + trunkH - 1 + b / 2, rootWZ + dirZ, Blocks::CherryLog, 2, false);
        }
        stampLeavesBall(rootWX + dirX, rootY + trunkH, rootWZ, -1, 3, 3, Blocks::CherryLeaves, true, true);
        stampLeavesBall(rootWX - dirX, rootY + trunkH, rootWZ + dirZ, -1, 2, 2, Blocks::CherryLeaves, true, true);
        return;
    }

    if (biome == BiomeID::DarkForest) {
        // Giant red & brown mushrooms scattered inside Dark Forest
        if (extra && (treeRng % 6 == 0) && extra->mushroomStem != Blocks::Air &&
            extra->redMushroomBlock != Blocks::Air && extra->brownMushroomBlock != Blocks::Air) {
            bool redShroom = ((treeRng >> 3) & 1) == 0;
            int stemH = 5 + static_cast<int>((treeRng >> 4) % 3);
            for (int dy = 0; dy < stemH; ++dy) {
                stampBlockInChunk(chunk, rootWX, rootY + dy, rootWZ, extra->mushroomStem, 0, false);
            }
            if (redShroom) {
                for (int dy = stemH - 2; dy <= stemH; ++dy) {
                    int r = (dy == stemH) ? 1 : 2;
                    for (int dz = -r; dz <= r; ++dz) {
                        for (int dx = -r; dx <= r; ++dx) {
                            if (dy < stemH && std::abs(dx) < r && std::abs(dz) < r) continue;
                            if (std::abs(dx) == 2 && std::abs(dz) == 2) continue;
                            stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, extra->redMushroomBlock, 0, true);
                        }
                    }
                }
            } else {
                for (int dz = -3; dz <= 3; ++dz) {
                    for (int dx = -3; dx <= 3; ++dx) {
                        if (std::abs(dx) == 3 && std::abs(dz) == 3) continue;
                        stampBlockInChunk(chunk, rootWX + dx, rootY + stemH, rootWZ + dz, extra->brownMushroomBlock, 0, true);
                    }
                }
            }
            return;
        }

        // Authentic 2x2 Dark Oak heavy canopy trees
        BlockID dLeaf = (extra && extra->darkOakLeaves != Blocks::Air) ? extra->darkOakLeaves : Blocks::OakLeaves;
        int trunkH = 6 + static_cast<int>(treeRng % 3);
        for (int dy = 0; dy < trunkH; ++dy) {
            for (int dz = 0; dz <= 1; ++dz) {
                for (int dx = 0; dx <= 1; ++dx) {
                    stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, Blocks::DarkOakLog, 0, false);
                }
            }
        }
        for (int dy = trunkH - 2; dy <= trunkH + 2; ++dy) {
            int rad = (dy == trunkH + 2) ? 2 : 3;
            for (int dz = -rad; dz <= rad + 1; ++dz) {
                for (int dx = -rad; dx <= rad + 1; ++dx) {
                    if (dy < trunkH && dx >= 0 && dx <= 1 && dz >= 0 && dz <= 1) continue;
                    int px = std::clamp(dx, 0, 1), pz = std::clamp(dz, 0, 1);
                    int d2 = (dx - px) * (dx - px) + (dz - pz) * (dz - pz);
                    if (d2 <= rad * rad + 1) {
                        stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, dLeaf, 0, true);
                    }
                }
            }
        }
        return;
    }

    if (biome == BiomeID::Savanna) {
        int trunkH = 4 + static_cast<int>(treeRng % 2);
        int dxOff = (treeRng & 1) ? 1 : -1;
        int dzOff = (treeRng & 2) ? 1 : 0;
        for (int dy = 0; dy < trunkH; ++dy) {
            int sx = (dy >= 2) ? dxOff * (dy - 1) : 0;
            int sz = (dy >= 3) ? dzOff : 0;
            stampBlockInChunk(chunk, rootWX + sx, rootY + dy, rootWZ + sz, Blocks::AcaciaLog, 0, false);
        }
        int cx = rootWX + dxOff * (trunkH - 2);
        int cz = rootWZ + dzOff;
        int cy = rootY + trunkH;
        for (int dz = -3; dz <= 3; ++dz) {
            for (int dx = -3; dx <= 3; ++dx) {
                if (dx * dx + dz * dz <= 10) stampBlockInChunk(chunk, cx + dx, cy, cz + dz, Blocks::AcaciaLeaves, 0, true);
                if (dx * dx + dz * dz <= 4) stampBlockInChunk(chunk, cx + dx, cy + 1, cz + dz, Blocks::AcaciaLeaves, 0, true);
            }
        }
        return;
    }

    if (biome == BiomeID::Jungle) {
        bool megaJungle = (treeRng % 5 == 0);
        if (megaJungle) {
            int trunkH = 14 + static_cast<int>((treeRng >> 3) % 7);
            for (int dy = 0; dy < trunkH; ++dy) {
                for (int dz = 0; dz <= 1; ++dz) {
                    for (int dx = 0; dx <= 1; ++dx) {
                        stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, Blocks::JungleLog, 0, false);
                    }
                }
            }
            for (int dy = trunkH - 3; dy <= trunkH + 2; ++dy) {
                int rad = (dy >= trunkH + 1) ? 3 : 4;
                for (int dz = -rad; dz <= rad + 1; ++dz) {
                    for (int dx = -rad; dx <= rad + 1; ++dx) {
                        if (dy < trunkH && dx >= 0 && dx <= 1 && dz >= 0 && dz <= 1) continue;
                        int px = std::clamp(dx, 0, 1), pz = std::clamp(dz, 0, 1);
                        int d2 = (dx - px) * (dx - px) + (dz - pz) * (dz - pz);
                        if (d2 <= rad * rad + 1) {
                            stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, Blocks::JungleLeaves, 0, true);
                        }
                    }
                }
            }
            // Jungle trunk vines
            for (int dy = 2; dy < trunkH - 2; ++dy) {
                if (((dy + treeRng) & 3) == 0) {
                    stampBlockInChunk(chunk, rootWX - 1, rootY + dy, rootWZ, Blocks::Vine, 0, true);
                }
                if (((dy + treeRng) % 5) == 0) {
                    stampBlockInChunk(chunk, rootWX + 2, rootY + dy, rootWZ + 1, Blocks::Vine, 0, true);
                }
            }
            return;
        }
        if ((treeRng % 4) == 1) {
            // Iconic low jungle ground bush
            stampBlockInChunk(chunk, rootWX, rootY, rootWZ, Blocks::JungleLog, 0, false);
            stampLeavesBall(rootWX, rootY, rootWZ, 0, 1, 2, Blocks::JungleLeaves, true, true);
            return;
        }
        int trunkH = 7 + static_cast<int>(treeRng % 5);
        for (int dy = 0; dy < trunkH; ++dy) {
            stampBlockInChunk(chunk, rootWX, rootY + dy, rootWZ, Blocks::JungleLog, 0, false);
        }
        stampLeavesBall(rootWX, rootY + trunkH, rootWZ, -3, 1, 3, Blocks::JungleLeaves, true, false);
        return;
    }

    if (biome == BiomeID::Taiga) {
        bool megaSpruce = (treeRng % 8 == 0);
        if (megaSpruce) {
            int trunkH = 14 + static_cast<int>((treeRng >> 3) % 6);
            for (int dy = 0; dy < trunkH; ++dy) {
                for (int dz = 0; dz <= 1; ++dz) {
                    for (int dx = 0; dx <= 1; ++dx) {
                        stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, Blocks::SpruceLog, 0, false);
                    }
                }
            }
            for (int dy = trunkH - 5; dy <= trunkH + 2; ++dy) {
                int rad = std::max(1, 4 - (dy - (trunkH - 5)) / 2);
                for (int dz = -rad; dz <= rad + 1; ++dz) {
                    for (int dx = -rad; dx <= rad + 1; ++dx) {
                        if (dy < trunkH && dx >= 0 && dx <= 1 && dz >= 0 && dz <= 1) continue;
                        if (std::abs(dx) + std::abs(dz) <= rad + 2) {
                            stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, Blocks::SpruceLeaves, 0, true);
                        }
                    }
                }
            }
            return;
        }
        int trunkH = 6 + static_cast<int>(treeRng % 4);
        for (int dy = 0; dy < trunkH; ++dy) {
            stampBlockInChunk(chunk, rootWX, rootY + dy, rootWZ, Blocks::SpruceLog, 0, false);
        }
        for (int dy = 2; dy <= trunkH + 1; ++dy) {
            int rad = std::max(0, 3 - (dy - 2) / 2);
            if (dy == trunkH + 1) rad = 0;
            for (int dz = -rad; dz <= rad; ++dz) {
                for (int dx = -rad; dx <= rad; ++dx) {
                    if (std::abs(dx) + std::abs(dz) <= rad + 1) {
                        if (dx == 0 && dz == 0 && dy < trunkH) continue;
                        stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, Blocks::SpruceLeaves, 0, true);
                    }
                }
            }
        }
        return;
    }

    if (biome == BiomeID::Swamp) {
        int trunkH = 5 + static_cast<int>(treeRng % 2);
        for (int dy = 0; dy < trunkH; ++dy) {
            stampBlockInChunk(chunk, rootWX, rootY + dy, rootWZ, Blocks::OakLog, 0, false);
        }
        for (int dy = trunkH - 2; dy <= trunkH + 1; ++dy) {
            int rad = (dy == trunkH + 1) ? 2 : 3;
            for (int dz = -rad; dz <= rad; ++dz) {
                for (int dx = -rad; dx <= rad; ++dx) {
                    if (dx == 0 && dz == 0 && dy < trunkH) continue;
                    if (dx * dx + dz * dz <= rad * rad + 1) {
                        stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, Blocks::OakLeaves, 0, true);
                        // Hanging swamp vines along outer rim
                        if (dy == trunkH - 2 && (std::abs(dx) >= rad - 1 || std::abs(dz) >= rad - 1) && ((dx + dz + treeRng) & 3) == 0) {
                            for (int vy = 1; vy <= 2; ++vy) {
                                stampBlockInChunk(chunk, rootWX + dx, rootY + dy - vy, rootWZ + dz, Blocks::Vine, 0, true);
                            }
                        }
                    }
                }
            }
        }
        return;
    }

    bool fancyOak = (biome == BiomeID::Forest || biome == BiomeID::Plains || biome == BiomeID::WindsweptHills) && (treeRng % 7 == 0);
    if (fancyOak) {
        int trunkH = 6 + static_cast<int>(treeRng % 3);
        for (int dy = 0; dy < trunkH; ++dy) {
            stampBlockInChunk(chunk, rootWX, rootY + dy, rootWZ, Blocks::OakLog, 0, false);
        }
        stampBlockInChunk(chunk, rootWX + 1, rootY + trunkH - 2, rootWZ, Blocks::OakLog, 1, false);
        stampBlockInChunk(chunk, rootWX - 1, rootY + trunkH - 1, rootWZ + 1, Blocks::OakLog, 2, false);
        stampLeavesBall(rootWX, rootY + trunkH, rootWZ, -2, 2, 3, Blocks::OakLeaves, true, false);
        return;
    }

    bool spruceInHills = (biome == BiomeID::WindsweptHills) && (treeRng % 2 == 0);
    bool birch = !spruceInHills && ((biome == BiomeID::BirchForest) || (biome == BiomeID::Forest && (treeRng % 4 == 0)));
    BlockID logId = spruceInHills ? Blocks::SpruceLog : (birch ? Blocks::BirchLog : Blocks::OakLog);
    BlockID leafId = spruceInHills ? Blocks::SpruceLeaves : (birch ? Blocks::BirchLeaves : Blocks::OakLeaves);
    int trunkH = (birch ? 5 : 4) + static_cast<int>(treeRng % 3);

    for (int dy = 0; dy < trunkH; ++dy) {
        stampBlockInChunk(chunk, rootWX, rootY + dy, rootWZ, logId, 0, false);
    }
    if (spruceInHills) {
        for (int dy = 2; dy <= trunkH + 1; ++dy) {
            int rad = std::max(0, 2 - (dy - 2) / 2);
            for (int dz = -rad; dz <= rad; ++dz) {
                for (int dx = -rad; dx <= rad; ++dx) {
                    if (dx == 0 && dz == 0 && dy < trunkH) continue;
                    if (std::abs(dx) + std::abs(dz) <= rad + 1) {
                        stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, leafId, 0, true);
                    }
                }
            }
        }
    } else {
        for (int dy = trunkH - 2; dy <= trunkH + 1; ++dy) {
            int rad = (dy >= trunkH) ? 1 : 2;
            for (int dz = -rad; dz <= rad; ++dz) {
                for (int dx = -rad; dx <= rad; ++dx) {
                    if (dx == 0 && dz == 0 && dy < trunkH) continue;
                    if (std::abs(dx) == rad && std::abs(dz) == rad && (dy == trunkH + 1 || ((treeRng + dx + dz) & 1))) continue;
                    stampBlockInChunk(chunk, rootWX + dx, rootY + dy, rootWZ + dz, leafId, 0, true);
                }
            }
        }
    }
}

void WorldGen::generateChunk(Chunk& chunk, const BlockRegistry& reg) const {
    generateChunk(chunk, reg, dimension_);
}

void WorldGen::generateChunk(Chunk& chunk, const BlockRegistry& reg, DimensionID dim) const {
    if (dim == DimensionID::Nether) {
        generateNetherChunk(chunk, reg);
        return;
    }
    if (dim == DimensionID::End) {
        generateEndChunk(chunk, reg);
        return;
    }
    if (worldType_ == WorldType::Flat) {
        generateFlatChunk(chunk, reg);
        return;
    }
    if (worldType_ == WorldType::Debug) {
        generateDebugChunk(chunk, reg);
        return;
    }
    if (worldType_ == WorldType::Old) {
        generateOldChunk(chunk, reg);
        return;
    }
    const int baseX = chunk.coord().x * CHUNK_W;
    const int baseZ = chunk.coord().z * CHUNK_D;
    const ExtraGenBlocks eb = resolveExtraGenBlocks(reg);

    auto isOceanB = [](BiomeID b) {
        return b == BiomeID::Ocean || b == BiomeID::DeepOcean || b == BiomeID::FrozenOcean;
    };
    auto fallbackId = [](BlockID primary, BlockID backup) {
        return (primary != Blocks::Air) ? primary : backup;
    };

    ColumnParams cols[CHUNK_W * CHUNK_D]{};
    float maxH = 64.0f;
    for (int z = 0; z < CHUNK_D; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            ColumnParams cp = sampleColumn(baseX + x, baseZ + z);
            cols[z * CHUNK_W + x] = cp;
            chunk.setBiome(x, z, cp.biome);
            maxH = std::max(maxH, cp.baseHeight + 28.0f);
        }
    }

    int topScanY = std::clamp(static_cast<int>(std::ceil(maxH)), SEA_LEVEL + 4, CHUNK_H - 2);
    int gridYCount = (topScanY / 4) + 2;

    // 4x4x4 trilinear 3D noise lattice for rocky overhangs & coastal arches
    std::vector<float> n3dGrid(static_cast<size_t>(5 * 5 * gridYCount), 0.0f);
    for (int gy = 0; gy < gridYCount; ++gy) {
        int wy = gy * 4;
        for (int gz = 0; gz < 5; ++gz) {
            int wz = baseZ + gz * 4;
            for (int gx = 0; gx < 5; ++gx) {
                int wx = baseX + gx * 4;
                float val = terrain3DNoise_.fbm3D(wx * 0.022, wy * 0.030, wz * 0.022, 3) * 2.25f;
                n3dGrid[static_cast<size_t>((gy * 5 + gz) * 5 + gx)] = val;
            }
        }
    }

    auto sample3DTrilinear = [&](int lx, int y, int lz) -> float {
        int gx = lx >> 2, gz = lz >> 2, gy = y >> 2;
        float tx = (lx & 3) * 0.25f;
        float ty = (y & 3) * 0.25f;
        float tz = (lz & 3) * 0.25f;

        auto at = [&](int ix, int iy, int iz) -> float {
            return n3dGrid[static_cast<size_t>((iy * 5 + iz) * 5 + ix)];
        };
        float c000 = at(gx, gy, gz),     c100 = at(gx + 1, gy, gz);
        float c010 = at(gx, gy + 1, gz), c110 = at(gx + 1, gy + 1, gz);
        float c001 = at(gx, gy, gz + 1), c101 = at(gx + 1, gy, gz + 1);
        float c011 = at(gx, gy + 1, gz + 1), c111 = at(gx + 1, gy + 1, gz + 1);

        float x00 = c000 + (c100 - c000) * tx;
        float x10 = c010 + (c110 - c010) * tx;
        float x01 = c001 + (c101 - c001) * tx;
        float x11 = c011 + (c111 - c011) * tx;
        float y0 = x00 + (x10 - x00) * ty;
        float y1 = x01 + (x11 - x01) * ty;
        return y0 + (y1 - y0) * tz;
    };

    // Per-column cliff slopes, organic surface jitter, flat aquifer water tables & canyon ravines
    float slope[CHUNK_W * CHUNK_D]{};
    float surfNoise[CHUNK_W * CHUNK_D]{};
    int aquiferY[CHUNK_W * CHUNK_D]{};
    bool ravineCol[CHUNK_W * CHUNK_D]{};
    int ravineFloorCol[CHUNK_W * CHUNK_D]{};

    for (int z = 0; z < CHUNK_D; ++z) {
        int wz = baseZ + z;
        for (int x = 0; x < CHUNK_W; ++x) {
            int wx = baseX + x;
            int idx = z * CHUNK_W + x;
            float hC = cols[idx].baseHeight;
            float hR = (x + 1 < CHUNK_W) ? cols[z * CHUNK_W + (x + 1)].baseHeight : sampleColumn(wx + 1, wz).baseHeight;
            float hF = (z + 1 < CHUNK_D) ? cols[(z + 1) * CHUNK_W + x].baseHeight : sampleColumn(wx, wz + 1).baseHeight;
            slope[idx] = std::max(std::abs(hR - hC), std::abs(hF - hC));
            surfNoise[idx] = detailNoise_.noise2D(wx * 0.075, wz * 0.075);

            // Flat quantized underground aquifer levels (never random floating blobs!)
            float aqMask = aquiferNoise_.noise2D(wx * 0.0085 + 7.1, wz * 0.0085 - 4.3);
            aquiferY[idx] = (aqMask > 0.22f)
                ? std::clamp(18 + static_cast<int>(std::floor((aqMask - 0.22f) * 44.0f) / 3.0f) * 3, 18, 48)
                : -1;

            // Occasional dramatic S-curved canyon ravines
            bool rav = false;
            int rFloor = 999;
            if (!isOceanB(cols[idx].biome) && cols[idx].cont > -0.10f) {
                float rMask = continentalNoise_.noise2D(wx * 0.0017 - 41.0, wz * 0.0017 + 63.0);
                if (rMask > 0.20f) {
                    float warp = detailNoise_.noise2D(wx * 0.015, wz * 0.015) * 0.35f;
                    float rf = std::abs(aquiferNoise_.fbm2D(wx * 0.0062 + warp + 112.0, wz * 0.0062 - 88.0, 2));
                    if (rf < 0.016f) {
                        rav = true;
                        float normW = rf / 0.016f;
                        rFloor = 15 + static_cast<int>(normW * normW * 26.0f);
                    }
                }
            }
            ravineCol[idx] = rav;
            ravineFloorCol[idx] = rFloor;
        }
    }

    int topSolidY[CHUNK_W * CHUNK_D]{};
    bool topIsSubmerged[CHUNK_W * CHUNK_D]{};
    const BlockID badlandsBands[7] = {
        Blocks::Terracotta,
        Blocks::OrangeTerracotta,
        fallbackId(eb.yellowTerracotta, Blocks::OrangeTerracotta),
        fallbackId(eb.redTerracotta, Blocks::OrangeTerracotta),
        fallbackId(eb.brownTerracotta, Blocks::Terracotta),
        fallbackId(eb.whiteTerracotta, Blocks::Terracotta),
        fallbackId(eb.lightGrayTerracotta, Blocks::Terracotta)
    };

    // Pass 1: 3D terrain + spaghetti/cheese/noodle/ravine caves + aquifers + subterranean ores/surface
    for (int z = 0; z < CHUNK_D; ++z) {
        int wz = baseZ + z;
        for (int x = 0; x < CHUNK_W; ++x) {
            int wx = baseX + x;
            int idx = z * CHUNK_W + x;
            const ColumnParams& cp = cols[idx];
            const float colSlope = slope[idx];
            const float sNoise = surfNoise[idx];
            const int aqY = aquiferY[idx];
            const bool hasRav = ravineCol[idx];
            const int rFloor = ravineFloorCol[idx];
            const bool oceanCol = isOceanB(cp.biome);
            const float jag = (cp.jaggedAmp > 0.0f) ? std::max(0.0f, jaggedNoise_.noise2D(wx * 0.08, wz * 0.08)) * 12.0f * cp.jaggedAmp : 0.0f;

            bool passedSolidOrCave = false;
            bool beneathCaveOrOverhang = false;
            int depthBelowAir = 0;
            int highestSolid = 0;
            bool highestSubmerged = false;

            for (int y = topScanY; y >= 0; --y) {
                if (y == 0 || (y <= 4 && (hash3D(wx, y, wz, seed_) % static_cast<uint32_t>(y + 1) == 0))) {
                    chunk.setBlock(x, y, z, Blocks::Bedrock);
                    if (highestSolid == 0) highestSolid = y;
                    continue;
                }

                float n3 = sample3DTrilinear(x, y, z);
                float density = (cp.baseHeight + jag - static_cast<float>(y)) * cp.squashFactor + n3 * cp.overhangAmp;

                if (density <= 0.0f) {
                    if (passedSolidOrCave) beneathCaveOrOverhang = true;
                    depthBelowAir = 0;
                    if (y <= SEA_LEVEL) {
                        bool freeze = (y == SEA_LEVEL) && (cp.biome == BiomeID::FrozenOcean || cp.biome == BiomeID::SnowyPeaks ||
                                                            (cp.biome == BiomeID::Taiga && (cp.temp + sNoise * 0.12f) < -0.50f));
                        chunk.setBlock(x, y, z, freeze ? Blocks::Ice : Blocks::Water);
                    }
                    continue;
                }

                // Cave carving: Ravines + Cheese caverns + Round-tube Spaghetti + Noodle tunnels
                bool isCave = false;
                if (y > 4) {
                    bool nearOceanFloor = (oceanCol && y > static_cast<int>(cp.baseHeight) - 5);
                    if (!nearOceanFloor) {
                        if (hasRav && y >= rFloor) {
                            isCave = true;
                        } else {
                            float spA = caveSpaghettiA_.fbm3D(wx * 0.025, y * 0.036, wz * 0.025, 2);
                            float spB = caveSpaghettiB_.fbm3D(wx * 0.025 + 37.1, y * 0.036 - 14.3, wz * 0.025 + 11.7, 2);
                            if ((spA * spA + spB * spB) < 0.0042f) {
                                isCave = true;
                            } else if (y < 82) {
                                float nA = caveSpaghettiA_.noise3D(wx * 0.056 + 17.0, y * 0.068, wz * 0.056 - 9.0);
                                float nB = caveSpaghettiB_.noise3D(wx * 0.056 - 23.0, y * 0.068 + 13.0, wz * 0.056 + 31.0);
                                if ((nA * nA + nB * nB) < 0.0020f) {
                                    isCave = true;
                                } else if (y < static_cast<int>(cp.baseHeight) - 7) {
                                    float cheese = caveCheeseNoise_.fbm3D(wx * 0.017 - 12.0, y * 0.025, wz * 0.017 + 19.0, 2);
                                    if ((cheese - std::abs(spA) * 0.25f) > 0.34f) {
                                        isCave = true;
                                    }
                                }
                            }
                        }
                    }
                }

                if (isCave) {
                    passedSolidOrCave = true;
                    beneathCaveOrOverhang = true;
                    depthBelowAir = 0;
                    if (y <= 9) {
                        chunk.setBlock(x, y, z, Blocks::Lava);
                    } else if (aqY > 10 && y <= aqY) {
                        chunk.setBlock(x, y, z, Blocks::Water);
                    }
                    continue;
                }

                passedSolidOrCave = true;
                if (highestSolid == 0) {
                    highestSolid = y;
                    BlockID abv = (y + 1 < CHUNK_H) ? chunk.getBlock(x, y + 1, z) : Blocks::Air;
                    highestSubmerged = (abv == Blocks::Water || abv == Blocks::Ice || abv == Blocks::Lava);
                }

                uint32_t h = hash3D(wx, y, wz, seed_ ^ 0xCAFEULL);
                bool steepCliff = (colSlope > 1.70f);
                bool isDeep = (y <= 18) || (y <= 24 && (h % static_cast<uint32_t>(std::max(1, y - 17)) == 0));
                BlockID rockBase = isDeep ? Blocks::Deepslate : Blocks::Stone;
                BlockID bid = rockBase;

                if (!beneathCaveOrOverhang && !steepCliff && depthBelowAir == 0) {
                    BlockID blockAbove = (y + 1 < CHUNK_H) ? chunk.getBlock(x, y + 1, z) : Blocks::Air;
                    bool submerged = (blockAbove == Blocks::Water || blockAbove == Blocks::Ice || blockAbove == Blocks::Lava);
                    if (submerged) {
                        if (cp.biome == BiomeID::Swamp) {
                            bid = (eb.mud != Blocks::Air && (h % 3 == 0)) ? eb.mud : ((h % 5 == 0) ? Blocks::Clay : Blocks::Dirt);
                        } else if (cp.biome == BiomeID::River) {
                            bid = (h % 5 == 0) ? Blocks::Clay : ((h % 3 == 0) ? Blocks::Gravel : Blocks::Sand);
                        } else if (cp.biome == BiomeID::DeepOcean) {
                            bid = (h % 3 != 0) ? Blocks::Gravel : Blocks::Sand;
                        } else {
                            bid = (h % 5 == 0) ? Blocks::Gravel : ((h % 4 == 0 && y >= SEA_LEVEL - 2) ? Blocks::Dirt : Blocks::Sand);
                        }
                    } else if (cp.biome == BiomeID::Desert || cp.biome == BiomeID::Beach) {
                        bid = Blocks::Sand;
                    } else if (cp.biome == BiomeID::Badlands) {
                        if (y < 76 + static_cast<int>(sNoise * 3.0f)) {
                            bid = Blocks::RedSand;
                        } else {
                            int bIdx = ((y + static_cast<int>(std::round(sNoise * 2.0f))) % 11 + 11) % 11;
                            bid = badlandsBands[bIdx % 7];
                        }
                    } else if (cp.biome == BiomeID::SnowyPeaks) {
                        float snowThresh = 114.0f + sNoise * 4.0f;
                        bid = (y > snowThresh) ? Blocks::SnowBlock : ((y > 100) ? Blocks::Stone : Blocks::GrassBlock);
                    } else if (cp.biome == BiomeID::StonyPeaks) {
                        if (eb.calcite != Blocks::Air && y >= 112 && ((y + static_cast<int>(sNoise * 4.0f)) % 14 <= 2)) {
                            bid = eb.calcite;
                        } else {
                            bid = (h % 5 == 0) ? Blocks::Gravel : Blocks::Stone;
                        }
                    } else if (cp.biome == BiomeID::WindsweptHills && (y > 96 + sNoise * 5.0f || colSlope > 1.20f)) {
                        bid = (h % 4 == 0) ? Blocks::Gravel : ((h % 3 == 0) ? Blocks::CoarseDirt : Blocks::Stone);
                    } else if (cp.biome == BiomeID::Taiga && (sNoise > 0.24f || h % 6 == 0)) {
                        bid = Blocks::Podzol;
                    } else if (cp.biome == BiomeID::Swamp && y <= SEA_LEVEL + 1 && eb.mud != Blocks::Air && (h % 4 == 0)) {
                        bid = eb.mud;
                    } else if (cp.biome == BiomeID::River && y <= SEA_LEVEL + 1) {
                        bid = (h % 4 == 0) ? Blocks::Clay : Blocks::Sand;
                    } else if (y > 142) {
                        bid = Blocks::SnowBlock;
                    } else {
                        bid = Blocks::GrassBlock;
                    }
                } else if (!beneathCaveOrOverhang && !steepCliff && depthBelowAir <= 6) {
                    if (cp.biome == BiomeID::Desert || cp.biome == BiomeID::Beach) {
                        bid = (depthBelowAir >= 4) ? Blocks::Sandstone : Blocks::Sand;
                    } else if (cp.biome == BiomeID::Badlands) {
                        int bIdx = ((y + static_cast<int>(std::round(sNoise * 2.0f))) % 11 + 11) % 11;
                        bid = (depthBelowAir <= 2 && y < 76 + static_cast<int>(sNoise * 3.0f)) ? Blocks::RedSand : badlandsBands[bIdx % 7];
                    } else if (y < SEA_LEVEL && isOceanB(cp.biome)) {
                        bid = (depthBelowAir <= 3) ? Blocks::Sand : rockBase;
                    } else if (depthBelowAir <= 3) {
                        if ((cp.biome == BiomeID::SnowyPeaks && y > 100) || cp.biome == BiomeID::StonyPeaks) {
                            bid = Blocks::Stone;
                        } else {
                            bid = Blocks::Dirt;
                        }
                    } else {
                        bid = rockBase;
                    }
                } else if (cp.biome == BiomeID::Badlands && y >= 64) {
                    int bIdx = ((y + static_cast<int>(std::round(sNoise * 2.0f))) % 11 + 11) % 11;
                    bid = badlandsBands[bIdx % 7];
                } else {
                    // Independent per-ore / per-stone-pocket 3D fields (Granite/Andesite/Diorite/Tuff decoupled from Ores!)
                    float stoneV = caveSpaghettiB_.noise3D(wx * 0.055 + 11.3, y * 0.065 - 5.1, wz * 0.055 + 27.9);
                    float oreCore = oreNoise_.noise3D(wx * 0.14, y * 0.14, wz * 0.14);
                    float oreAlt = oreNoise_.noise3D(wx * 0.16 + 47.2, y * 0.16 - 23.8, wz * 0.16 + 61.5);

                    if (isDeep) {
                        if (oreCore > 0.51f && y <= 16) bid = Blocks::DeepslateDiamondOre;
                        else if (oreAlt > 0.48f) bid = Blocks::DeepslateIronOre;
                        else if (oreCore < -0.49f && y <= 18 && eb.deepslateRedstoneOre != Blocks::Air) bid = eb.deepslateRedstoneOre;
                        else if (oreAlt < -0.51f && eb.deepslateGoldOre != Blocks::Air) bid = eb.deepslateGoldOre;
                        else if (eb.deepslateLapisOre != Blocks::Air && y >= 8 && y <= 24 && (h % 68 == 0)) bid = eb.deepslateLapisOre;
                        else if (eb.deepslateCopperOre != Blocks::Air && y >= 14 && (h % 55 == 0)) bid = eb.deepslateCopperOre;
                        else if (eb.tuff != Blocks::Air && stoneV > 0.36f) bid = eb.tuff;
                    } else {
                        if (oreCore > 0.56f && y <= 22) bid = Blocks::DiamondOre;
                        else if (oreAlt > 0.50f && ((y >= 16 && y <= 36) || (cp.biome == BiomeID::Badlands && y <= 80))) bid = Blocks::GoldOre;
                        else if (oreCore > 0.43f && (y <= 72 || (y >= 88 && (cp.biome == BiomeID::StonyPeaks || cp.biome == BiomeID::SnowyPeaks || cp.biome == BiomeID::WindsweptHills)))) bid = Blocks::IronOre;
                        else if (oreAlt < -0.43f && y >= 18 && y <= 148) bid = Blocks::CoalOre;
                        else if (oreCore < -0.48f && y >= 18 && y <= 104) bid = Blocks::CopperOre;
                        else if (y <= 24 && (h % 54 == 0)) bid = Blocks::RedstoneOre;
                        else if (y >= 14 && y <= 36 && (h % 72 == 0)) bid = Blocks::LapisOre;
                        else if ((cp.biome == BiomeID::SnowyPeaks || cp.biome == BiomeID::StonyPeaks || cp.biome == BiomeID::WindsweptHills || cp.biome == BiomeID::CherryGrove) && y >= 28 && (h % 76 == 0)) bid = Blocks::EmeraldOre;
                        else if (stoneV > 0.38f) bid = Blocks::Granite;
                        else if (stoneV < -0.38f) bid = Blocks::Diorite;
                        else if (std::abs(stoneV) < 0.07f && (h % 3 == 0)) bid = Blocks::Andesite;
                    }
                }

                chunk.setBlock(x, y, z, bid);
                ++depthBelowAir;
            }

            topSolidY[idx] = highestSolid;
            topIsSubmerged[idx] = highestSubmerged;
        }
    }

    // Pass 2: Cave Biomes (Lush, Dripstone, Deep Dark Sculpting), Border-Seamless Amethyst Geodes, & Frozen Ocean Icebergs
    for (int z = 0; z < CHUNK_D; ++z) {
        int wz = baseZ + z;
        for (int x = 0; x < CHUNK_W; ++x) {
            int wx = baseX + x;
            int idx = z * CHUNK_W + x;
            const ColumnParams& cp = cols[idx];
            int syMax = topSolidY[idx];

            // Cave Biome decoration strictly inside underground caves below exterior surface
            if (syMax > 24 && (cp.humid > 0.22f || cp.humid < -0.14f || cp.erosion < -0.05f)) {
                float cBiome = caveCheeseNoise_.noise2D(wx * 0.011 + 55.0, wz * 0.011 - 44.0);
                bool lush = (cp.humid > 0.22f && cBiome > 0.14f);
                bool drip = (!lush && cp.humid < -0.14f && cBiome > 0.12f);
                int maxCaveY = std::min(76, syMax - 7);
                for (int y = 5; y <= maxCaveY; ++y) {
                    BlockID bHere = chunk.getBlock(x, y, z);
                    BlockID bDown = chunk.getBlock(x, y - 1, z);
                    BlockID bUp = (y + 1 < CHUNK_H) ? chunk.getBlock(x, y + 1, z) : Blocks::Air;
                    uint32_t rh = hash3D(wx, y, wz, seed_ ^ 0xCA7EULL);

                    // Cave floor
                    if (bHere == Blocks::Air && (bDown == Blocks::Stone || bDown == Blocks::Deepslate || bDown == eb.tuff)) {
                        if (y <= 13 && cp.erosion < -0.08f && cBiome > 0.20f && eb.sculk != Blocks::Air && (rh % 3 == 0)) {
                            chunk.setBlock(x, y - 1, z, eb.sculk);
                        } else if (lush && eb.mossBlock != Blocks::Air) {
                            chunk.setBlock(x, y - 1, z, (rh % 7 == 0) ? Blocks::Clay : eb.mossBlock);
                            if (eb.mossCarpet != Blocks::Air && (rh % 5 == 0)) chunk.setBlock(x, y, z, eb.mossCarpet);
                            else if (eb.floweringAzalea != Blocks::Air && (rh % 28 == 0)) chunk.setBlock(x, y, z, eb.floweringAzalea);
                            else if (eb.azalea != Blocks::Air && (rh % 18 == 0)) chunk.setBlock(x, y, z, eb.azalea);
                        } else if (drip && eb.dripstoneBlock != Blocks::Air) {
                            if (rh % 3 != 0) chunk.setBlock(x, y - 1, z, eb.dripstoneBlock);
                            if (eb.pointedDripstone != Blocks::Air && (rh % 13 == 0) && bUp == Blocks::Air) {
                                int sh = 1 + static_cast<int>((rh >> 4) % 2);
                                if (sh == 1) {
                                    chunk.setBlock(x, y, z, eb.pointedDripstone, 4); // up tip
                                } else {
                                    chunk.setBlock(x, y, z, eb.pointedDripstone, 5); // up frustum
                                    if (chunk.getBlock(x, y + 1, z) == Blocks::Air) {
                                        chunk.setBlock(x, y + 1, z, eb.pointedDripstone, 4); // up tip
                                    }
                                }
                            }
                        }
                    }

                    // Cave ceiling
                    if (bHere == Blocks::Air && (bUp == Blocks::Stone || bUp == Blocks::Deepslate || bUp == eb.tuff)) {
                        if (lush && eb.mossBlock != Blocks::Air) {
                            chunk.setBlock(x, y + 1, z, eb.mossBlock);
                            BlockID vineT = fallbackId(eb.caveVines, eb.caveVinesPlant);
                            if (vineT != Blocks::Air && (rh % 9 == 0)) {
                                int vlen = 1 + static_cast<int>((rh >> 5) % 4);
                                for (int d = 0; d < vlen && y - d > 6 && chunk.getBlock(x, y - d, z) == Blocks::Air; ++d) {
                                    chunk.setBlock(x, y - d, z, vineT);
                                }
                            }
                        } else if (drip && eb.dripstoneBlock != Blocks::Air) {
                            if (rh % 3 != 0) chunk.setBlock(x, y + 1, z, eb.dripstoneBlock);
                            if (eb.pointedDripstone != Blocks::Air && (rh % 11 == 0)) {
                                int dlen = 1 + static_cast<int>((rh >> 4) % 3);
                                if (dlen == 1) {
                                    chunk.setBlock(x, y, z, eb.pointedDripstone, 0); // down tip
                                } else {
                                    for (int d = 0; d < dlen && y - d > 6 && chunk.getBlock(x, y - d, z) == Blocks::Air; ++d) {
                                        uint8_t dMeta = (d == dlen - 1) ? 0 : (d == dlen - 2 ? 1 : 2);
                                        chunk.setBlock(x, y - d, z, eb.pointedDripstone, dMeta);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    // Border-seamless Amethyst Geodes in underground rock (48x48 coarse grid)
    if (eb.calcite != Blocks::Air && eb.amethystBlock != Blocks::Air) {
        constexpr int GEODE_GRID = 48;
        const BlockID outerGeode = fallbackId(eb.smoothBasalt, fallbackId(eb.tuff, Blocks::Deepslate));
        for (int gz = (baseZ - 8) / GEODE_GRID - 1; gz <= (baseZ + CHUNK_D + 8) / GEODE_GRID + 1; ++gz) {
            for (int gx = (baseX - 8) / GEODE_GRID - 1; gx <= (baseX + CHUNK_W + 8) / GEODE_GRID + 1; ++gx) {
                uint32_t gh = hash3D(gx, 9, gz, seed_ ^ 0xAE74ULL);
                if (gh % 9 != 0) continue;
                int cx = gx * GEODE_GRID + 8 + static_cast<int>((gh >> 4) % 32);
                int cz = gz * GEODE_GRID + 8 + static_cast<int>((gh >> 10) % 32);
                int rad = 4 + static_cast<int>((gh >> 16) % 3);
                if (cx + rad < baseX || cx - rad >= baseX + CHUNK_W || cz + rad < baseZ || cz - rad >= baseZ + CHUNK_D) continue;
                int cy = 14 + static_cast<int>((gh >> 19) % 26);
                ColumnParams gcp = sampleColumn(cx, cz);
                if (cy + rad >= static_cast<int>(gcp.baseHeight) - 6) continue;

                for (int dz = -rad; dz <= rad; ++dz) {
                    int lx = -1;
                    int lz = cz + dz - baseZ;
                    if (lz < 0 || lz >= CHUNK_D) continue;
                    for (int dx = -rad; dx <= rad; ++dx) {
                        lx = cx + dx - baseX;
                        if (lx < 0 || lx >= CHUNK_W) continue;
                        for (int dy = -rad; dy <= rad; ++dy) {
                            int wy = cy + dy;
                            if (wy <= 4 || wy >= CHUNK_H - 2) continue;
                            float dist = std::sqrt(static_cast<float>(dx * dx + dy * dy + dz * dz));
                            if (dist > static_cast<float>(rad) + 0.4f) continue;
                            if (dx > 0 && dy > 0 && dz > 0 && ((gh >> 22) & 1)) continue; // natural cracked opening

                            if (dist >= static_cast<float>(rad) - 0.9f) {
                                chunk.setBlock(lx, wy, lz, outerGeode);
                            } else if (dist >= static_cast<float>(rad) - 1.9f) {
                                chunk.setBlock(lx, wy, lz, eb.calcite);
                            } else if (dist >= static_cast<float>(rad) - 2.9f) {
                                uint32_t ch = hash3D(cx + dx, wy, cz + dz, seed_ ^ 0xB0DULL);
                                BlockID wallB = (eb.buddingAmethyst != Blocks::Air && (ch % 6 == 0)) ? eb.buddingAmethyst : eb.amethystBlock;
                                chunk.setBlock(lx, wy, lz, wallB);
                            } else {
                                chunk.setBlock(lx, wy, lz, Blocks::Air);
                            }
                        }
                    }
                }
            }
        }
    }

    // Border-seamless FrozenOcean Floating Icebergs
    {
        constexpr int ICE_MARGIN = 7;
        const BlockID iceCore = fallbackId(eb.blueIce, Blocks::PackedIce);
        for (int gz = (baseZ - ICE_MARGIN) >> 4; gz <= (baseZ + CHUNK_D + ICE_MARGIN) >> 4; ++gz) {
            for (int gx = (baseX - ICE_MARGIN) >> 4; gx <= (baseX + CHUNK_W + ICE_MARGIN) >> 4; ++gx) {
                uint32_t ih = hash3D(gx, 3, gz, seed_ ^ 0x1CE8ULL);
                if (ih % 3 != 0) continue;
                int ix = (gx << 4) + 3 + static_cast<int>((ih >> 3) % 10);
                int iz = (gz << 4) + 3 + static_cast<int>((ih >> 8) % 10);
                ColumnParams icp = sampleColumn(ix, iz);
                if (icp.biome != BiomeID::FrozenOcean || icp.baseHeight > SEA_LEVEL - 8) continue;

                int rad = 4 + static_cast<int>((ih >> 13) % 4);
                int topOff = 6 + static_cast<int>((ih >> 16) % 7);
                int keel = 4 + static_cast<int>((ih >> 19) % 5);
                for (int dz = -rad; dz <= rad; ++dz) {
                    for (int dx = -rad; dx <= rad; ++dx) {
                        float nDist = std::hypot(static_cast<float>(dx), static_cast<float>(dz)) / static_cast<float>(rad);
                        if (nDist > 1.0f) continue;
                        int yTop = SEA_LEVEL + static_cast<int>(std::round((1.0f - nDist * nDist) * static_cast<float>(topOff)));
                        int yBot = SEA_LEVEL - static_cast<int>(std::round((1.0f - nDist) * static_cast<float>(keel)));
                        for (int y = yBot; y <= yTop; ++y) {
                            BlockID iceB = (y == yTop && yTop > SEA_LEVEL + 2) ? Blocks::SnowBlock : ((y <= SEA_LEVEL - 2) ? iceCore : Blocks::PackedIce);
                            stampBlockInChunk(chunk, ix + dx, y, iz + dz, iceB, 0, false);
                        }
                    }
                }
            }
        }
    }

    // Pass 3: Border-seamless procedural trees, 2x2 giant trees & mushrooms grounded on soil/sand (run BEFORE Pass 4 flora!)
    auto isValidTreeGround = [&](int wx, int wy, int wz, BiomeID biome) -> bool {
        int lx = wx - baseX;
        int lz = wz - baseZ;
        if (lx >= 0 && lx < CHUNK_W && lz >= 0 && lz < CHUNK_D) {
            BlockID g = chunk.getBlock(lx, wy, lz);
            if (biome == BiomeID::Desert || biome == BiomeID::Badlands) {
                return g == Blocks::Sand || g == Blocks::RedSand;
            }
            return g == Blocks::GrassBlock || g == Blocks::Dirt || g == Blocks::Podzol ||
                   g == Blocks::CoarseDirt || (eb.mud != Blocks::Air && g == eb.mud);
        }
        return true;
    };

    auto findTreeSurfaceY = [&](int wx, int wz, const ColumnParams& tcp) -> int {
        int lx = wx - baseX;
        int lz = wz - baseZ;
        if (lx >= 0 && lx < CHUNK_W && lz >= 0 && lz < CHUNK_D) {
            return topSolidY[lz * CHUNK_W + lx];
        }
        float jag = (tcp.jaggedAmp > 0.0f) ? std::max(0.0f, jaggedNoise_.noise2D(wx * 0.08, wz * 0.08)) * 12.0f * tcp.jaggedAmp : 0.0f;
        int scanTop = std::clamp(static_cast<int>(std::ceil(tcp.baseHeight + jag + 20.0f)), SEA_LEVEL + 2, CHUNK_H - 2);
        int scanBot = std::max(SEA_LEVEL, static_cast<int>(std::floor(tcp.baseHeight - 16.0f)));
        for (int y = scanTop; y >= scanBot; --y) {
            float n3 = terrain3DNoise_.fbm3D(wx * 0.022, y * 0.030, wz * 0.022, 3) * 2.25f;
            float dens = (tcp.baseHeight + jag - static_cast<float>(y)) * tcp.squashFactor + n3 * tcp.overhangAmp;
            if (dens > 0.0f) return y;
        }
        return static_cast<int>(std::round(tcp.baseHeight));
    };

    constexpr int MARGIN = 6;
    for (int gz = (baseZ - MARGIN) >> 2; gz <= (baseZ + CHUNK_D + MARGIN) >> 2; ++gz) {
        for (int gx = (baseX - MARGIN) >> 2; gx <= (baseX + CHUNK_W + MARGIN) >> 2; ++gx) {
            uint32_t cellH = hash3D(gx, 0, gz, seed_ ^ 0x7E33ULL);
            int twx = (gx << 2) + static_cast<int>(cellH & 3);
            int twz = (gz << 2) + static_cast<int>((cellH >> 2) & 3);
            ColumnParams tcp = sampleColumn(twx, twz);

            uint32_t chance = 0;
            if (tcp.biome == BiomeID::DarkForest || tcp.biome == BiomeID::Jungle) chance = 2;
            else if (tcp.biome == BiomeID::Forest || tcp.biome == BiomeID::BirchForest || tcp.biome == BiomeID::Taiga) chance = 3;
            else if (tcp.biome == BiomeID::CherryGrove) chance = 4;
            else if (tcp.biome == BiomeID::Swamp || tcp.biome == BiomeID::Savanna) chance = 7;
            else if (tcp.biome == BiomeID::WindsweptHills) chance = 14;
            else if (tcp.biome == BiomeID::Plains || tcp.biome == BiomeID::SunflowerPlains) chance = 36;
            else if (tcp.biome == BiomeID::Meadow) chance = 48;
            else if (tcp.biome == BiomeID::Desert || tcp.biome == BiomeID::Badlands) chance = 42;
            else continue;

            if (((cellH >> 5) % chance) != 0) continue;

            int tsy = findTreeSurfaceY(twx, twz, tcp);
            if (tsy <= SEA_LEVEL || tsy > 118) continue;
            if (!isValidTreeGround(twx, tsy, twz, tcp.biome)) continue;

            // Avoid trees clinging to steep cliffs
            float hR = sampleColumn(twx + 1, twz).baseHeight;
            float hF = sampleColumn(twx, twz + 1).baseHeight;
            if (std::max(std::abs(hR - tcp.baseHeight), std::abs(hF - tcp.baseHeight)) > 1.65f) continue;

            placeTreeIfInside(chunk, twx, tsy + 1, twz, tcp.biome, cellH >> 9, &eb);
        }
    }

    // Pass 4: Underwater Flora (Seagrass/Kelp), Lily Pads, Land Wildflowers/Tall Plants, Cliff Springs & Cold Snow
    for (int z = 0; z < CHUNK_D; ++z) {
        int wz = baseZ + z;
        for (int x = 0; x < CHUNK_W; ++x) {
            int wx = baseX + x;
            int idx = z * CHUNK_W + x;
            int sy = topSolidY[idx];
            if (sy <= 2 || sy + 1 >= CHUNK_H) continue;
            BiomeID biome = cols[idx].biome;
            BlockID surf = chunk.getBlock(x, sy, z);
            uint32_t r = hash3D(wx, sy, wz, seed_ ^ 0xF10AAULL);

            // Underwater Ocean / River flora & vents
            if (sy <= SEA_LEVEL - 1 && topIsSubmerged[idx]) {
                if (biome == BiomeID::DeepOcean && sy <= 42 && (r % 130 == 0) &&
                    (surf == Blocks::Gravel || surf == Blocks::Sand || surf == Blocks::Stone)) {
                    chunk.setBlock(x, sy, z, Blocks::MagmaBlock);
                    continue;
                }
                if (biome != BiomeID::FrozenOcean && (surf == Blocks::Sand || surf == Blocks::Gravel || surf == Blocks::Clay || surf == Blocks::Dirt)) {
                    int waterDepth = SEA_LEVEL - sy;
                    if (waterDepth >= 4 && (biome == BiomeID::Ocean || biome == BiomeID::DeepOcean) &&
                        eb.kelp != Blocks::Air && eb.kelpPlant != Blocks::Air && (r % 12 == 0)) {
                        int maxK = std::min(waterDepth - 2, 10);
                        int kh = 2 + static_cast<int>((r >> 4) % static_cast<uint32_t>(std::max(1, maxK - 1)));
                        bool clearCol = true;
                        for (int k = 1; k <= kh; ++k) {
                            if (chunk.getBlock(x, sy + k, z) != Blocks::Water) { clearCol = false; break; }
                        }
                        if (clearCol) {
                            for (int k = 1; k < kh; ++k) {
                                chunk.setBlock(x, sy + k, z, eb.kelpPlant, META_WATERLOGGED);
                            }
                            chunk.setBlock(x, sy + kh, z, eb.kelp, META_WATERLOGGED);
                        }
                    } else if (waterDepth >= 2 && eb.tallSeagrass != Blocks::Air && (r % 14 == 0)) {
                        if (chunk.getBlock(x, sy + 1, z) == Blocks::Water && chunk.getBlock(x, sy + 2, z) == Blocks::Water) {
                            chunk.setBlock(x, sy + 1, z, eb.tallSeagrass, static_cast<uint8_t>(0 | META_WATERLOGGED));
                            chunk.setBlock(x, sy + 2, z, eb.tallSeagrass, static_cast<uint8_t>(1 | META_WATERLOGGED));
                        }
                    } else if (waterDepth >= 1 && eb.seagrass != Blocks::Air && (r % 4 == 0)) {
                        if (chunk.getBlock(x, sy + 1, z) == Blocks::Water) {
                            chunk.setBlock(x, sy + 1, z, eb.seagrass, META_WATERLOGGED);
                        }
                    }
                }
                // Swamp floating lily pads
                if (biome == BiomeID::Swamp && eb.lilyPad != Blocks::Air && (r % 14 == 0) &&
                    chunk.getBlock(x, SEA_LEVEL, z) == Blocks::Water &&
                    SEA_LEVEL + 1 < CHUNK_H && chunk.getBlock(x, SEA_LEVEL + 1, z) == Blocks::Air) {
                    chunk.setBlock(x, SEA_LEVEL + 1, z, eb.lilyPad);
                }
                continue;
            }

            if (sy < SEA_LEVEL) continue;

            // Occasional mountain cliff springs (Waterfalls spilling from exposed rock faces)
            if (slope[idx] > 1.75f && (surf == Blocks::Stone || surf == Blocks::Andesite || surf == Blocks::Deepslate) &&
                sy >= 68 && sy <= 130 && (r % 260 == 0) && chunk.getBlock(x, sy + 1, z) == Blocks::Air) {
                chunk.setBlock(x, sy, z, Blocks::Water);
                continue;
            }

            // Land surface flora strictly where air is open above ground
            if (chunk.getBlock(x, sy + 1, z) == Blocks::Air) {
                auto placeDouble = [&](BlockID dp) {
                    if (dp != Blocks::Air && sy + 2 < CHUNK_H && chunk.getBlock(x, sy + 2, z) == Blocks::Air) {
                        chunk.setBlock(x, sy + 1, z, dp, 0);
                        chunk.setBlock(x, sy + 2, z, dp, 1);
                        return true;
                    }
                    return false;
                };

                if (surf == Blocks::GrassBlock || surf == Blocks::Podzol) {
                    if (biome == BiomeID::SunflowerPlains) {
                        if (r % 7 == 0) { if (!placeDouble(eb.sunflower)) chunk.setBlock(x, sy + 1, z, Blocks::Dandelion); }
                        else if (r % 14 == 0) { if (!placeDouble(eb.tallGrass)) chunk.setBlock(x, sy + 1, z, Blocks::ShortGrass); }
                        else if (r % 5 == 0) chunk.setBlock(x, sy + 1, z, Blocks::ShortGrass);
                    } else if (biome == BiomeID::CherryGrove) {
                        if (eb.pinkPetals != Blocks::Air && (r % 4 == 0)) chunk.setBlock(x, sy + 1, z, eb.pinkPetals);
                        else if (r % 7 == 0) chunk.setBlock(x, sy + 1, z, Blocks::ShortGrass);
                        else if (r % 28 == 0) chunk.setBlock(x, sy + 1, z, ((r >> 5) & 1) ? fallbackId(eb.allium, Blocks::Poppy) : Blocks::OxeyeDaisy);
                    } else if (biome == BiomeID::Meadow) {
                        if (r % 5 == 0) chunk.setBlock(x, sy + 1, z, Blocks::ShortGrass);
                        else if (r % 8 == 0) {
                            const BlockID mf[5] = {
                                Blocks::Cornflower, Blocks::OxeyeDaisy, fallbackId(eb.azureBluet, Blocks::Dandelion),
                                fallbackId(eb.allium, Blocks::Poppy), fallbackId(eb.redTulip, Blocks::Poppy)
                            };
                            chunk.setBlock(x, sy + 1, z, mf[(r >> 5) % 5]);
                        }
                    } else if (biome == BiomeID::Plains || biome == BiomeID::Savanna) {
                        if (r % 18 == 0 && biome == BiomeID::Plains) { if (!placeDouble(eb.tallGrass)) chunk.setBlock(x, sy + 1, z, Blocks::ShortGrass); }
                        else if (r % 4 == 0) chunk.setBlock(x, sy + 1, z, Blocks::ShortGrass);
                        else if (r % 36 == 0) {
                            const BlockID pf[6] = {
                                Blocks::Dandelion, Blocks::Poppy, Blocks::Cornflower, Blocks::OxeyeDaisy,
                                fallbackId(eb.azureBluet, Blocks::Dandelion), fallbackId(eb.orangeTulip, Blocks::Poppy)
                            };
                            chunk.setBlock(x, sy + 1, z, pf[(r >> 6) % 6]);
                        } else if (r % 320 == 0) {
                            chunk.setBlock(x, sy + 1, z, Blocks::Pumpkin);
                        }
                    } else if (biome == BiomeID::Forest || biome == BiomeID::BirchForest || biome == BiomeID::DarkForest) {
                        if (biome == BiomeID::DarkForest && eb.leafLitter != Blocks::Air && (r % 6 == 0)) {
                            chunk.setBlock(x, sy + 1, z, eb.leafLitter);
                        } else if (r % 7 == 0) {
                            chunk.setBlock(x, sy + 1, z, Blocks::ShortGrass);
                        } else if (r % 26 == 0) {
                            const BlockID ff[5] = {
                                fallbackId(eb.lilyOfTheValley, Blocks::OxeyeDaisy),
                                fallbackId(eb.pinkTulip, Blocks::Poppy),
                                Blocks::Poppy,
                                Blocks::Dandelion,
                                fallbackId(eb.whiteTulip, Blocks::OxeyeDaisy)
                            };
                            chunk.setBlock(x, sy + 1, z, ff[(r >> 5) % 5]);
                        } else if (r % 85 == 0) {
                            BlockID tallF = ((r >> 8) % 3 == 0) ? eb.roseBush : (((r >> 8) % 3 == 1) ? eb.lilac : eb.peony);
                            placeDouble(tallF);
                        } else if (r % 190 == 0) {
                            chunk.setBlock(x, sy + 1, z, (r & 1) ? Blocks::BrownMushroom : Blocks::RedMushroom);
                        }
                    } else if (biome == BiomeID::Jungle) {
                        if (r % 14 == 0) {
                            int bh = 3 + static_cast<int>((r >> 4) % 6);
                            for (int k = 1; k <= bh && sy + k < CHUNK_H; ++k) chunk.setBlock(x, sy + k, z, Blocks::Bamboo);
                        } else if (r % 5 == 0) {
                            chunk.setBlock(x, sy + 1, z, Blocks::Fern);
                        } else if (r % 200 == 0) {
                            chunk.setBlock(x, sy + 1, z, Blocks::Melon);
                        }
                    } else if (biome == BiomeID::Taiga) {
                        if (r % 14 == 0) {
                            if (!placeDouble(eb.largeFern)) chunk.setBlock(x, sy + 1, z, Blocks::Fern);
                        } else if (eb.sweetBerryBush != Blocks::Air && (r % 24 == 0)) {
                            chunk.setBlock(x, sy + 1, z, eb.sweetBerryBush);
                        } else if (r % 7 == 0) {
                            chunk.setBlock(x, sy + 1, z, Blocks::Fern);
                        } else if (r % 185 == 0 && x >= 1 && x <= CHUNK_W - 2 && z >= 1 && z <= CHUNK_D - 2) {
                            for (int dz = 0; dz <= 1; ++dz) {
                                for (int dx = 0; dx <= 1; ++dx) {
                                    chunk.setBlock(x + dx, sy + 1, z + dz, Blocks::MossyCobblestone);
                                    if (((dx + dz + r) & 1) == 0) chunk.setBlock(x + dx, sy + 2, z + dz, Blocks::MossyCobblestone);
                                }
                            }
                        }
                    } else if (biome == BiomeID::Swamp) {
                        if (r % 6 == 0) {
                            chunk.setBlock(x, sy + 1, z, (r % 3 == 0) ? Blocks::BlueOrchid : Blocks::ShortGrass);
                        }
                    } else if (biome == BiomeID::WindsweptHills && (r % 8 == 0)) {
                        chunk.setBlock(x, sy + 1, z, Blocks::ShortGrass);
                    }
                } else if ((surf == Blocks::Sand || surf == Blocks::RedSand) && (biome == BiomeID::Desert || biome == BiomeID::Badlands)) {
                    if (r % 62 == 0) {
                        chunk.setBlock(x, sy + 1, z, Blocks::DeadBush);
                    } else if (eb.shortDryGrass != Blocks::Air && (r % 38 == 0)) {
                        chunk.setBlock(x, sy + 1, z, eb.shortDryGrass);
                    }
                }

                // Border-seamless Sugar Cane along waterlines
                if (sy >= SEA_LEVEL && sy <= SEA_LEVEL + 1 &&
                    (surf == Blocks::GrassBlock || surf == Blocks::Sand || surf == Blocks::Dirt) && (r % 24 == 0)) {
                    auto waterNeighbor = [&](int nx, int nz, int lxN, int lzN) {
                        if (lxN >= 0 && lxN < CHUNK_W && lzN >= 0 && lzN < CHUNK_D) {
                            return chunk.getBlock(lxN, SEA_LEVEL, lzN) == Blocks::Water;
                        }
                        return sampleColumn(nx, nz).baseHeight < static_cast<float>(SEA_LEVEL) - 0.5f;
                    };
                    if (waterNeighbor(wx - 1, wz, x - 1, z) || waterNeighbor(wx + 1, wz, x + 1, z) ||
                        waterNeighbor(wx, wz - 1, x, z - 1) || waterNeighbor(wx, wz + 1, x, z + 1)) {
                        int h = 2 + static_cast<int>((r >> 4) % 2);
                        for (int k = 1; k <= h && sy + k < CHUNK_H; ++k) {
                            chunk.setBlock(x, sy + k, z, Blocks::SugarCane);
                        }
                    }
                }
            }

            // Snow layer accumulation on high cold peaks/taiga (after trees, so snow rests atop branches cleanly)
            if (biome == BiomeID::SnowyPeaks || (biome == BiomeID::Taiga && sy > 86)) {
                for (int y = std::min(CHUNK_H - 2, sy + 16); y >= SEA_LEVEL; --y) {
                    BlockID bHere = chunk.getBlock(x, y, z);
                    if (bHere == Blocks::Air) continue;
                    if (bHere == Blocks::GrassBlock || bHere == Blocks::Stone || bHere == Blocks::SnowBlock ||
                        bHere == Blocks::SpruceLeaves || bHere == Blocks::OakLeaves) {
                        if (chunk.getBlock(x, y + 1, z) == Blocks::Air) {
                            chunk.setBlock(x, y + 1, z, Blocks::SnowLayer);
                        }
                    }
                    break;
                }
            }
        }
    }

    // Pass 5: Border-seamless Mojang structures
    applyStructuresToChunk(chunk, DimensionID::Overworld, reg);

    chunk.recomputeLocalLighting(reg);
    chunk.state.store(ChunkState::Generated);
    chunk.meshDirty.store(true);
}

void WorldGen::generateNetherChunk(Chunk& chunk, const BlockRegistry& reg) const {
    const int baseX = chunk.coord().x * CHUNK_W;
    const int baseZ = chunk.coord().z * CHUNK_D;

    BiomeID biomes[CHUNK_W * CHUNK_D]{};
    for (int z = 0; z < CHUNK_D; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            BiomeID b = sampleNetherBiome(baseX + x, baseZ + z);
            biomes[z * CHUNK_W + x] = b;
            chunk.setBiome(x, z, b);
        }
    }

    constexpr int NETHER_TOP = 127;
    constexpr int LAVA_LEVEL = 31;
    constexpr int gridYCount = (NETHER_TOP / 4) + 2; // 33

    std::vector<float> densGrid(static_cast<size_t>(5 * 5 * gridYCount), 0.0f);
    for (int gy = 0; gy < gridYCount; ++gy) {
        int wy = std::min(NETHER_TOP, gy * 4);
        for (int gz = 0; gz < 5; ++gz) {
            int wz = baseZ + gz * 4;
            for (int gx = 0; gx < 5; ++gx) {
                int wx = baseX + gx * 4;
                float n3 = static_cast<float>(terrain3DNoise_.fbm3D(wx * 0.021, wy * 0.036, wz * 0.021, 3)) * 2.25f;
                float shelf = static_cast<float>(caveCheeseNoise_.noise3D(wx * 0.012, wy * 0.022, wz * 0.012)) * 1.10f;
                float env = -0.04f;
                if (wy < 36) env += static_cast<float>(36 - wy) * 0.095f;
                if (wy >= 48 && wy <= 72) env += 0.14f;
                if (wy > 96) env += static_cast<float>(wy - 96) * 0.095f;
                densGrid[static_cast<size_t>((gy * 5 + gz) * 5 + gx)] = n3 + shelf + env;
            }
        }
    }

    auto sampleDens = [&](int lx, int y, int lz) -> float {
        int gx = lx >> 2, gz = lz >> 2, gy = y >> 2;
        float tx = (lx & 3) * 0.25f;
        float ty = (y & 3) * 0.25f;
        float tz = (lz & 3) * 0.25f;
        auto at = [&](int ix, int iy, int iz) -> float {
            return densGrid[static_cast<size_t>((iy * 5 + iz) * 5 + ix)];
        };
        float c000 = at(gx, gy, gz),     c100 = at(gx + 1, gy, gz);
        float c010 = at(gx, gy + 1, gz), c110 = at(gx + 1, gy + 1, gz);
        float c001 = at(gx, gy, gz + 1), c101 = at(gx + 1, gy, gz + 1);
        float c011 = at(gx, gy + 1, gz + 1), c111 = at(gx + 1, gy + 1, gz + 1);
        float x00 = c000 + (c100 - c000) * tx;
        float x10 = c010 + (c110 - c010) * tx;
        float x01 = c001 + (c101 - c001) * tx;
        float x11 = c011 + (c111 - c011) * tx;
        float y0 = x00 + (x10 - x00) * ty;
        float y1 = x01 + (x11 - x01) * ty;
        return y0 + (y1 - y0) * tz;
    };

    // Keep immediate spawn region (0, 64, 0) safely passable/navigable around Nether Portal landing
    for (int z = 0; z < CHUNK_D; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            int wx = baseX + x;
            int wz = baseZ + z;
            BiomeID b = biomes[z * CHUNK_W + x];

            bool solid[NETHER_TOP + 1]{};
            for (int y = 0; y <= NETHER_TOP; ++y) {
                if (y <= 4 || y >= 123) {
                    solid[y] = true;
                } else {
                    solid[y] = sampleDens(x, y, z) > 0.0f;
                }
            }

            for (int y = 0; y <= NETHER_TOP; ++y) {
                uint32_t h = hash3D(wx, y, wz, seed_ ^ 0x4E74ULL);
                if (y == 0 || (y <= 4 && (h % static_cast<uint32_t>(y + 1) == 0))) {
                    chunk.setBlock(x, y, z, Blocks::Bedrock);
                    continue;
                }
                if (y == NETHER_TOP || (y >= 123 && (h % static_cast<uint32_t>(128 - y) == 0))) {
                    chunk.setBlock(x, y, z, Blocks::Bedrock);
                    continue;
                }

                if (!solid[y]) {
                    if (y <= LAVA_LEVEL) {
                        chunk.setBlock(x, y, z, Blocks::Lava);
                    }
                    continue;
                }

                bool airAbove = (y + 1 < NETHER_TOP) && !solid[y + 1];
                bool airBelow = (y - 1 > 4) && !solid[y - 1];
                BlockID bid = (b == BiomeID::BasaltDeltas) ? Blocks::Blackstone : Blocks::Netherrack;

                if (airAbove && y >= LAVA_LEVEL) {
                    if (b == BiomeID::CrimsonForest) bid = Blocks::CrimsonNylium;
                    else if (b == BiomeID::WarpedForest) bid = Blocks::WarpedNylium;
                    else if (b == BiomeID::SoulSandValley) bid = (h % 3 == 0) ? Blocks::SoulSoil : Blocks::SoulSand;
                    else if (b == BiomeID::BasaltDeltas) bid = (h % 4 == 0) ? Blocks::Basalt : Blocks::Blackstone;
                    else if (y <= LAVA_LEVEL + 3 && (h % 3 == 0)) bid = Blocks::SoulSand;
                } else if (b == BiomeID::SoulSandValley &&
                           ((y + 2 < NETHER_TOP && !solid[y + 2]) || (y + 3 < NETHER_TOP && !solid[y + 3]))) {
                    bid = (h % 3 == 0) ? Blocks::SoulSoil : Blocks::SoulSand;
                } else if (b == BiomeID::NetherWastes && y >= LAVA_LEVEL - 4 && y <= LAVA_LEVEL + 2 &&
                           oreNoise_.noise3D(wx * 0.08, y * 0.10, wz * 0.08) > 0.35f) {
                    bid = Blocks::MagmaBlock;
                } else if (b == BiomeID::BasaltDeltas && (h % 5 == 0)) {
                    bid = Blocks::Basalt;
                } else {
                    float oreV = oreNoise_.noise3D(wx * 0.12, y * 0.14, wz * 0.12);
                    if (y >= 8 && y <= 24 && (h % 210 == 0) && oreV > 0.25f) {
                        bid = Blocks::AncientDebris;
                    } else if (oreV > 0.44f && (h % 7 == 0)) {
                        bid = Blocks::NetherQuartzOre;
                    } else if (oreV < -0.46f && (h % 9 == 0)) {
                        bid = Blocks::NetherGoldOre;
                    } else if (y >= 32 && y <= 65 && oreNoise_.noise3D(wx * 0.04, y * 0.06, wz * 0.04) > 0.56f) {
                        bid = Blocks::Gravel;
                    }
                }

                chunk.setBlock(x, y, z, bid);

                // Hanging ceiling glowstone clusters
                if (airBelow && y >= 68 && y <= 120 && (h % 55 == 0)) {
                    int dropLen = 1 + static_cast<int>((h >> 4) % 3);
                    for (int d = 1; d <= dropLen; ++d) {
                        int gy = y - d;
                        if (gy > LAVA_LEVEL + 4 && !solid[gy]) {
                            chunk.setBlock(x, gy, z, Blocks::Glowstone);
                        }
                    }
                }

                // Surface flora, weeping/twisting vines, basalt columns, and sparse Nether fire
                if (airAbove && y >= LAVA_LEVEL + 1 && y <= 108) {
                    uint32_t fr = hash3D(wx, y, wz, seed_ ^ 0xF1AEULL);
                    if (b == BiomeID::CrimsonForest) {
                        BlockID cRoots = reg.findBlockByName("crimson_roots");
                        if (fr % 11 == 0) chunk.setBlock(x, y + 1, z, Blocks::CrimsonFungus);
                        else if (cRoots != Blocks::Air && fr % 6 == 0) chunk.setBlock(x, y + 1, z, cRoots);
                    } else if (b == BiomeID::WarpedForest) {
                        BlockID wRoots = reg.findBlockByName("warped_roots");
                        BlockID twVines = reg.findBlockByName("twisting_vines");
                        if (fr % 11 == 0) chunk.setBlock(x, y + 1, z, Blocks::WarpedFungus);
                        else if (wRoots != Blocks::Air && fr % 6 == 0) chunk.setBlock(x, y + 1, z, wRoots);
                        else if (twVines != Blocks::Air && fr % 26 == 0) {
                            int vh = 2 + static_cast<int>((fr >> 3) % 4);
                            for (int d = 1; d <= vh && y + d < 118 && !solid[y + d]; ++d) {
                                chunk.setBlock(x, y + d, z, twVines);
                            }
                        }
                    } else if (b == BiomeID::SoulSandValley) {
                        if (fr % 62 == 0) chunk.setBlock(x, y + 1, z, Blocks::Fire);
                    } else if (b == BiomeID::BasaltDeltas) {
                        if (fr % 18 == 0) {
                            int bh = 2 + static_cast<int>((fr >> 3) % 4);
                            for (int d = 1; d <= bh && y + d < 120; ++d) {
                                if (!solid[y + d]) chunk.setBlock(x, y + d, z, Blocks::Basalt);
                            }
                        }
                    } else {
                        if (fr % 175 == 0) chunk.setBlock(x, y + 1, z, Blocks::Fire);
                    }
                }
                if (airBelow && b == BiomeID::CrimsonForest && y >= 55 && y <= 118 && (h % 28 == 0)) {
                    BlockID wv = reg.findBlockByName("weeping_vines");
                    if (wv != Blocks::Air) {
                        int vlen = 2 + static_cast<int>((h >> 5) % 5);
                        for (int d = 1; d <= vlen && y - d > LAVA_LEVEL + 4 && !solid[y - d]; ++d) {
                            chunk.setBlock(x, y - d, z, wv);
                        }
                    }
                }
            }
        }
    }

    // Border-seamless Crimson & Warped Huge Fungi in Nether forests
    constexpr int MARGIN = 4;
    for (int gz = (baseZ - MARGIN) >> 3; gz <= (baseZ + CHUNK_D + MARGIN) >> 3; ++gz) {
        for (int gx = (baseX - MARGIN) >> 3; gx <= (baseX + CHUNK_W + MARGIN) >> 3; ++gx) {
            uint32_t cellH = hash3D(gx, 1, gz, seed_ ^ 0x9E75ULL);
            int twx = (gx << 3) + static_cast<int>(cellH & 7);
            int twz = (gz << 3) + static_cast<int>((cellH >> 3) & 7);
            BiomeID tb = sampleNetherBiome(twx, twz);
            if (tb != BiomeID::CrimsonForest && tb != BiomeID::WarpedForest) continue;
            if (((cellH >> 6) % 2) != 0) continue;

            // Find open floor surface at (twx, twz) deterministically from the same 3D noise
            int floorY = -1;
            for (int y = 94; y >= LAVA_LEVEL + 2; --y) {
                float n3 = static_cast<float>(terrain3DNoise_.fbm3D(twx * 0.021, y * 0.036, twz * 0.021, 3)) * 2.25f;
                float shelf = static_cast<float>(caveCheeseNoise_.noise3D(twx * 0.012, y * 0.022, twz * 0.012)) * 0.85f;
                float d0 = n3 + shelf - 0.14f;
                float n3u = static_cast<float>(terrain3DNoise_.fbm3D(twx * 0.021, (y + 1) * 0.036, twz * 0.021, 3)) * 2.25f;
                float shelfu = static_cast<float>(caveCheeseNoise_.noise3D(twx * 0.012, (y + 1) * 0.022, twz * 0.012)) * 0.85f;
                float d1 = n3u + shelfu - 0.14f;
                if (d0 > 0.0f && d1 <= 0.0f) {
                    floorY = y;
                    break;
                }
            }
            if (floorY < LAVA_LEVEL + 2 || floorY > 88) continue;

            BlockID stem = (tb == BiomeID::CrimsonForest) ? Blocks::CrimsonStem : Blocks::WarpedStem;
            BlockID wart = (tb == BiomeID::CrimsonForest) ? Blocks::NetherWartBlock : Blocks::WarpedWartBlock;
            int trunkH = 5 + static_cast<int>((cellH >> 8) % 4);
            for (int dy = 1; dy <= trunkH; ++dy) {
                stampBlockInChunk(chunk, twx, floorY + dy, twz, stem, 0, false);
            }
            for (int dy = trunkH - 1; dy <= trunkH + 2; ++dy) {
                int rad = (dy == trunkH + 2) ? 1 : 2;
                for (int dz = -rad; dz <= rad; ++dz) {
                    for (int dx = -rad; dx <= rad; ++dx) {
                        if (dx == 0 && dz == 0 && dy <= trunkH) continue;
                        if (std::abs(dx) == rad && std::abs(dz) == rad && ((dx + dz + dy) & 1)) continue;
                        BlockID capB = wart;
                        if (dy == trunkH && (std::abs(dx) + std::abs(dz) == 1) && ((cellH >> 12) % 3 == 0)) {
                            capB = Blocks::Shroomlight;
                        }
                        stampBlockInChunk(chunk, twx + dx, floorY + dy, twz + dz, capB, 0, true);
                    }
                }
            }
        }
    }

    applyStructuresToChunk(chunk, DimensionID::Nether, reg);

    chunk.recomputeLocalLighting(reg);
    chunk.state.store(ChunkState::Generated);
    chunk.meshDirty.store(true);
}

void WorldGen::generateEndChunk(Chunk& chunk, const BlockRegistry& reg) const {
    const int baseX = chunk.coord().x * CHUNK_W;
    const int baseZ = chunk.coord().z * CHUNK_D;

    for (int z = 0; z < CHUNK_D; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            chunk.setBiome(x, z, BiomeID::TheEnd);
            int wx = baseX + x;
            int wz = baseZ + z;
            float dist = std::hypot(static_cast<float>(wx), static_cast<float>(wz));

            // 1. Central End Island (radius ~68 around origin)
            if (dist < 84.0f) {
                float wobble = static_cast<float>(continentalNoise_.fbm2D(wx * 0.025, wz * 0.025, 3)) * 12.0f;
                float effR = 66.0f + wobble;
                if (dist < effR) {
                    float t = dist / std::max(1.0f, effR);
                    int topY = 62 + static_cast<int>(std::round(detailNoise_.fbm2D(wx * 0.035, wz * 0.035, 3) * 4.5f));
                    if (dist < 9.0f) topY = 64; // flat center for Exit Portal Fountain
                    int botY = 34 + static_cast<int>(std::round(t * t * static_cast<float>(topY - 34))) +
                               static_cast<int>(std::round(jaggedNoise_.noise2D(wx * 0.07, wz * 0.07) * 4.0f));
                    botY = std::min(botY, topY - 1);
                    for (int y = botY; y <= topY; ++y) {
                        chunk.setBlock(x, y, z, Blocks::EndStone);
                    }
                }
            }

            // 2. Outer End Islands beyond the void ring (dist > 230)
            if (dist > 230.0f) {
                float edgeFade = std::clamp((dist - 230.0f) / 36.0f, 0.0f, 1.0f);
                float isle = static_cast<float>(continentalNoise_.fbm2D(wx * 0.011, wz * 0.011, 3)) +
                             static_cast<float>(weirdnessNoise_.fbm2D(wx * 0.028, wz * 0.028, 2)) * 0.35f;
                if (isle * edgeFade > 0.14f) {
                    float t = std::clamp((isle * edgeFade - 0.14f) / 0.36f, 0.0f, 1.0f);
                    int topY = 56 + static_cast<int>(std::round(detailNoise_.noise2D(wx * 0.04, wz * 0.04) * 5.0f + t * 10.0f));
                    int botY = topY - 4 - static_cast<int>(std::round(t * 15.0f)) +
                               static_cast<int>(std::round(std::abs(jaggedNoise_.noise2D(wx * 0.06, wz * 0.06)) * 4.0f));
                    botY = std::min(botY, topY - 1);
                    for (int y = botY; y <= topY; ++y) {
                        chunk.setBlock(x, y, z, Blocks::EndStone);
                    }

                    uint32_t hr = hash3D(wx, topY, wz, seed_ ^ 0xE7D5ULL);
                    if (hr % 42 == 0) {
                        int ch = 4 + static_cast<int>((hr >> 5) % 4);
                        for (int dy = 1; dy <= ch; ++dy) {
                            chunk.setBlock(x, topY + dy, z, (dy == ch) ? Blocks::ChorusFlower : Blocks::ChorusPlant);
                        }
                        if (ch >= 5) {
                            int dirX = ((hr >> 8) & 1) ? 1 : -1;
                            int dirZ = ((hr >> 9) & 1) ? 1 : -1;
                            stampBlockInChunk(chunk, wx + dirX, topY + ch - 2, wz, Blocks::ChorusPlant, 0, true);
                            stampBlockInChunk(chunk, wx + dirX, topY + ch - 1, wz, Blocks::ChorusFlower, 0, true);
                            stampBlockInChunk(chunk, wx, topY + ch - 2, wz + dirZ, Blocks::ChorusPlant, 0, true);
                            stampBlockInChunk(chunk, wx, topY + ch - 1, wz + dirZ, Blocks::ChorusFlower, 0, true);
                        }
                    } else if (hr % 320 == 0) {
                        chunk.setBlock(x, topY + 1, z, Blocks::EndStoneBricks);
                        chunk.setBlock(x, topY + 2, z, Blocks::PurpurBlock);
                        chunk.setBlock(x, topY + 3, z, Blocks::EndRod);
                    }
                }
            }
        }
    }

    // 3. Central Bedrock Exit Portal Fountain at (0, 64, 0)
    if (baseX <= 4 && baseX + CHUNK_W >= -4 && baseZ <= 4 && baseZ + CHUNK_D >= -4) {
        for (int dz = -3; dz <= 3; ++dz) {
            for (int dx = -3; dx <= 3; ++dx) {
                int d2 = dx * dx + dz * dz;
                if (d2 <= 10) {
                    stampBlockInChunk(chunk, dx, 64, dz, Blocks::Bedrock, 0, false);
                    if (d2 >= 6 && d2 <= 10) {
                        stampBlockInChunk(chunk, dx, 65, dz, Blocks::Bedrock, 0, false);
                    }
                }
            }
        }
        for (int dy = 65; dy <= 68; ++dy) {
            stampBlockInChunk(chunk, 0, dy, 0, Blocks::Bedrock, 0, false);
        }
        stampBlockInChunk(chunk, 1, 67, 0, Blocks::WallTorch, 3, false);
        stampBlockInChunk(chunk, -1, 67, 0, Blocks::WallTorch, 2, false);
        stampBlockInChunk(chunk, 0, 67, 1, Blocks::WallTorch, 1, false);
        stampBlockInChunk(chunk, 0, 67, -1, Blocks::WallTorch, 0, false);
    }

    // 4. Ten Obsidian Pillars around radius 42
    for (int i = 0; i < 10; ++i) {
        double angle = static_cast<double>(i) * (6.28318530718 / 10.0);
        int px = static_cast<int>(std::round(42.0 * std::cos(angle)));
        int pz = static_cast<int>(std::round(42.0 * std::sin(angle)));
        int pr = (i % 2 == 0) ? 3 : 2;
        if (px + pr < baseX || px - pr >= baseX + CHUNK_W || pz + pr < baseZ || pz - pr >= baseZ + CHUNK_D) {
            continue;
        }
        int topH = 76 + ((i * 7) % 5) * 6;
        for (int dz = -pr; dz <= pr; ++dz) {
            for (int dx = -pr; dx <= pr; ++dx) {
                if (dx * dx + dz * dz <= pr * pr + 1) {
                    for (int y = 52; y <= topH; ++y) {
                        stampBlockInChunk(chunk, px + dx, y, pz + dz, Blocks::Obsidian, 0, false);
                    }
                }
            }
        }
        stampBlockInChunk(chunk, px, topH + 1, pz, Blocks::Bedrock, 0, false);
        if (i % 3 == 0) {
            // Two obsidian pillars have iron-bar cages around their End Crystal in vanilla Minecraft
            for (int dz = -2; dz <= 2; ++dz) {
                for (int dx = -2; dx <= 2; ++dx) {
                    if (std::abs(dx) == 2 || std::abs(dz) == 2) {
                        for (int dy = 1; dy <= 3; ++dy) {
                            stampBlockInChunk(chunk, px + dx, topH + dy, pz + dz, Blocks::IronBars, 0, false);
                        }
                    }
                }
            }
            for (int dz = -2; dz <= 2; ++dz) {
                for (int dx = -2; dx <= 2; ++dx) {
                    stampBlockInChunk(chunk, px + dx, topH + 4, pz + dz, Blocks::IronBars, 0, false);
                }
            }
        }
    }

    applyStructuresToChunk(chunk, DimensionID::End, reg);

    chunk.recomputeLocalLighting(reg);
    chunk.state.store(ChunkState::Generated);
    chunk.meshDirty.store(true);
}

void WorldGen::generateFlatChunk(Chunk& chunk, const BlockRegistry& reg) const {
    for (int z = 0; z < CHUNK_D; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            chunk.setBiome(x, z, BiomeID::Plains);
            chunk.setBlock(x, 0, z, Blocks::Bedrock);
            chunk.setBlock(x, 1, z, Blocks::Dirt);
            chunk.setBlock(x, 2, z, Blocks::Dirt);
            chunk.setBlock(x, 3, z, Blocks::GrassBlock);
        }
    }
    chunk.recomputeLocalLighting(reg);
    chunk.state.store(ChunkState::Generated);
    chunk.meshDirty.store(true);
}

void WorldGen::generateDebugChunk(Chunk& chunk, const BlockRegistry& reg) const {
    const int baseX = chunk.coord().x * CHUNK_W;
    const int baseZ = chunk.coord().z * CHUNK_D;
    const size_t totalBlocks = reg.blockCount() > 1 ? reg.blockCount() - 1 : 0;
    const int gridW = std::max(1, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(totalBlocks)))));

    for (int z = 0; z < CHUNK_D; ++z) {
        const int wz = baseZ + z;
        for (int x = 0; x < CHUNK_W; ++x) {
            const int wx = baseX + x;
            chunk.setBiome(x, z, BiomeID::Plains);
            chunk.setBlock(x, 60, z, Blocks::Glass);
            if (wx >= 0 && wz >= 0 && (wx % 2 == 0) && (wz % 2 == 0)) {
                const int gx = wx / 2;
                const int gz = wz / 2;
                if (gx < gridW) {
                    const size_t idx = static_cast<size_t>(gz) * static_cast<size_t>(gridW) + static_cast<size_t>(gx) + 1;
                    if (idx < reg.blockCount()) {
                        chunk.setBlock(x, 70, z, static_cast<BlockID>(idx), 0);
                    }
                }
            }
        }
    }

    // Curated Showcase Gallery beside Debug Spawn (z = -15..-2, x = -2..28):
    // 1. Platform at y = 69 (safe spawn walk area)
    BlockID deckId = reg.findBlockByName("smooth_stone");
    if (deckId == Blocks::Air) deckId = Blocks::StoneBricks;
    BlockID gateId = reg.findBlockByName("oak_fence_gate");
    BlockID trapId = reg.findBlockByName("oak_trapdoor");
    BlockID paneId = reg.findBlockByName("glass_pane");

    for (int wx = -2; wx <= 28; ++wx) {
        for (int wz = -15; wz <= -2; ++wz) {
            stampBlockInChunk(chunk, wx, 69, wz, deckId, 0, false);
        }
    }

    // 2. Waterlogged showcase basins (y=70 blocks with META_WATERLOGGED framed cleanly inside glass rims)
    auto putWL = [&](int wx, int wy, int wz, BlockID bid, uint8_t stateMeta) {
        if (bid != Blocks::Air) {
            stampBlockInChunk(chunk, wx, wy, wz, bid, static_cast<uint8_t>(stateMeta | META_WATERLOGGED), false);
        }
    };
    for (int wx = 1; wx <= 25; ++wx) {
        stampBlockInChunk(chunk, wx, 70, -7, Blocks::Glass, 0, false);
        stampBlockInChunk(chunk, wx, 70, -3, Blocks::Glass, 0, false);
        if (wx == 1 || wx == 25 || (wx % 2 == 1 && wx >= 1 && wx <= 25)) {
            stampBlockInChunk(chunk, wx, 70, -6, Blocks::Glass, 0, false);
            stampBlockInChunk(chunk, wx, 70, -4, Blocks::Glass, 0, false);
        }
    }
    // Cell showcase items at z = -5 (with adjacent Water source inside glass walls at z=-6/-4)
    putWL(2, 70, -5, Blocks::OakStairs, 2);           // bottom West oak stairs waterlogged
    putWL(4, 70, -5, Blocks::OakStairs, 4 | 3);       // top East inverted oak stairs waterlogged
    putWL(6, 70, -5, Blocks::StoneBrickStairs, 0);    // stone brick stairs waterlogged
    putWL(8, 70, -5, Blocks::OakSlab, 0);             // bottom slab waterlogged
    putWL(10, 70, -5, Blocks::OakSlab, 1);            // top slab waterlogged
    putWL(12, 70, -5, Blocks::OakFence, 0);           // fence waterlogged
    putWL(14, 70, -5, Blocks::CobblestoneWall, 0);    // wall waterlogged
    putWL(16, 70, -5, gateId != Blocks::Air ? gateId : Blocks::OakFence, 0); // fence gate waterlogged
    putWL(18, 70, -5, Blocks::OakDoor, 0);            // door lower waterlogged
    putWL(18, 71, -5, Blocks::OakDoor, 4);            // door upper waterlogged
    stampBlockInChunk(chunk, 18, 71, -6, Blocks::Glass, 0, false);
    stampBlockInChunk(chunk, 18, 71, -4, Blocks::Glass, 0, false);
    stampBlockInChunk(chunk, 17, 71, -5, Blocks::Glass, 0, false);
    stampBlockInChunk(chunk, 19, 71, -5, Blocks::Glass, 0, false);
    putWL(20, 70, -5, trapId != Blocks::Air ? trapId : Blocks::OakSlab, 0);  // trapdoor waterlogged
    putWL(22, 70, -5, Blocks::IronBars, 0);           // iron bars waterlogged
    putWL(24, 70, -5, paneId != Blocks::Air ? paneId : Blocks::IronBars, 0);

    // Adjacent water cells in the z=-4 lane of showcase so waterlogged blocks flow/merge visually!
    for (int wx = 2; wx <= 24; wx += 2) {
        stampBlockInChunk(chunk, wx, 70, -6, Blocks::Water, 0, false);
        stampBlockInChunk(chunk, wx, 70, -4, Blocks::Water, 0, false);
    }

    // 3. Real Lit End Portal (black cosmic abyss) at x=2..6, z=-14..-10, y=70
    for (int dz = -2; dz <= 2; ++dz) {
        for (int dx = -2; dx <= 2; ++dx) {
            int px = 4 + dx, pz = -12 + dz;
            bool corner = (std::abs(dx) == 2 && std::abs(dz) == 2);
            bool rim = (!corner && (std::abs(dx) == 2 || std::abs(dz) == 2));
            bool inside = (std::abs(dx) <= 1 && std::abs(dz) <= 1);
            if (rim) stampBlockInChunk(chunk, px, 70, pz, Blocks::EndPortalFrame, 1, false);
            else if (inside) stampBlockInChunk(chunk, px, 70, pz, Blocks::EndPortal, 0, false);
        }
    }

    // 4. Lit Nether Portal at x=9..12, z=-12, y=70..74
    for (int dx = 0; dx <= 3; ++dx) {
        stampBlockInChunk(chunk, 9 + dx, 70, -12, Blocks::Obsidian, 0, false);
        stampBlockInChunk(chunk, 9 + dx, 74, -12, Blocks::Obsidian, 0, false);
    }
    for (int dy = 1; dy <= 3; ++dy) {
        stampBlockInChunk(chunk, 9, 70 + dy, -12, Blocks::Obsidian, 0, false);
        stampBlockInChunk(chunk, 12, 70 + dy, -12, Blocks::Obsidian, 0, false);
        stampBlockInChunk(chunk, 10, 70 + dy, -12, Blocks::NetherPortal, 0, false);
        stampBlockInChunk(chunk, 11, 70 + dy, -12, Blocks::NetherPortal, 0, false);
    }

    // 5. All Leaf Variants Row at x=15..27, z=-12, y=70..71 (for particle color inspection)
    const BlockID leafSamples[7] = {
        Blocks::OakLeaves, Blocks::SpruceLeaves, Blocks::BirchLeaves,
        Blocks::JungleLeaves, Blocks::AcaciaLeaves,
        reg.findBlockByName("dark_oak_leaves"), Blocks::CherryLeaves
    };
    for (int li = 0; li < 7; ++li) {
        BlockID lid = leafSamples[li];
        if (lid != Blocks::Air) {
            stampBlockInChunk(chunk, 15 + li * 2, 70, -12, lid, 0, false);
            stampBlockInChunk(chunk, 15 + li * 2, 71, -12, lid, 0, false);
        }
    }

    chunk.recomputeLocalLighting(reg);
    chunk.state.store(ChunkState::Generated);
    chunk.meshDirty.store(true);
}

void WorldGen::generateOldChunk(Chunk& chunk, const BlockRegistry& reg) const {
    const int baseX = chunk.coord().x * CHUNK_W;
    const int baseZ = chunk.coord().z * CHUNK_D;

    int surfY[CHUNK_W * CHUNK_D]{};
    BiomeID biomes[CHUNK_W * CHUNK_D]{};

    for (int z = 0; z < CHUNK_D; ++z) {
        const int wz = baseZ + z;
        for (int x = 0; x < CHUNK_W; ++x) {
            const int wx = baseX + x;
            ColumnParams cp = sampleColumn(wx, wz);
            BiomeID b = cp.biome;
            if (b == BiomeID::CherryGrove || b == BiomeID::Meadow) b = BiomeID::Forest;
            biomes[z * CHUNK_W + x] = b;
            chunk.setBiome(x, z, b);

            float hVal = 63.0f + detailNoise_.fbm2D(wx * 0.010, wz * 0.010, 4) * 14.0f +
                         continentalNoise_.fbm2D(wx * 0.004, wz * 0.004, 3) * 12.0f;
            int h = std::clamp(static_cast<int>(std::round(hVal)), 42, 118);
            surfY[z * CHUNK_W + x] = h;

            for (int y = 0; y <= std::max(h, SEA_LEVEL); ++y) {
                if (y == 0 || (y <= 2 && (hash3D(wx, y, wz, seed_) % (y + 1) == 0))) {
                    chunk.setBlock(x, y, z, Blocks::Bedrock);
                    continue;
                }
                if (y > h) {
                    if (y <= SEA_LEVEL) {
                        chunk.setBlock(x, y, z, (b == BiomeID::Taiga && y == SEA_LEVEL) ? Blocks::Ice : Blocks::Water);
                    }
                    continue;
                }
                if (y > 4 && y < h - 3) {
                    float spA = caveSpaghettiA_.noise3D(wx * 0.045, y * 0.055, wz * 0.045);
                    float spB = caveSpaghettiB_.noise3D(wx * 0.045 + 31.0, y * 0.055 - 17.0, wz * 0.045 + 11.0);
                    if (std::abs(spA) < 0.045f && std::abs(spB) < 0.045f) {
                        if (y <= 10) chunk.setBlock(x, y, z, Blocks::Lava);
                        continue;
                    }
                }

                BlockID bid = Blocks::Stone;
                if (y == h) {
                    if (y < SEA_LEVEL || b == BiomeID::Desert || b == BiomeID::Beach) bid = Blocks::Sand;
                    else bid = Blocks::GrassBlock;
                } else if (y >= h - 3) {
                    bid = (y < SEA_LEVEL || b == BiomeID::Desert || b == BiomeID::Beach) ? Blocks::Sand : Blocks::Dirt;
                } else {
                    float oreV = oreNoise_.noise3D(wx * 0.13, y * 0.13, wz * 0.13);
                    uint32_t rh = hash3D(wx, y, wz, seed_ ^ 0x01D0ULL);
                    if (oreV > 0.56f && y <= 16) bid = Blocks::DiamondOre;
                    else if (oreV > 0.50f && y <= 32) bid = Blocks::GoldOre;
                    else if (oreV > 0.42f && y <= 64) bid = Blocks::IronOre;
                    else if (oreV < -0.42f && y <= 96) bid = Blocks::CoalOre;
                    else if (y <= 16 && (rh % 50 == 0)) bid = Blocks::RedstoneOre;
                }
                chunk.setBlock(x, y, z, bid);
            }
        }
    }

    for (int z = 0; z < CHUNK_D; ++z) {
        for (int x = 0; x < CHUNK_W; ++x) {
            int h = surfY[z * CHUNK_W + x];
            if (h <= SEA_LEVEL || h + 1 >= CHUNK_H) continue;
            int wx = baseX + x;
            int wz = baseZ + z;
            BiomeID b = biomes[z * CHUNK_W + x];
            uint32_t r = hash3D(wx, h, wz, seed_ ^ 0xC1A5ULL);
            if (chunk.getBlock(x, h, z) == Blocks::GrassBlock) {
                if (r % 8 == 0) chunk.setBlock(x, h + 1, z, Blocks::ShortGrass);
                else if (r % 36 == 0) chunk.setBlock(x, h + 1, z, (r & 1) ? Blocks::Dandelion : Blocks::Poppy);
                else if (x >= 2 && x <= CHUNK_W - 3 && z >= 2 && z <= CHUNK_D - 3 && r % 64 == 0) {
                    placeTreeIfInside(chunk, wx, h + 1, wz, b, r >> 6);
                }
            }
        }
    }

    chunk.recomputeLocalLighting(reg);
    chunk.state.store(ChunkState::Generated);
    chunk.meshDirty.store(true);
}

} // namespace mc
