#pragma once

#include "assets/ModelLoader.hpp"
#include "assets/TextureAtlas.hpp"
#include "core/Math.hpp"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <string>
#include <unordered_map>
#include <vector>

namespace mc {

using BlockID = uint16_t;
constexpr uint8_t META_WATERLOGGED = 0x80;
constexpr uint8_t META_STATE_MASK  = 0x7F;
inline bool isMetaWaterlogged(uint8_t meta) { return (meta & META_WATERLOGGED) != 0; }

enum class RenderLayer : uint8_t {
    None = 0,
    Opaque = 1,
    Cutout = 2,
    Translucent = 3,
    Fluid = 4
};

enum class ToolType : uint8_t {
    None = 0,
    Pickaxe,
    Axe,
    Shovel,
    Sword,
    Shears
};

enum class TintType : uint8_t {
    None = 0,
    Grass,
    Foliage,
    Spruce,
    Birch,
    Water
};

inline glm::vec3 resolveBlockTint(TintType t, const glm::vec3& grass, const glm::vec3& foliage,
                                  const glm::vec3& water = glm::vec3(0.24f, 0.46f, 0.89f)) {
    switch (t) {
        case TintType::Grass:   return grass;
        case TintType::Foliage: return foliage;
        case TintType::Spruce:  return glm::vec3(0.38f, 0.60f, 0.38f);
        case TintType::Birch:   return glm::vec3(0.50f, 0.68f, 0.33f);
        case TintType::Water:   return water;
        default:                return glm::vec3(1.0f);
    }
}

enum class PlacementType : uint8_t {
    Normal = 0,
    Axis,       // Logs, hay, basalt (meta 0=Y, 1=X, 2=Z)
    Facing4,    // Furnace, stairs (meta 0..3=N,S,W,E; for stairs 4..7=top N,S,W,E)
    Slab,       // Slabs (meta 0=bottom, 1=top, 2=double)
    Door,       // Doors (meta 0..3=lower N,S,W,E, 4..7=upper N,S,W,E, bit 0x08=open)
    Trapdoor,   // Trapdoors (meta 0..3=bot N,S,W,E, 4..7=top N,S,W,E, bit 0x08=open)
    FenceGate,  // Fence gates (meta 0..3=closed N,S,W,E, bit 0x08=open)
    Bed,        // Beds (meta 0..3=foot N,S,W,E, 4..7=head N,S,W,E)
    Lantern     // Lanterns (meta 0=standing, 1=hanging)
};

enum class BlockShapeKind : uint8_t {
    None = 0,
    FullCube,
    Slab,
    Stairs,
    Fence,
    FenceGate,
    Wall,
    Pane,
    Door,
    Trapdoor,
    Chest,
    Bed,
    Carpet,
    SnowLayer,
    DirtPath,
    SoulSand,
    Cactus,
    EndPortalFrame,
    Torch,
    WallTorch,
    Lantern,
    EnchantingTable,
    Anvil,
    Cauldron,
    CrossPlant,
    Ladder,
    FlatThin,
    DecoratedPot,
    Skull,
    LilyPad
};

enum class ArmorSlot : uint8_t {
    None = 0,
    Helmet = 1,
    Chestplate = 2,
    Leggings = 3,
    Boots = 4
};

namespace Blocks {
    constexpr BlockID Air = 0;
    constexpr BlockID Stone = 1;
    constexpr BlockID GrassBlock = 2;
    constexpr BlockID Dirt = 3;
    constexpr BlockID CoarseDirt = 4;
    constexpr BlockID Podzol = 5;
    constexpr BlockID Cobblestone = 6;
    constexpr BlockID MossyCobblestone = 7;
    constexpr BlockID Bedrock = 8;
    constexpr BlockID Sand = 9;
    constexpr BlockID RedSand = 10;
    constexpr BlockID Gravel = 11;
    constexpr BlockID Clay = 12;
    constexpr BlockID SnowBlock = 13;
    constexpr BlockID SnowLayer = 14;
    constexpr BlockID Ice = 15;
    constexpr BlockID PackedIce = 16;
    constexpr BlockID Sandstone = 17;
    constexpr BlockID Deepslate = 18;
    constexpr BlockID CobbledDeepslate = 19;
    constexpr BlockID Granite = 20;
    constexpr BlockID Diorite = 21;
    constexpr BlockID Andesite = 22;

    constexpr BlockID CoalOre = 23;
    constexpr BlockID IronOre = 24;
    constexpr BlockID CopperOre = 25;
    constexpr BlockID GoldOre = 26;
    constexpr BlockID RedstoneOre = 27;
    constexpr BlockID LapisOre = 28;
    constexpr BlockID DiamondOre = 29;
    constexpr BlockID EmeraldOre = 30;
    constexpr BlockID DeepslateDiamondOre = 31;
    constexpr BlockID DeepslateIronOre = 32;

    constexpr BlockID CoalBlock = 33;
    constexpr BlockID IronBlock = 34;
    constexpr BlockID GoldBlock = 35;
    constexpr BlockID DiamondBlock = 36;
    constexpr BlockID EmeraldBlock = 37;
    constexpr BlockID Obsidian = 38;
    constexpr BlockID CryingObsidian = 39;

    constexpr BlockID OakLog = 40;
    constexpr BlockID OakPlanks = 41;
    constexpr BlockID OakLeaves = 42;
    constexpr BlockID OakSlab = 43;
    constexpr BlockID OakStairs = 44;
    constexpr BlockID SpruceLog = 45;
    constexpr BlockID SprucePlanks = 46;
    constexpr BlockID SpruceLeaves = 47;
    constexpr BlockID BirchLog = 48;
    constexpr BlockID BirchPlanks = 49;
    constexpr BlockID BirchLeaves = 50;
    constexpr BlockID CherryLog = 51;
    constexpr BlockID CherryPlanks = 52;
    constexpr BlockID CherryLeaves = 53;
    constexpr BlockID JungleLog = 54;
    constexpr BlockID JunglePlanks = 55;
    constexpr BlockID JungleLeaves = 56;
    constexpr BlockID AcaciaLog = 57;
    constexpr BlockID AcaciaPlanks = 58;
    constexpr BlockID AcaciaLeaves = 59;

    constexpr BlockID ShortGrass = 60;
    constexpr BlockID Fern = 61;
    constexpr BlockID Dandelion = 62;
    constexpr BlockID Poppy = 63;
    constexpr BlockID BlueOrchid = 64;
    constexpr BlockID Cornflower = 65;
    constexpr BlockID OxeyeDaisy = 66;
    constexpr BlockID OakSapling = 67;
    constexpr BlockID SugarCane = 68;
    constexpr BlockID Cactus = 69;
    constexpr BlockID Pumpkin = 70;
    constexpr BlockID CarvedPumpkin = 71;
    constexpr BlockID JackOLantern = 72;
    constexpr BlockID Melon = 73;
    constexpr BlockID BrownMushroom = 74;
    constexpr BlockID RedMushroom = 75;
    constexpr BlockID HayBlock = 76;
    constexpr BlockID Bamboo = 77;
    constexpr BlockID DeadBush = 78;

    constexpr BlockID CraftingTable = 79;
    constexpr BlockID Furnace = 80;
    constexpr BlockID Bookshelf = 81;
    constexpr BlockID TNT = 82;
    constexpr BlockID Torch = 83;
    constexpr BlockID Lantern = 84;
    constexpr BlockID Glowstone = 85;
    constexpr BlockID SeaLantern = 86;
    constexpr BlockID Glass = 87;
    constexpr BlockID Bricks = 88;
    constexpr BlockID StoneBricks = 89;
    constexpr BlockID MossyStoneBricks = 90;
    constexpr BlockID Netherrack = 91;
    constexpr BlockID NetherBricks = 92;
    constexpr BlockID SoulSand = 93;
    constexpr BlockID MagmaBlock = 94;
    constexpr BlockID Basalt = 95;
    constexpr BlockID Jukebox = 96;
    constexpr BlockID NoteBlock = 97;
    constexpr BlockID Sponge = 98;
    constexpr BlockID WhiteWool = 99;
    constexpr BlockID RedWool = 100;
    constexpr BlockID BlueWool = 101;
    constexpr BlockID YellowWool = 102;
    constexpr BlockID Prismarine = 103;
    constexpr BlockID Terracotta = 104;
    constexpr BlockID StoneSlab = 105;
    constexpr BlockID StoneStairs = 106;
    constexpr BlockID CobblestoneStairs = 107;
    constexpr BlockID CobblestoneSlab = 108;

    constexpr BlockID Water = 109;
    constexpr BlockID Lava = 110;

    // Fire, Portals, Nether & End blocks
    constexpr BlockID Fire = 111;
    constexpr BlockID NetherPortal = 112;
    constexpr BlockID EndPortalFrame = 113;
    constexpr BlockID EndPortal = 114;
    constexpr BlockID EndStone = 115;
    constexpr BlockID EndStoneBricks = 116;
    constexpr BlockID PurpurBlock = 117;
    constexpr BlockID ChorusPlant = 118;
    constexpr BlockID ChorusFlower = 119;
    constexpr BlockID EndRod = 120;
    constexpr BlockID CrimsonNylium = 121;
    constexpr BlockID WarpedNylium = 122;
    constexpr BlockID CrimsonStem = 123;
    constexpr BlockID WarpedStem = 124;
    constexpr BlockID NetherWartBlock = 125;
    constexpr BlockID WarpedWartBlock = 126;
    constexpr BlockID Shroomlight = 127;
    constexpr BlockID Blackstone = 128;
    constexpr BlockID SoulSoil = 129;
    constexpr BlockID NetherQuartzOre = 130;
    constexpr BlockID NetherGoldOre = 131;
    constexpr BlockID AncientDebris = 132;
    constexpr BlockID CrimsonFungus = 133;
    constexpr BlockID WarpedFungus = 134;

    // Hardcoded Mojang Structure Architecture Blocks
    constexpr BlockID CutSandstone = 135;
    constexpr BlockID ChiseledSandstone = 136;
    constexpr BlockID SmoothSandstone = 137;
    constexpr BlockID SandstoneStairs = 138;
    constexpr BlockID SandstoneSlab = 139;
    constexpr BlockID OrangeTerracotta = 140;
    constexpr BlockID BlueTerracotta = 141;
    constexpr BlockID Chest = 142;
    constexpr BlockID TrappedChest = 143;
    constexpr BlockID EnderChest = 144;
    constexpr BlockID Spawner = 145;
    constexpr BlockID Rail = 146;
    constexpr BlockID Cobweb = 147;
    constexpr BlockID IronBars = 148;
    constexpr BlockID CrackedStoneBricks = 149;
    constexpr BlockID ChiseledStoneBricks = 150;
    constexpr BlockID StoneBrickStairs = 151;
    constexpr BlockID StoneBrickSlab = 152;
    constexpr BlockID IronDoor = 153;
    constexpr BlockID OakDoor = 154;
    constexpr BlockID Ladder = 155;
    constexpr BlockID WallTorch = 156;
    constexpr BlockID OakFence = 157;
    constexpr BlockID DarkOakFence = 158;
    constexpr BlockID DarkOakPlanks = 159;
    constexpr BlockID DarkOakLog = 160;
    constexpr BlockID SpruceStairs = 161;
    constexpr BlockID Cauldron = 162;
    constexpr BlockID PottedRedMushroom = 163;
    constexpr BlockID Vine = 164;
    constexpr BlockID StickyPiston = 165;
    constexpr BlockID Lever = 166;
    constexpr BlockID Dispenser = 167;
    constexpr BlockID RedstoneWire = 168;
    constexpr BlockID Repeater = 169;
    constexpr BlockID TripwireHook = 170;
    constexpr BlockID Tripwire = 171;
    constexpr BlockID PrismarineBricks = 172;
    constexpr BlockID DarkPrismarine = 173;
    constexpr BlockID WetSponge = 174;
    constexpr BlockID NetherBrickFence = 175;
    constexpr BlockID NetherBrickStairs = 176;
    constexpr BlockID NetherWart = 177;
    constexpr BlockID SmoothStoneSlab = 178;
    constexpr BlockID SuspiciousSand = 179;
    constexpr BlockID CobblestoneWall = 180;
    constexpr BlockID InfestedStoneBricks = 181;

    constexpr BlockID Count = 182;
}

struct BlockDef {
    BlockID id = 0;
    std::string name;
    std::string langKey;
    std::string soundGroup = "stone";
    RenderLayer layer = RenderLayer::Opaque;
    ToolType preferredTool = ToolType::None;
    TintType tint = TintType::None;
    PlacementType placement = PlacementType::Normal;

    float hardness = 1.5f;
    float resistance = 6.0f;
    bool solid = true;
    bool opaque = true;
    bool replaceable = false;
    bool cullSameType = false;
    bool gravityAffected = false;
    bool flammable = false;
    bool waterloggable = false;
    uint8_t lightEmit = 0;
    uint8_t lightFilter = 15;

    std::string dropItem;
    int dropCount = 1;

    // Up to 8 variant baked models (e.g. normal=[0], axis=[0..2], slab=[0..2], facing4/stairs=[0..7], door=[0..7])
    std::array<BakedModel, 8> variantModels;
    int variantCount = 1;
    int extraPoolIdx = -1;
    int extraCount = 0;
    int multipartIdx = -1;
    BlockShapeKind shapeKind = BlockShapeKind::FullCube;
    DisplayTransform guiDisplay{};
    int iconTexLayer = 0;
    int fluidFlowLayer = -1;
    bool useFlatItemIcon = false;

    const BakedModel& getModel(uint8_t meta) const {
        if (variantCount <= 1) return variantModels[0];
        return variantModels[(meta & META_STATE_MASK) % variantCount];
    }
};

struct ItemDef {
    std::string id;
    std::string langKey;
    BlockID placesBlock = Blocks::Air;
    int maxStack = 64;
    ToolType toolType = ToolType::None;
    int toolTier = 0; // 0=hand, 1=wood, 2=stone, 3=iron, 4=diamond
    float miningSpeed = 1.0f;
    float attackDamage = 1.0f;
    int foodRestore = 0;
    std::string musicDiscSound; // e.g. "records/pigstep"
    std::string category = "Building"; // Building, Nature, Tools, Resources, Food, Discs
    ArmorSlot armorSlot = ArmorSlot::None;
    int armorDefense = 0;
    std::string armorMaterial; // "leather", "chainmail", "iron", "gold", "diamond", "netherite", "copper"
    int texLayer = 0;
};

class BlockRegistry {
public:
    void init(TextureAtlas& atlas, ModelLoader& models);

    const BlockDef& get(BlockID id) const {
        if (id >= blocks_.size()) return blocks_[0];
        return blocks_[id];
    }

    size_t blockCount() const { return blocks_.size(); }

    BlockID findBlockByName(const std::string& name) const {
        std::string key = name;
        if (key.rfind("minecraft:", 0) == 0) key = key.substr(10);
        auto it = nameToBlock_.find(key);
        return (it != nameToBlock_.end()) ? it->second : Blocks::Air;
    }

    const ItemDef* findItem(const std::string& id) const {
        auto it = items_.find(id);
        return (it != items_.end()) ? &it->second : nullptr;
    }

    const std::vector<std::string>& orderedItemIds() const { return orderedItems_; }
    const std::array<int, 10>& destroyStageLayers() const { return destroyStages_; }
    const std::array<int, 16>& explosionStageLayers() const { return explosionStages_; }
    const std::array<int, 3>& bowPullLayers() const { return bowPullLayers_; }
    int particleFlameLayer() const { return particleFlame_; }
    int particleSmokeLayer() const { return particleSmoke_; }
    int particleCritLayer() const { return particleCrit_; }
    int particleBubbleLayer() const { return particleBubble_; }
    int particlePortalLayer() const { return particlePortal_; }
    int particleHeartLayer() const { return particleHeart_; }
    int particleHappyLayer() const { return particleHappy_; }
    int particleSplashLayer() const { return particleSplash_; }
    int particleNoteLayer() const { return particleNote_; }

    bool hasMultipart(BlockID id) const {
        return id < blocks_.size() && blocks_[id].multipartIdx >= 0;
    }
    const MultipartBlockModels& getMultipart(BlockID id) const {
        return multipartModels_[static_cast<size_t>(blocks_[id].multipartIdx)];
    }
    const BakedModel& getDynamicModel(BlockID id, uint8_t meta, uint8_t stairShape = 0) const;
    bool canConnect(BlockID neighborId, BlockShapeKind selfKind) const;
    void appendCollisionBoxes(BlockID id, uint8_t meta, const glm::ivec3& bpos, uint8_t connectMask, std::vector<AABB>& out) const;
    void appendOutlineBoxes(BlockID id, uint8_t meta, const glm::ivec3& bpos, uint8_t connectMask, std::vector<AABB>& out) const;
    float getSlipperiness(BlockID id) const;
    bool isClimbable(BlockID id) const;
    bool isWaterloggable(BlockID id, uint8_t meta = 0) const {
        const BlockDef& b = get(id);
        if (!b.waterloggable) return false;
        if (b.shapeKind == BlockShapeKind::Slab && ((meta & 0x03) == 2)) return false;
        return true;
    }

    BlockID registerCustomBlock(BlockDef def, int texLayer, bool registerBlockItem = true, TextureAtlas* atlas = nullptr);
    void registerCustomItem(ItemDef def, int texLayer);

private:
    std::vector<BlockDef> blocks_;
    std::unordered_map<std::string, BlockID> nameToBlock_;
    std::unordered_map<std::string, ItemDef> items_;
    std::vector<std::string> orderedItems_;
    std::vector<std::vector<BakedModel>> extraModels_;
    std::vector<MultipartBlockModels> multipartModels_;
    std::array<int, 10> destroyStages_{};
    std::array<int, 16> explosionStages_{};
    std::array<int, 3> bowPullLayers_{};
    int particleFlame_ = 0;
    int particleSmoke_ = 0;
    int particleCrit_ = 0;
    int particleBubble_ = 0;
    int particlePortal_ = 0;
    int particleHeart_ = 0;
    int particleHappy_ = 0;
    int particleSplash_ = 0;
    int particleNote_ = 0;

    void registerAllBlocks(TextureAtlas& atlas, ModelLoader& models);
    void registerExtraMojangBlocks(TextureAtlas& atlas, ModelLoader& models);
    void registerAllItems(TextureAtlas& atlas, ModelLoader& models);
    void addItem(ItemDef def, TextureAtlas& atlas, const std::string& customTex = "");
};

} // namespace mc
