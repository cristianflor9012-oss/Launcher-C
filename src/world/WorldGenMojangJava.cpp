#include "world/WorldGen.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace mc {

namespace {

// Mojang Direction ordinals for StructurePiece orientation:
// 0 = NORTH (-Z), 1 = SOUTH (+Z), 2 = WEST (-X), 3 = EAST (+X)
enum PieceDir { PD_NORTH = 0, PD_SOUTH = 1, PD_WEST = 2, PD_EAST = 3 };

struct BBox {
    int minX = 0, minY = 0, minZ = 0;
    int maxX = 0, maxY = 0, maxZ = 0;

    bool intersects(const BBox& o) const {
        return maxX >= o.minX && minX <= o.maxX &&
               maxZ >= o.minZ && minZ <= o.maxZ &&
               maxY >= o.minY && minY <= o.maxY;
    }
};

// Matches Mojang BoundingBox.orientBox(x, y, z, xOff, yOff, zOff, width, height, depth, dir)
BBox orientBox(int x, int y, int z, int xOff, int yOff, int zOff, int w, int h, int d, int dir) {
    switch (dir & 3) {
        case PD_SOUTH:
            return {x + xOff, y + yOff, z + zOff,
                    x + w - 1 + xOff, y + h - 1 + yOff, z + d - 1 + zOff};
        case PD_NORTH:
            return {x + xOff, y + yOff, z - d + 1 + zOff,
                    x + w - 1 + xOff, y + h - 1 + yOff, z + zOff};
        case PD_WEST:
            return {x - d + 1 + zOff, y + yOff, z + xOff,
                    x + zOff, y + h - 1 + yOff, z + w - 1 + xOff};
        case PD_EAST:
            return {x + zOff, y + yOff, z + xOff,
                    x + d - 1 + zOff, y + h - 1 + yOff, z + w - 1 + xOff};
        default:
            return {x, y, z, x + w - 1, y + h - 1, z + d - 1};
    }
}

uint8_t rotatePieceFacing(uint8_t localDir, int pieceOrient) {
    // localDir: 0=N, 1=S, 2=W, 3=E
    static constexpr uint8_t kToCW[4] = {0, 2, 3, 1}; // N->0, E->1, S->2, W->3
    static constexpr uint8_t kFromCW[4] = {0, 3, 1, 2};
    static constexpr int kOrientSteps[4] = {2, 0, 1, 3}; // SOUTH=0, WEST=1(90CW), NORTH=2(180), EAST=3(270CW)?
    // Wait: test local (+X, +Z) mapping in getWorldX/getWorldZ:
    // SOUTH: worldX=minX+x, worldZ=minZ+z -> local N(-Z)->world N(-Z) (0 steps)
    // NORTH: worldX=minX+x, worldZ=maxZ-z -> local N(-Z)->world S(+Z) (mirror Z: N<->S, E->E, W->W!)
    // WEST:  worldX=maxX-z, worldZ=minZ+x -> local +X->world +Z, local +Z->world -X -> N->E(1 step)? Wait: local -Z -> +X (EAST)!
    // EAST:  worldX=minX+z, worldZ=minZ+x -> local +X->world +Z, local +Z->world +X -> local N(-Z)->world -X(WEST)!
    (void)kToCW; (void)kFromCW; (void)kOrientSteps;
    if (pieceOrient == PD_SOUTH) return localDir;
    if (pieceOrient == PD_NORTH) {
        if (localDir == 0) return 1;
        if (localDir == 1) return 0;
        return localDir;
    }
    if (pieceOrient == PD_WEST) {
        if (localDir == 0) return 3;
        if (localDir == 1) return 2;
        if (localDir == 2) return 0;
        return 1;
    }
    // PD_EAST
    if (localDir == 0) return 2;
    if (localDir == 1) return 3;
    if (localDir == 2) return 0;
    return 1;
}

struct PieceCanvas {
    AssembledStructure& out;
    BBox box;
    int orient = PD_SOUTH;

    int worldX(int x, int z) const {
        switch (orient) {
            case PD_NORTH:
            case PD_SOUTH: return box.minX + x;
            case PD_WEST:  return box.maxX - z;
            case PD_EAST:  return box.minX + z;
            default: return box.minX + x;
        }
    }

    int worldY(int y) const { return box.minY + y; }

    int worldZ(int x, int z) const {
        switch (orient) {
            case PD_NORTH: return box.maxZ - z;
            case PD_SOUTH: return box.minZ + z;
            case PD_WEST:
            case PD_EAST:  return box.minZ + x;
            default: return box.minZ + z;
        }
    }

    uint8_t rotMeta(BlockID bid, uint8_t meta, const BlockRegistry& reg) const {
        const auto& d = reg.get(bid);
        if (d.placement == PlacementType::Facing4) {
            uint8_t base = meta & 3;
            uint8_t hi = meta & 4;
            return static_cast<uint8_t>(rotatePieceFacing(base, orient) | hi);
        }
        if (d.placement == PlacementType::Door) {
            uint8_t base = meta & 3;
            uint8_t hi = meta & 4;
            return static_cast<uint8_t>(rotatePieceFacing(base, orient) | hi);
        }
        if (d.placement == PlacementType::Axis && (orient == PD_WEST || orient == PD_EAST)) {
            if (meta == 1) return 2;
            if (meta == 2) return 1;
        }
        return meta;
    }

    void placeBlock(BlockID bid, uint8_t meta, int x, int y, int z, const BlockRegistry& reg) const {
        out.addVoxel(worldX(x, z), worldY(y), worldZ(x, z), bid, rotMeta(bid, meta, reg), false);
    }

    void generateBox(int x0, int y0, int z0, int x1, int y1, int z1,
                     BlockID outerBid, BlockID innerBid, const BlockRegistry& reg,
                     uint8_t outerMeta = 0, uint8_t innerMeta = 0, bool replaceExistingOnly = false) const {
        (void)replaceExistingOnly;
        for (int y = y0; y <= y1; ++y) {
            for (int z = z0; z <= z1; ++z) {
                for (int x = x0; x <= x1; ++x) {
                    bool edge = (x == x0 || x == x1 || y == y0 || y == y1 || z == z0 || z == z1);
                    placeBlock(edge ? outerBid : innerBid, edge ? outerMeta : innerMeta, x, y, z, reg);
                }
            }
        }
    }

    void generateAirBox(int x0, int y0, int z0, int x1, int y1, int z1, const BlockRegistry& reg) const {
        generateBox(x0, y0, z0, x1, y1, z1, Blocks::Air, Blocks::Air, reg);
    }

    template <typename Selector>
    void generateBoxSelector(int x0, int y0, int z0, int x1, int y1, int z1,
                             uint64_t seed, Selector&& sel, const BlockRegistry& reg) const {
        for (int y = y0; y <= y1; ++y) {
            for (int z = z0; z <= z1; ++z) {
                for (int x = x0; x <= x1; ++x) {
                    bool edge = (x == x0 || x == x1 || y == y0 || y == y1 || z == z0 || z == z1);
                    uint32_t h = hash3D(x, y, z, seed);
                    auto [b, m] = sel(h, edge);
                    placeBlock(b, m, x, y, z, reg);
                }
            }
        }
    }

    void fillColumnDown(BlockID bid, int x, int yStart, int z, int floorY, const BlockRegistry& reg) const {
        int wx = worldX(x, z);
        int wz = worldZ(x, z);
        int wy = worldY(yStart);
        int targetFloor = std::max(4, floorY);
        while (wy >= targetFloor) {
            out.addVoxel(wx, wy, wz, bid, 0, false);
            --wy;
        }
    }
};

} // namespace

// ============================================================================
// 1. DESERT PYRAMID (Mojang DesertPyramidPiece exact 1:1 coordinates)
// ============================================================================
void WorldGen::assembleDesertPyramid(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    const int width = 21, depth = 21;
    int orient = static_cast<int>(info.variantHash & 3);
    int minSurf = info.wy;
    for (int dz = -10; dz <= 10; dz += 10) {
        for (int dx = -10; dx <= 10; dx += 10) {
            minSurf = std::min(minSurf, static_cast<int>(std::floor(sampleColumn(info.wx + dx, info.wz + dz).baseHeight)));
        }
    }
    BBox b = {info.wx - 10, std::max(SEA_LEVEL - 2, minSurf - 2), info.wz - 10,
              info.wx + 10, minSurf + 13, info.wz + 10};
    PieceCanvas c{out, b, orient};

    // Sub-floor platform (y = -4..0)
    c.generateBox(0, -4, 0, width - 1, 0, depth - 1, Blocks::Sandstone, Blocks::Sandstone, reg);

    // 9 stepped pyramid layers & hollow pyramid interior
    for (int i = 1; i <= 9; ++i) {
        c.generateBox(i, i, i, width - 1 - i, i, depth - 1 - i, Blocks::Sandstone, Blocks::Sandstone, reg);
        c.generateBox(i + 1, i, i + 1, width - 2 - i, i, depth - 2 - i, Blocks::Air, Blocks::Air, reg);
    }

    // Foundation columns to terrain below
    for (int x = 0; x < width; ++x) {
        for (int z = 0; z < depth; ++z) {
            int surf = static_cast<int>(std::floor(sampleColumn(c.worldX(x, z), c.worldZ(x, z)).baseHeight));
            c.fillColumnDown(Blocks::Sandstone, x, -5, z, std::max(40, surf - 6), reg);
        }
    }

    // Front two towers (0..4, width-5..width-1) topped with Sandstone Stairs N/S/E/W
    c.generateBox(0, 0, 0, 4, 9, 4, Blocks::Sandstone, Blocks::Air, reg);
    c.generateBox(1, 10, 1, 3, 10, 3, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.placeBlock(Blocks::SandstoneStairs, 0, 2, 10, 0, reg);
    c.placeBlock(Blocks::SandstoneStairs, 1, 2, 10, 4, reg);
    c.placeBlock(Blocks::SandstoneStairs, 3, 0, 10, 2, reg);
    c.placeBlock(Blocks::SandstoneStairs, 2, 4, 10, 2, reg);

    c.generateBox(width - 5, 0, 0, width - 1, 9, 4, Blocks::Sandstone, Blocks::Air, reg);
    c.generateBox(width - 4, 10, 1, width - 2, 10, 3, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.placeBlock(Blocks::SandstoneStairs, 0, width - 3, 10, 0, reg);
    c.placeBlock(Blocks::SandstoneStairs, 1, width - 3, 10, 4, reg);
    c.placeBlock(Blocks::SandstoneStairs, 3, width - 5, 10, 2, reg);
    c.placeBlock(Blocks::SandstoneStairs, 2, width - 1, 10, 2, reg);

    // Entrance gateway & cut sandstone lintel arch
    c.generateBox(8, 0, 0, 12, 4, 4, Blocks::Sandstone, Blocks::Air, reg);
    c.generateBox(9, 1, 0, 11, 3, 4, Blocks::Air, Blocks::Air, reg);
    c.placeBlock(Blocks::CutSandstone, 0, 9, 1, 1, reg);
    c.placeBlock(Blocks::CutSandstone, 0, 9, 2, 1, reg);
    c.placeBlock(Blocks::CutSandstone, 0, 9, 3, 1, reg);
    c.placeBlock(Blocks::CutSandstone, 0, 10, 3, 1, reg);
    c.placeBlock(Blocks::CutSandstone, 0, 11, 3, 1, reg);
    c.placeBlock(Blocks::CutSandstone, 0, 11, 2, 1, reg);
    c.placeBlock(Blocks::CutSandstone, 0, 11, 1, 1, reg);

    // Side tower entrances into main chamber
    c.generateBox(4, 1, 1, 8, 3, 3, Blocks::Sandstone, Blocks::Air, reg);
    c.generateBox(4, 1, 2, 8, 2, 2, Blocks::Air, Blocks::Air, reg);
    c.generateBox(12, 1, 1, 16, 3, 3, Blocks::Sandstone, Blocks::Air, reg);
    c.generateBox(12, 1, 2, 16, 2, 2, Blocks::Air, Blocks::Air, reg);

    // Second floor gallery & oculus opening + 4 interior Cut Sandstone columns
    c.generateBox(5, 4, 5, width - 6, 4, depth - 6, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.generateBox(9, 4, 9, 11, 4, 11, Blocks::Air, Blocks::Air, reg);
    c.generateBox(8, 1, 8, 8, 3, 8, Blocks::CutSandstone, Blocks::CutSandstone, reg);
    c.generateBox(12, 1, 8, 12, 3, 8, Blocks::CutSandstone, Blocks::CutSandstone, reg);
    c.generateBox(8, 1, 12, 8, 3, 12, Blocks::CutSandstone, Blocks::CutSandstone, reg);
    c.generateBox(12, 1, 12, 12, 3, 12, Blocks::CutSandstone, Blocks::CutSandstone, reg);

    // Inner buttresses, side arches, cut/chiseled colonnades
    c.generateBox(1, 1, 5, 4, 4, 11, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.generateBox(width - 5, 1, 5, width - 2, 4, 11, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.generateBox(6, 7, 9, 6, 7, 11, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.generateBox(width - 7, 7, 9, width - 7, 7, 11, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.generateBox(5, 5, 9, 5, 7, 11, Blocks::CutSandstone, Blocks::CutSandstone, reg);
    c.generateBox(width - 6, 5, 9, width - 6, 7, 11, Blocks::CutSandstone, Blocks::CutSandstone, reg);
    c.placeBlock(Blocks::Air, 0, 5, 5, 10, reg);
    c.placeBlock(Blocks::Air, 0, 5, 6, 10, reg);
    c.placeBlock(Blocks::Air, 0, 6, 6, 10, reg);
    c.placeBlock(Blocks::Air, 0, width - 6, 5, 10, reg);
    c.placeBlock(Blocks::Air, 0, width - 6, 6, 10, reg);
    c.placeBlock(Blocks::Air, 0, width - 7, 6, 10, reg);

    c.generateBox(2, 4, 4, 2, 6, 4, Blocks::Air, Blocks::Air, reg);
    c.generateBox(width - 3, 4, 4, width - 3, 6, 4, Blocks::Air, Blocks::Air, reg);
    c.placeBlock(Blocks::SandstoneStairs, 0, 2, 4, 5, reg);
    c.placeBlock(Blocks::SandstoneStairs, 0, 2, 3, 4, reg);
    c.placeBlock(Blocks::SandstoneStairs, 0, width - 3, 4, 5, reg);
    c.placeBlock(Blocks::SandstoneStairs, 0, width - 3, 3, 4, reg);

    c.generateBox(1, 1, 3, 2, 2, 3, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.generateBox(width - 3, 1, 3, width - 2, 2, 3, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.placeBlock(Blocks::Sandstone, 0, 1, 1, 2, reg);
    c.placeBlock(Blocks::Sandstone, 0, width - 2, 1, 2, reg);
    c.placeBlock(Blocks::SandstoneSlab, 0, 1, 2, 2, reg);
    c.placeBlock(Blocks::SandstoneSlab, 0, width - 2, 2, 2, reg);
    c.placeBlock(Blocks::SandstoneStairs, 2, 2, 1, 2, reg);
    c.placeBlock(Blocks::SandstoneStairs, 3, width - 3, 1, 2, reg);

    c.generateBox(4, 3, 5, 4, 3, 17, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.generateBox(width - 5, 3, 5, width - 5, 3, 17, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.generateBox(3, 1, 5, 4, 2, 16, Blocks::Air, Blocks::Air, reg);
    c.generateBox(width - 6, 1, 5, width - 5, 2, 16, Blocks::Air, Blocks::Air, reg);
    for (int z = 5; z <= 17; z += 2) {
        c.placeBlock(Blocks::CutSandstone, 0, 4, 1, z, reg);
        c.placeBlock(Blocks::ChiseledSandstone, 0, 4, 2, z, reg);
        c.placeBlock(Blocks::CutSandstone, 0, width - 5, 1, z, reg);
        c.placeBlock(Blocks::ChiseledSandstone, 0, width - 5, 2, z, reg);
    }

    // Iconic floor pattern: Orange Terracotta sunburst + Blue Terracotta center seal
    c.placeBlock(Blocks::OrangeTerracotta, 0, 10, 0, 7, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 10, 0, 8, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 9, 0, 9, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 11, 0, 9, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 8, 0, 10, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 12, 0, 10, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 7, 0, 10, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 13, 0, 10, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 9, 0, 11, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 11, 0, 11, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 10, 0, 12, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 10, 0, 13, reg);
    c.placeBlock(Blocks::BlueTerracotta, 0, 10, 0, 10, reg);

    // Ankh-glyph orange/chiseled patterns on front tower side and front faces
    for (int x : {0, width - 1}) {
        c.placeBlock(Blocks::CutSandstone, 0, x, 2, 1, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 2, 2, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x, 2, 3, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x, 3, 1, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 3, 2, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x, 3, 3, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 4, 1, reg);
        c.placeBlock(Blocks::ChiseledSandstone, 0, x, 4, 2, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 4, 3, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x, 5, 1, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 5, 2, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x, 5, 3, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 6, 1, reg);
        c.placeBlock(Blocks::ChiseledSandstone, 0, x, 6, 2, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 6, 3, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 7, 1, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 7, 2, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 7, 3, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x, 8, 1, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x, 8, 2, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x, 8, 3, reg);
    }
    for (int x : {2, width - 3}) {
        c.placeBlock(Blocks::CutSandstone, 0, x - 1, 2, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 2, 0, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x + 1, 2, 0, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x - 1, 3, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 3, 0, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x + 1, 3, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x - 1, 4, 0, reg);
        c.placeBlock(Blocks::ChiseledSandstone, 0, x, 4, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x + 1, 4, 0, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x - 1, 5, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 5, 0, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x + 1, 5, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x - 1, 6, 0, reg);
        c.placeBlock(Blocks::ChiseledSandstone, 0, x, 6, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x + 1, 6, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x - 1, 7, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x, 7, 0, reg);
        c.placeBlock(Blocks::OrangeTerracotta, 0, x + 1, 7, 0, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x - 1, 8, 0, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x, 8, 0, reg);
        c.placeBlock(Blocks::CutSandstone, 0, x + 1, 8, 0, reg);
    }

    c.generateBox(8, 4, 0, 12, 6, 0, Blocks::CutSandstone, Blocks::CutSandstone, reg);
    c.placeBlock(Blocks::Air, 0, 8, 6, 0, reg);
    c.placeBlock(Blocks::Air, 0, 12, 6, 0, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 9, 5, 0, reg);
    c.placeBlock(Blocks::ChiseledSandstone, 0, 10, 5, 0, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 11, 5, 0, reg);

    // Underground Treasure Shaft & TNT Pit (y = -14..-1)
    c.generateBox(8, -14, 8, 12, -11, 12, Blocks::CutSandstone, Blocks::CutSandstone, reg);
    c.generateBox(8, -10, 8, 12, -10, 12, Blocks::ChiseledSandstone, Blocks::ChiseledSandstone, reg);
    c.generateBox(8, -9, 8, 12, -9, 12, Blocks::CutSandstone, Blocks::CutSandstone, reg);
    c.generateBox(8, -8, 8, 12, -1, 12, Blocks::Sandstone, Blocks::Sandstone, reg);
    c.generateBox(9, -11, 9, 11, -1, 11, Blocks::Air, Blocks::Air, reg);
    BlockID plate = reg.findBlockByName("stone_pressure_plate");
    c.placeBlock(plate != Blocks::Air ? plate : Blocks::StoneSlab, 0, 10, -11, 10, reg);
    c.generateBox(9, -13, 9, 11, -13, 11, Blocks::TNT, Blocks::Air, reg);

    // 4 Treasure Chest alcoves (N, S, W, E)
    for (int dir = 0; dir < 4; ++dir) {
        int sx = (dir == 2) ? -1 : (dir == 3 ? 1 : 0);
        int sz = (dir == 0) ? -1 : (dir == 1 ? 1 : 0);
        c.placeBlock(Blocks::Air, 0, 10 + sx * 2, -11, 10 + sz * 2, reg);
        c.placeBlock(Blocks::Air, 0, 10 + sx * 2, -10, 10 + sz * 2, reg);
        c.placeBlock(Blocks::ChiseledSandstone, 0, 10 + sx * 3, -10, 10 + sz * 3, reg);
        c.placeBlock(Blocks::CutSandstone, 0, 10 + sx * 3, -11, 10 + sz * 3, reg);
        uint8_t chestFace = (dir == 0) ? 1 : (dir == 1) ? 0 : (dir == 2) ? 3 : 2;
        c.placeBlock(Blocks::Chest, chestFace, 10 + sx * 2, -11, 10 + sz * 2, reg);
    }

    // Modern 1.20+ Desert Pyramid Archaeology Cellar (addCellar + addCellarStairs + addCellarRoom)
    c.placeBlock(Blocks::SandstoneStairs, 2, 13, -1, 17, reg);
    c.placeBlock(Blocks::SandstoneStairs, 2, 14, -2, 17, reg);
    c.placeBlock(Blocks::SandstoneStairs, 2, 15, -3, 17, reg);
    for (int cy = -3; cy <= -1; ++cy) {
        c.generateBox(9, cy, 13, 15, cy, 19, Blocks::CutSandstone, Blocks::Sand, reg);
    }
    c.placeBlock(Blocks::SuspiciousSand, 0, 12, -2, 16, reg);
    c.placeBlock(Blocks::SuspiciousSand, 0, 12, -3, 16, reg);
    c.placeBlock(Blocks::OrangeTerracotta, 0, 12, -3, 15, reg);
    c.placeBlock(Blocks::BlueTerracotta, 0, 12, -3, 17, reg);
}

// ============================================================================
// 2. JUNGLE TEMPLE (Mojang JungleTemplePiece exact 12x10x15 coordinates)
// ============================================================================
void WorldGen::assembleJungleTemple(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    const int width = 12, depth = 15;
    int orient = static_cast<int>(info.variantHash & 3);
    int surfY = std::clamp(info.wy, SEA_LEVEL + 1, 96);
    BBox b = {info.wx - 6, surfY, info.wz - 7, info.wx + 5, surfY + 10, info.wz + 7};
    PieceCanvas c{out, b, orient};

    auto mossSel = [](uint32_t h, bool) -> std::pair<BlockID, uint8_t> {
        return ((h % 10) < 4) ? std::pair<BlockID, uint8_t>{Blocks::MossyCobblestone, 0}
                              : std::pair<BlockID, uint8_t>{Blocks::Cobblestone, 0};
    };

    uint64_t ms = seed_ ^ 0x91A61EULL;
    c.generateBoxSelector(0, -4, 0, width - 1, 0, depth - 1, ms, mossSel, reg);
    for (int x = 0; x < width; ++x) {
        for (int z = 0; z < depth; ++z) {
            int sy = static_cast<int>(std::floor(sampleColumn(c.worldX(x, z), c.worldZ(x, z)).baseHeight));
            c.fillColumnDown(Blocks::Cobblestone, x, -5, z, std::max(40, sy - 6), reg);
        }
    }

    c.generateBoxSelector(2, 1, 2, 9, 2, 2, ms, mossSel, reg);
    c.generateBoxSelector(2, 1, 12, 9, 2, 12, ms, mossSel, reg);
    c.generateBoxSelector(2, 1, 3, 2, 2, 11, ms, mossSel, reg);
    c.generateBoxSelector(9, 1, 3, 9, 2, 11, ms, mossSel, reg);

    c.generateBoxSelector(1, 3, 1, 10, 6, 1, ms, mossSel, reg);
    c.generateBoxSelector(1, 3, 13, 10, 6, 13, ms, mossSel, reg);
    c.generateBoxSelector(1, 3, 2, 1, 6, 12, ms, mossSel, reg);
    c.generateBoxSelector(10, 3, 2, 10, 6, 12, ms, mossSel, reg);
    c.generateBoxSelector(2, 3, 2, 9, 3, 12, ms, mossSel, reg);
    c.generateBoxSelector(2, 6, 2, 9, 6, 12, ms, mossSel, reg);
    c.generateBoxSelector(3, 7, 3, 8, 7, 11, ms, mossSel, reg);
    c.generateBoxSelector(4, 8, 4, 7, 8, 10, ms, mossSel, reg);

    c.generateAirBox(3, 1, 3, 8, 2, 11, reg);
    c.generateAirBox(4, 3, 6, 7, 3, 9, reg);
    c.generateAirBox(2, 4, 2, 9, 5, 12, reg);
    c.generateAirBox(4, 6, 5, 7, 6, 9, reg);
    c.generateAirBox(5, 7, 6, 6, 7, 8, reg);
    c.generateAirBox(5, 1, 2, 6, 2, 2, reg);
    c.generateAirBox(5, 2, 12, 6, 2, 12, reg);
    c.generateAirBox(5, 5, 1, 6, 5, 1, reg);
    c.generateAirBox(5, 5, 13, 6, 5, 13, reg);

    // Arrow slit windows & exterior pilasters
    c.placeBlock(Blocks::Air, 0, 1, 5, 5, reg);
    c.placeBlock(Blocks::Air, 0, 10, 5, 5, reg);
    c.placeBlock(Blocks::Air, 0, 1, 5, 9, reg);
    c.placeBlock(Blocks::Air, 0, 10, 5, 9, reg);
    for (int z : {0, 14}) {
        c.generateBoxSelector(2, 4, z, 2, 5, z, ms, mossSel, reg);
        c.generateBoxSelector(4, 4, z, 4, 5, z, ms, mossSel, reg);
        c.generateBoxSelector(7, 4, z, 7, 5, z, ms, mossSel, reg);
        c.generateBoxSelector(9, 4, z, 9, 5, z, ms, mossSel, reg);
    }
    c.generateBoxSelector(5, 6, 0, 6, 6, 0, ms, mossSel, reg);
    for (int x : {0, 11}) {
        for (int z = 2; z <= 12; z += 2) c.generateBoxSelector(x, 4, z, x, 5, z, ms, mossSel, reg);
        c.generateBoxSelector(x, 6, 5, x, 6, 5, ms, mossSel, reg);
        c.generateBoxSelector(x, 6, 9, x, 6, 9, ms, mossSel, reg);
    }

    // Upper tower corners & stairs crown
    for (int cx : {2, 9}) for (int cz : {2, 12}) c.generateBoxSelector(cx, 7, cz, cx, 9, cz, ms, mossSel, reg);
    for (int cx : {4, 7}) for (int cz : {4, 10}) c.placeBlock(Blocks::Cobblestone, 0, cx, 9, cz, reg);
    c.generateBoxSelector(5, 9, 7, 6, 9, 7, ms, mossSel, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 5, 9, 6, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 6, 9, 6, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 1, 5, 9, 8, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 1, 6, 9, 8, reg);

    // Entrance & Interior Stairs
    c.placeBlock(Blocks::CobblestoneStairs, 0, 4, 0, 0, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 5, 0, 0, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 6, 0, 0, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 7, 0, 0, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 4, 1, 8, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 4, 2, 9, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 4, 3, 10, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 7, 1, 8, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 7, 2, 9, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 0, 7, 3, 10, reg);
    c.generateBoxSelector(4, 1, 9, 4, 1, 9, ms, mossSel, reg);
    c.generateBoxSelector(7, 1, 9, 7, 1, 9, ms, mossSel, reg);
    c.generateBoxSelector(4, 1, 10, 7, 2, 10, ms, mossSel, reg);
    c.generateBoxSelector(5, 4, 5, 6, 4, 5, ms, mossSel, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 3, 4, 4, 5, reg);
    c.placeBlock(Blocks::CobblestoneStairs, 2, 7, 4, 5, reg);

    // Basement Staircase down (v12 = 0..3)
    for (int i = 0; i < 4; ++i) {
        c.placeBlock(Blocks::CobblestoneStairs, 1, 5, -i, 6 + i, reg);
        c.placeBlock(Blocks::CobblestoneStairs, 1, 6, -i, 6 + i, reg);
        c.generateAirBox(5, -i, 7 + i, 6, -i, 9 + i, reg);
    }

    // Lower Basement Trap Corridors & Secret Room
    c.generateAirBox(1, -3, 12, 10, -1, 13, reg);
    c.generateAirBox(1, -3, 1, 3, -1, 13, reg);
    c.generateAirBox(1, -3, 1, 9, -1, 5, reg);
    for (int z = 1; z <= 13; z += 2) c.generateBoxSelector(1, -3, z, 1, -2, z, ms, mossSel, reg);
    for (int z = 2; z <= 12; z += 2) c.generateBoxSelector(1, -1, z, 3, -1, z, ms, mossSel, reg);
    c.generateBoxSelector(2, -2, 1, 5, -2, 1, ms, mossSel, reg);
    c.generateBoxSelector(7, -2, 1, 9, -2, 1, ms, mossSel, reg);
    c.generateBoxSelector(6, -3, 1, 6, -3, 1, ms, mossSel, reg);
    c.generateBoxSelector(6, -1, 1, 6, -1, 1, ms, mossSel, reg);

    // Tripwire Traps + Dispensers + Vines + Main Chest
    c.placeBlock(Blocks::TripwireHook, 3, 1, -3, 8, reg);
    c.placeBlock(Blocks::TripwireHook, 2, 4, -3, 8, reg);
    c.placeBlock(Blocks::Tripwire, 0, 2, -3, 8, reg);
    c.placeBlock(Blocks::Tripwire, 0, 3, -3, 8, reg);
    for (int z = 1; z <= 7; ++z) c.placeBlock(Blocks::RedstoneWire, 0, 5, -3, z, reg);
    c.placeBlock(Blocks::RedstoneWire, 0, 4, -3, 1, reg);
    c.placeBlock(Blocks::RedstoneWire, 0, 3, -3, 1, reg);
    c.placeBlock(Blocks::Dispenser, 0, 3, -2, 1, reg);
    c.placeBlock(Blocks::Vine, 0, 3, -2, 2, reg);

    c.placeBlock(Blocks::TripwireHook, 1, 7, -3, 1, reg);
    c.placeBlock(Blocks::TripwireHook, 0, 7, -3, 5, reg);
    for (int z = 2; z <= 4; ++z) c.placeBlock(Blocks::Tripwire, 0, 7, -3, z, reg);
    c.placeBlock(Blocks::RedstoneWire, 0, 8, -3, 6, reg);
    c.placeBlock(Blocks::RedstoneWire, 0, 9, -3, 6, reg);
    c.placeBlock(Blocks::RedstoneWire, 0, 9, -3, 5, reg);
    c.placeBlock(Blocks::MossyCobblestone, 0, 9, -3, 4, reg);
    c.placeBlock(Blocks::RedstoneWire, 0, 9, -2, 4, reg);
    c.placeBlock(Blocks::Dispenser, 2, 9, -2, 3, reg);
    c.placeBlock(Blocks::Vine, 0, 8, -1, 3, reg);
    c.placeBlock(Blocks::Vine, 0, 8, -2, 3, reg);
    c.placeBlock(Blocks::Chest, 2, 8, -3, 3, reg);

    // Three-lever Puzzle & Hidden Piston Treasure Alcove
    c.generateAirBox(8, -3, 8, 10, -1, 10, reg);
    c.placeBlock(Blocks::ChiseledStoneBricks, 0, 8, -2, 11, reg);
    c.placeBlock(Blocks::ChiseledStoneBricks, 0, 9, -2, 11, reg);
    c.placeBlock(Blocks::ChiseledStoneBricks, 0, 10, -2, 11, reg);
    c.placeBlock(Blocks::Lever, 0, 8, -2, 12, reg);
    c.placeBlock(Blocks::Lever, 0, 9, -2, 12, reg);
    c.placeBlock(Blocks::Lever, 0, 10, -2, 12, reg);
    c.placeBlock(Blocks::MossyCobblestone, 0, 10, -2, 9, reg);
    c.placeBlock(Blocks::RedstoneWire, 0, 8, -2, 9, reg);
    c.placeBlock(Blocks::RedstoneWire, 0, 8, -2, 10, reg);
    c.placeBlock(Blocks::RedstoneWire, 0, 10, -1, 9, reg);
    c.placeBlock(Blocks::StickyPiston, 0, 9, -2, 8, reg);
    c.placeBlock(Blocks::StickyPiston, 2, 10, -2, 8, reg);
    c.placeBlock(Blocks::StickyPiston, 2, 10, -1, 8, reg);
    c.placeBlock(Blocks::Repeater, 0, 10, -2, 10, reg);
    c.placeBlock(Blocks::Chest, 1, 9, -3, 10, reg);
}

// ============================================================================
// 3. SWAMP HUT (Mojang SwampHutPiece exact 7x7x9 coordinates)
// ============================================================================
void WorldGen::assembleSwampHut(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    int orient = static_cast<int>(info.variantHash & 3);
    int wy = std::max(SEA_LEVEL + 1, info.wy - 2);
    BBox b = {info.wx - 3, wy, info.wz - 4, info.wx + 3, wy + 6, info.wz + 4};
    PieceCanvas c{out, b, orient};

    c.generateBox(1, 1, 1, 5, 1, 7, Blocks::SprucePlanks, Blocks::SprucePlanks, reg);
    c.generateBox(1, 4, 2, 5, 4, 7, Blocks::SprucePlanks, Blocks::SprucePlanks, reg);
    c.generateBox(2, 1, 0, 4, 1, 0, Blocks::SprucePlanks, Blocks::SprucePlanks, reg);
    c.generateBox(2, 2, 2, 3, 3, 2, Blocks::SprucePlanks, Blocks::SprucePlanks, reg);
    c.generateBox(1, 2, 3, 1, 3, 6, Blocks::SprucePlanks, Blocks::SprucePlanks, reg);
    c.generateBox(5, 2, 3, 5, 3, 6, Blocks::SprucePlanks, Blocks::SprucePlanks, reg);
    c.generateBox(2, 2, 7, 4, 3, 7, Blocks::SprucePlanks, Blocks::SprucePlanks, reg);

    // 4 Oak log corner posts + stilts down into swamp water
    c.generateBox(1, 0, 2, 1, 3, 2, Blocks::OakLog, Blocks::OakLog, reg);
    c.generateBox(5, 0, 2, 5, 3, 2, Blocks::OakLog, Blocks::OakLog, reg);
    c.generateBox(1, 0, 7, 1, 3, 7, Blocks::OakLog, Blocks::OakLog, reg);
    c.generateBox(5, 0, 7, 5, 3, 7, Blocks::OakLog, Blocks::OakLog, reg);
    for (int z : {2, 7}) {
        for (int x : {1, 5}) {
            c.fillColumnDown(Blocks::OakLog, x, -1, z, SEA_LEVEL - 8, reg);
        }
    }

    c.placeBlock(Blocks::OakFence, 0, 2, 3, 2, reg);
    c.placeBlock(Blocks::OakFence, 0, 3, 3, 7, reg);
    c.placeBlock(Blocks::Air, 0, 1, 3, 4, reg);
    c.placeBlock(Blocks::Air, 0, 5, 3, 4, reg);
    c.placeBlock(Blocks::Air, 0, 5, 3, 5, reg);
    c.placeBlock(Blocks::PottedRedMushroom, 0, 1, 3, 5, reg);
    c.placeBlock(Blocks::CraftingTable, 0, 3, 2, 6, reg);
    c.placeBlock(Blocks::Cauldron, 0, 4, 2, 6, reg);
    c.placeBlock(Blocks::OakFence, 0, 1, 2, 1, reg);
    c.placeBlock(Blocks::OakFence, 0, 5, 2, 1, reg);

    // Spruce stair eaves
    c.generateBox(0, 4, 1, 6, 4, 1, Blocks::SpruceStairs, Blocks::SpruceStairs, reg, 0, 0);
    c.generateBox(0, 4, 2, 0, 4, 7, Blocks::SpruceStairs, Blocks::SpruceStairs, reg, 3, 3);
    c.generateBox(6, 4, 2, 6, 4, 7, Blocks::SpruceStairs, Blocks::SpruceStairs, reg, 2, 2);
    c.generateBox(0, 4, 8, 6, 4, 8, Blocks::SpruceStairs, Blocks::SpruceStairs, reg, 1, 1);
}

// ============================================================================
// 4. STRONGHOLD (Mojang StrongholdPieces: StartPiece, Crossing, Library, Prison, PortalRoom)
// ============================================================================
void WorldGen::assembleStronghold(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    auto stoneSel = [](uint32_t h, bool edge) -> std::pair<BlockID, uint8_t> {
        if (!edge) return {Blocks::Air, 0};
        uint32_t r = h % 100;
        if (r < 20) return {Blocks::MossyStoneBricks, 0};
        if (r < 50) return {Blocks::CrackedStoneBricks, 0};
        if (r < 60) return {Blocks::InfestedStoneBricks, 0};
        return {Blocks::StoneBricks, 0};
    };

    auto smallDoor = [&](const PieceCanvas& pc, int type, int x, int y, int z) {
        if (type == 0) { // OPENING
            pc.generateAirBox(x, y, z, x + 2, y + 2, z, reg);
        } else if (type == 1) { // WOOD_DOOR
            pc.placeBlock(Blocks::StoneBricks, 0, x, y, z, reg);
            pc.placeBlock(Blocks::StoneBricks, 0, x, y + 1, z, reg);
            pc.placeBlock(Blocks::StoneBricks, 0, x, y + 2, z, reg);
            pc.placeBlock(Blocks::StoneBricks, 0, x + 1, y + 2, z, reg);
            pc.placeBlock(Blocks::StoneBricks, 0, x + 2, y + 2, z, reg);
            pc.placeBlock(Blocks::StoneBricks, 0, x + 2, y + 1, z, reg);
            pc.placeBlock(Blocks::StoneBricks, 0, x + 2, y, z, reg);
            pc.placeBlock(Blocks::OakDoor, 0, x + 1, y, z, reg);
            pc.placeBlock(Blocks::OakDoor, 4, x + 1, y + 1, z, reg);
        } else { // GRATES
            pc.generateAirBox(x + 1, y, z, x + 1, y + 1, z, reg);
            pc.placeBlock(Blocks::IronBars, 0, x, y, z, reg);
            pc.placeBlock(Blocks::IronBars, 0, x, y + 1, z, reg);
            pc.placeBlock(Blocks::IronBars, 0, x, y + 2, z, reg);
            pc.placeBlock(Blocks::IronBars, 0, x + 1, y + 2, z, reg);
            pc.placeBlock(Blocks::IronBars, 0, x + 2, y + 2, z, reg);
            pc.placeBlock(Blocks::IronBars, 0, x + 2, y + 1, z, reg);
            pc.placeBlock(Blocks::IronBars, 0, x + 2, y, z, reg);
        }
    };

    const int cx = info.wx, cy = info.wy, cz = info.wz;
    const uint64_t shSeed = seed_ ^ info.variantHash;
    const int baseOrient = static_cast<int>(info.variantHash & 3);

    std::vector<BBox> placed;
    auto collides = [&](const BBox& test) {
        for (const auto& pb : placed) {
            if (test.intersects(pb)) return true;
        }
        return false;
    };

    // 1. StartPiece (Spiral Stairs Down 5x11x5 at anchor center)
    BBox startBox = orientBox(cx, cy, cz, 0, 0, 0, 5, 11, 5, baseOrient);
    placed.push_back(startBox);
    {
        PieceCanvas s{out, startBox, baseOrient};
        s.generateBoxSelector(0, 0, 0, 4, 10, 4, shSeed ^ 1, stoneSel, reg);
        smallDoor(s, 0, 1, 7, 0);
        smallDoor(s, 0, 1, 1, 4);
        s.placeBlock(Blocks::StoneBricks, 0, 2, 6, 1, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 1, 5, 1, reg);
        s.placeBlock(Blocks::SmoothStoneSlab, 0, 1, 6, 1, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 1, 5, 2, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 1, 4, 3, reg);
        s.placeBlock(Blocks::SmoothStoneSlab, 0, 1, 5, 3, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 2, 4, 3, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 3, 3, 3, reg);
        s.placeBlock(Blocks::SmoothStoneSlab, 0, 3, 4, 3, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 3, 3, 2, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 3, 2, 1, reg);
        s.placeBlock(Blocks::SmoothStoneSlab, 0, 3, 3, 1, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 2, 2, 1, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 1, 1, 1, reg);
        s.placeBlock(Blocks::SmoothStoneSlab, 0, 1, 2, 1, reg);
        s.placeBlock(Blocks::StoneBricks, 0, 1, 1, 2, reg);
        s.placeBlock(Blocks::SmoothStoneSlab, 0, 1, 1, 3, reg);
    }

    // 2. FiveCrossing (10x9x11) connected cleanly to StartPiece exit
    auto stepFrom = [&](const PieceCanvas& pc, int hx, int hy, int hz, int dir) -> std::array<int, 4> {
        // Compute exit point in world coords facing dir
        int nx = (dir == PD_SOUTH) ? pc.worldX(hx, pc.box.maxZ - pc.box.minZ + 1) :
                 (dir == PD_NORTH) ? pc.worldX(hx, -1) :
                 (dir == PD_EAST)  ? pc.worldX(pc.box.maxX - pc.box.minX + 1, hz) :
                                     pc.worldX(-1, hz);
        (void)nx; (void)hx; (void)hz;
        return {0, 0, 0, 0};
    };
    (void)stepFrom;

    // Build authentic Stronghold connected wing layout (Start -> FiveCrossing -> Straight/Prison/Chest/Library + PortalRoom)
    // FiveCrossing at z+5 relative to StartPiece in baseOrient
    auto placeAt = [&](int lx, int ly, int lz, int w, int h, int d, int relRot) {
        int finalDir = (baseOrient + relRot) & 3;
        BBox bx = orientBox(cx + lx, cy + ly, cz + lz, 0, 0, 0, w, h, d, finalDir);
        return std::pair<BBox, int>{bx, finalDir};
    };

    // FiveCrossing adjacent to StartPiece exit (+5 blocks along forward axis)
    auto addForwardOffset = [&](int dxLocal, int dyLocal, int dzLocal) -> std::array<int, 3> {
        PieceCanvas ref{out, startBox, baseOrient};
        return {ref.worldX(dxLocal, dzLocal), ref.worldY(dyLocal), ref.worldZ(dxLocal, dzLocal)};
    };
    auto fcAnchor = addForwardOffset(0, 0, 5);
    BBox fcBox = orientBox(fcAnchor[0], fcAnchor[1], fcAnchor[2], -4, 0, 0, 10, 9, 11, baseOrient);
    if (!collides(fcBox)) {
        placed.push_back(fcBox);
        PieceCanvas fc{out, fcBox, baseOrient};
        fc.generateBoxSelector(0, 0, 0, 9, 8, 10, shSeed ^ 2, stoneSel, reg);
        smallDoor(fc, 0, 4, 1, 0);
        fc.generateAirBox(0, 3, 1, 0, 5, 3, reg);
        fc.generateAirBox(9, 3, 1, 9, 5, 3, reg);
        fc.generateAirBox(0, 5, 7, 0, 7, 9, reg);
        fc.generateAirBox(9, 5, 7, 9, 7, 9, reg);
        fc.generateAirBox(5, 1, 10, 7, 3, 10, reg);
        fc.generateBoxSelector(1, 2, 1, 8, 2, 6, shSeed ^ 3, stoneSel, reg);
        fc.generateBoxSelector(4, 1, 5, 4, 4, 9, shSeed ^ 4, stoneSel, reg);
        fc.generateBoxSelector(8, 1, 5, 8, 4, 9, shSeed ^ 5, stoneSel, reg);
        fc.generateBoxSelector(1, 4, 7, 3, 4, 9, shSeed ^ 6, stoneSel, reg);
        fc.generateBoxSelector(1, 3, 5, 3, 3, 6, shSeed ^ 7, stoneSel, reg);
        fc.generateBox(1, 3, 4, 3, 3, 4, Blocks::SmoothStoneSlab, Blocks::SmoothStoneSlab, reg);
        fc.generateBox(1, 4, 6, 3, 4, 6, Blocks::SmoothStoneSlab, Blocks::SmoothStoneSlab, reg);
        fc.generateBoxSelector(5, 1, 7, 7, 1, 8, shSeed ^ 8, stoneSel, reg);
        fc.placeBlock(Blocks::SmoothStoneSlab, 0, 5, 1, 9, reg);
        fc.placeBlock(Blocks::SmoothStoneSlab, 0, 6, 1, 9, reg);
        fc.placeBlock(Blocks::WallTorch, 0, 2, 4, 3, reg);
        fc.placeBlock(Blocks::WallTorch, 0, 7, 4, 3, reg);
    }

    // 3. Guarantee Mojang PortalRoom along forward axis after FiveCrossing -> Straight corridor -> PortalRoom
    // Place Straight Corridor (5x5x7) + PortalRoom (11x8x16) straight ahead so /locate stronghold & Eye of Ender always find it cleanly
    auto corrAnchor = addForwardOffset(1, 0, 16);
    BBox corrBox = orientBox(corrAnchor[0], corrAnchor[1], corrAnchor[2], 0, 0, 0, 5, 5, 7, baseOrient);
    if (!collides(corrBox)) {
        placed.push_back(corrBox);
        PieceCanvas cr{out, corrBox, baseOrient};
        cr.generateBoxSelector(0, 0, 0, 4, 4, 6, shSeed ^ 11, stoneSel, reg);
        smallDoor(cr, 2, 1, 1, 0);
        smallDoor(cr, 0, 1, 1, 6);
        cr.placeBlock(Blocks::WallTorch, 2, 1, 3, 3, reg);
        cr.placeBlock(Blocks::WallTorch, 3, 3, 3, 3, reg);
    }

    auto prAnchor = addForwardOffset(1, 0, 23);
    BBox prBox = orientBox(prAnchor[0], prAnchor[1], prAnchor[2], -3, 0, 0, 11, 8, 16, baseOrient);
    {
        placed.push_back(prBox);
        PieceCanvas pr{out, prBox, baseOrient};
        pr.generateBoxSelector(0, 0, 0, 10, 7, 15, shSeed ^ 99, stoneSel, reg);
        smallDoor(pr, 2, 4, 1, 0);

        pr.generateBoxSelector(1, 6, 1, 1, 6, 14, shSeed ^ 101, stoneSel, reg);
        pr.generateBoxSelector(9, 6, 1, 9, 6, 14, shSeed ^ 102, stoneSel, reg);
        pr.generateBoxSelector(2, 6, 1, 8, 6, 2, shSeed ^ 103, stoneSel, reg);
        pr.generateBoxSelector(2, 6, 14, 8, 6, 14, shSeed ^ 104, stoneSel, reg);
        pr.generateBoxSelector(1, 1, 1, 2, 1, 4, shSeed ^ 105, stoneSel, reg);
        pr.generateBoxSelector(8, 1, 1, 9, 1, 4, shSeed ^ 106, stoneSel, reg);
        pr.generateBox(1, 1, 1, 1, 1, 3, Blocks::Lava, Blocks::Lava, reg);
        pr.generateBox(9, 1, 1, 9, 1, 3, Blocks::Lava, Blocks::Lava, reg);
        pr.generateBoxSelector(3, 1, 8, 7, 1, 12, shSeed ^ 107, stoneSel, reg);
        pr.generateBox(4, 1, 9, 6, 1, 11, Blocks::Lava, Blocks::Lava, reg);

        for (int z = 3; z < 14; z += 2) {
            pr.generateBox(0, 3, z, 0, 4, z, Blocks::IronBars, Blocks::IronBars, reg);
            pr.generateBox(10, 3, z, 10, 4, z, Blocks::IronBars, Blocks::IronBars, reg);
        }
        for (int x = 3; x < 9; x += 2) {
            pr.generateBox(x, 3, 15, x, 4, 15, Blocks::IronBars, Blocks::IronBars, reg);
        }

        pr.generateBoxSelector(4, 1, 5, 6, 1, 7, shSeed ^ 108, stoneSel, reg);
        pr.generateBoxSelector(4, 2, 6, 6, 2, 7, shSeed ^ 109, stoneSel, reg);
        pr.generateBoxSelector(4, 3, 7, 6, 3, 7, shSeed ^ 110, stoneSel, reg);
        for (int x = 4; x <= 6; ++x) {
            pr.placeBlock(Blocks::StoneBrickStairs, 0, x, 1, 4, reg);
            pr.placeBlock(Blocks::StoneBrickStairs, 0, x, 2, 5, reg);
            pr.placeBlock(Blocks::StoneBrickStairs, 0, x, 3, 6, reg);
        }

        // Exact 12-block EndPortalFrame ring (x in 3..7, y=3, z in 8..12 without corners)
        uint32_t eyeH = info.variantHash >> 5;
        auto putFrame = [&](int x, int z, uint8_t face, int idx) {
            uint8_t eye = (((eyeH >> (idx % 20)) % 10) == 0) ? 1 : 0;
            pr.placeBlock(Blocks::EndPortalFrame, eye, x, 3, z, reg);
            (void)face;
        };
        putFrame(4, 8, 1, 0);  putFrame(5, 8, 1, 1);  putFrame(6, 8, 1, 2);
        putFrame(4, 12, 0, 3); putFrame(5, 12, 0, 4); putFrame(6, 12, 0, 5);
        putFrame(3, 9, 3, 6);  putFrame(3, 10, 3, 7); putFrame(3, 11, 3, 8);
        putFrame(7, 9, 2, 9);  putFrame(7, 10, 2, 10); putFrame(7, 11, 2, 11);

        // Silverfish spawner on staircase & torches on side walls
        pr.placeBlock(Blocks::Spawner, 0, 5, 3, 6, reg);
        pr.placeBlock(Blocks::WallTorch, 3, 1, 4, 2, reg);
        pr.placeBlock(Blocks::WallTorch, 2, 9, 4, 2, reg);
    }

    // 4. Two-Story Stronghold Library (14x11x15) off FiveCrossing west side
    auto libAnchor = addForwardOffset(-5, 2, 6);
    BBox libBox = orientBox(libAnchor[0], libAnchor[1], libAnchor[2], 0, 0, 0, 14, 11, 15, (baseOrient == PD_NORTH ? PD_WEST : baseOrient == PD_SOUTH ? PD_WEST : PD_NORTH));
    if (!collides(libBox)) {
        placed.push_back(libBox);
        PieceCanvas lib{out, libBox, (baseOrient == PD_NORTH || baseOrient == PD_SOUTH) ? PD_WEST : PD_NORTH};
        lib.generateBoxSelector(0, 0, 0, 13, 10, 14, shSeed ^ 200, stoneSel, reg);
        smallDoor(lib, 1, 4, 1, 0);
        for (int z = 1; z <= 13; ++z) {
            if ((z - 1) % 4 == 0) {
                lib.generateBox(1, 1, z, 1, 4, z, Blocks::OakPlanks, Blocks::OakPlanks, reg);
                lib.generateBox(12, 1, z, 12, 4, z, Blocks::OakPlanks, Blocks::OakPlanks, reg);
                lib.placeBlock(Blocks::WallTorch, 3, 2, 3, z, reg);
                lib.placeBlock(Blocks::WallTorch, 2, 11, 3, z, reg);
                lib.generateBox(1, 6, z, 1, 9, z, Blocks::OakPlanks, Blocks::OakPlanks, reg);
                lib.generateBox(12, 6, z, 12, 9, z, Blocks::OakPlanks, Blocks::OakPlanks, reg);
            } else {
                lib.generateBox(1, 1, z, 1, 4, z, Blocks::Bookshelf, Blocks::Bookshelf, reg);
                lib.generateBox(12, 1, z, 12, 4, z, Blocks::Bookshelf, Blocks::Bookshelf, reg);
                lib.generateBox(1, 6, z, 1, 9, z, Blocks::Bookshelf, Blocks::Bookshelf, reg);
                lib.generateBox(12, 6, z, 12, 9, z, Blocks::Bookshelf, Blocks::Bookshelf, reg);
            }
        }
        for (int z = 3; z < 12; z += 2) {
            lib.generateBox(3, 1, z, 4, 3, z, Blocks::Bookshelf, Blocks::Bookshelf, reg);
            lib.generateBox(6, 1, z, 7, 3, z, Blocks::Bookshelf, Blocks::Bookshelf, reg);
            lib.generateBox(9, 1, z, 10, 3, z, Blocks::Bookshelf, Blocks::Bookshelf, reg);
        }
        // Mezzanine Oak Planks walkways + fence railing + chandelier + ladder
        lib.generateBox(1, 5, 1, 3, 5, 13, Blocks::OakPlanks, Blocks::OakPlanks, reg);
        lib.generateBox(10, 5, 1, 12, 5, 13, Blocks::OakPlanks, Blocks::OakPlanks, reg);
        lib.generateBox(4, 5, 1, 9, 5, 2, Blocks::OakPlanks, Blocks::OakPlanks, reg);
        lib.generateBox(4, 5, 12, 9, 5, 13, Blocks::OakPlanks, Blocks::OakPlanks, reg);
        lib.generateBox(3, 6, 3, 3, 6, 11, Blocks::OakFence, Blocks::OakFence, reg);
        lib.generateBox(10, 6, 3, 10, 6, 9, Blocks::OakFence, Blocks::OakFence, reg);
        lib.generateBox(4, 6, 2, 9, 6, 2, Blocks::OakFence, Blocks::OakFence, reg);
        lib.generateBox(4, 6, 12, 7, 6, 12, Blocks::OakFence, Blocks::OakFence, reg);
        for (int ly = 1; ly <= 7; ++ly) lib.placeBlock(Blocks::Ladder, 1, 10, ly, 13, reg);
        lib.placeBlock(Blocks::OakFence, 0, 6, 9, 7, reg);
        lib.placeBlock(Blocks::OakFence, 0, 7, 9, 7, reg);
        lib.placeBlock(Blocks::OakFence, 0, 6, 8, 7, reg);
        lib.placeBlock(Blocks::OakFence, 0, 7, 8, 7, reg);
        lib.placeBlock(Blocks::OakFence, 0, 6, 7, 7, reg);
        lib.placeBlock(Blocks::OakFence, 0, 7, 7, 7, reg);
        lib.placeBlock(Blocks::Torch, 0, 6, 8, 6, reg);
        lib.placeBlock(Blocks::Torch, 0, 7, 8, 8, reg);
        lib.placeBlock(Blocks::Chest, 1, 3, 6, 1, reg);
        lib.placeBlock(Blocks::Chest, 0, 12, 1, 1, reg);
    }

    // 5. PrisonHall + ChestCorridor + RoomCrossing branches off FiveCrossing east & upper gallery
    auto prisAnchor = addForwardOffset(6, 2, 6);
    BBox prisBox = orientBox(prisAnchor[0], prisAnchor[1], prisAnchor[2], 0, 0, 0, 9, 5, 11, (baseOrient == PD_NORTH || baseOrient == PD_SOUTH) ? PD_EAST : PD_SOUTH);
    if (!collides(prisBox)) {
        placed.push_back(prisBox);
        PieceCanvas prh{out, prisBox, (baseOrient == PD_NORTH || baseOrient == PD_SOUTH) ? PD_EAST : PD_SOUTH};
        prh.generateBoxSelector(0, 0, 0, 8, 4, 10, shSeed ^ 300, stoneSel, reg);
        prh.generateAirBox(1, 1, 10, 3, 3, 10, reg);
        prh.generateBoxSelector(4, 1, 1, 4, 3, 1, shSeed ^ 301, stoneSel, reg);
        prh.generateBoxSelector(4, 1, 3, 4, 3, 3, shSeed ^ 302, stoneSel, reg);
        prh.generateBoxSelector(4, 1, 7, 4, 3, 7, shSeed ^ 303, stoneSel, reg);
        prh.generateBoxSelector(4, 1, 9, 4, 3, 9, shSeed ^ 304, stoneSel, reg);
        for (int y = 1; y <= 3; ++y) {
            prh.placeBlock(Blocks::IronBars, 0, 4, y, 4, reg);
            prh.placeBlock(Blocks::IronBars, 0, 4, y, 5, reg);
            prh.placeBlock(Blocks::IronBars, 0, 4, y, 6, reg);
            prh.placeBlock(Blocks::IronBars, 0, 5, y, 5, reg);
            prh.placeBlock(Blocks::IronBars, 0, 6, y, 5, reg);
            prh.placeBlock(Blocks::IronBars, 0, 7, y, 5, reg);
        }
        prh.placeBlock(Blocks::IronDoor, 2, 4, 1, 2, reg);
        prh.placeBlock(Blocks::IronDoor, 6, 4, 2, 2, reg);
        prh.placeBlock(Blocks::IronDoor, 2, 4, 1, 8, reg);
        prh.placeBlock(Blocks::IronDoor, 6, 4, 2, 8, reg);
    }

    auto rcAnchor = addForwardOffset(-5, 0, 0);
    BBox rcBox = orientBox(rcAnchor[0], rcAnchor[1], rcAnchor[2], 0, 0, 0, 11, 7, 11, baseOrient);
    if (!collides(rcBox)) {
        placed.push_back(rcBox);
        PieceCanvas rc{out, rcBox, baseOrient};
        rc.generateBoxSelector(0, 0, 0, 10, 6, 10, shSeed ^ 400, stoneSel, reg);
        rc.generateAirBox(4, 1, 10, 6, 3, 10, reg);
        rc.generateAirBox(0, 1, 4, 0, 3, 6, reg);
        rc.generateAirBox(10, 1, 4, 10, 3, 6, reg);
        // Stone pillar fountain center
        rc.generateBox(4, 1, 4, 6, 1, 6, Blocks::SmoothStoneSlab, Blocks::StoneBricks, reg);
        rc.placeBlock(Blocks::StoneBricks, 0, 5, 1, 5, reg);
        rc.placeBlock(Blocks::StoneBricks, 0, 5, 2, 5, reg);
        rc.placeBlock(Blocks::StoneBricks, 0, 5, 3, 5, reg);
        rc.placeBlock(Blocks::Water, 0, 5, 4, 5, reg);
        rc.placeBlock(Blocks::WallTorch, 0, 5, 3, 4, reg);
        rc.placeBlock(Blocks::Chest, 1, 3, 4, 8, reg);
    }
    (void)placeAt;
}

// ============================================================================
// 5. NETHER FORTRESS (Mojang NetherFortressPieces exact bridge/keep/wart/throne)
// ============================================================================
void WorldGen::assembleNetherFortress(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    const int cx = info.wx, cy = info.wy, cz = info.wz;
    const int baseOrient = static_cast<int>(info.variantHash & 3);

    auto addBridgePiersDown = [&](const PieceCanvas& pc, int x0, int x1, int z0, int z1) {
        for (int x = x0; x <= x1; ++x) {
            for (int z = z0; z <= z1; ++z) {
                pc.fillColumnDown(Blocks::NetherBricks, x, -1, z, 20, reg);
            }
        }
    };

    // 1. StartPiece = BridgeCrossing (19x10x19)
    BBox bcBox = orientBox(cx - 9, cy, cz - 9, 0, 0, 0, 19, 10, 19, baseOrient);
    {
        PieceCanvas bc{out, bcBox, baseOrient};
        bc.generateBox(7, 3, 0, 11, 4, 18, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(0, 3, 7, 18, 4, 11, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateAirBox(8, 5, 0, 10, 7, 18, reg);
        bc.generateAirBox(0, 5, 8, 18, 7, 10, reg);
        bc.generateBox(7, 5, 0, 7, 5, 7, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(7, 5, 11, 7, 5, 18, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(11, 5, 0, 11, 5, 7, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(11, 5, 11, 11, 5, 18, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(0, 5, 7, 7, 5, 7, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(11, 5, 7, 18, 5, 7, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(0, 5, 11, 7, 5, 11, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(11, 5, 11, 18, 5, 11, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(7, 2, 0, 11, 2, 5, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(7, 2, 13, 11, 2, 18, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(7, 0, 0, 11, 1, 3, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(7, 0, 15, 11, 1, 18, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        addBridgePiersDown(bc, 7, 11, 0, 2);
        addBridgePiersDown(bc, 7, 11, 16, 18);
        bc.generateBox(0, 2, 7, 5, 2, 11, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(13, 2, 7, 18, 2, 11, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(0, 0, 7, 3, 1, 11, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        bc.generateBox(15, 0, 7, 18, 1, 11, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        addBridgePiersDown(bc, 0, 2, 7, 11);
        addBridgePiersDown(bc, 16, 18, 7, 11);
    }

    // 2. CastleEntrance (13x14x13) on North arm (with central Lava fountain & fence windows!)
    BBox ceBox = orientBox(cx - 6, cy, cz - 22, 0, 0, 0, 13, 14, 13, baseOrient);
    {
        PieceCanvas ce{out, ceBox, baseOrient};
        ce.generateBox(0, 3, 0, 12, 4, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        ce.generateAirBox(0, 5, 0, 12, 13, 12, reg);
        ce.generateBox(0, 5, 0, 1, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        ce.generateBox(11, 5, 0, 12, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        ce.generateBox(2, 5, 11, 4, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        ce.generateBox(8, 5, 11, 10, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        ce.generateBox(5, 9, 11, 7, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        ce.generateBox(2, 5, 0, 4, 12, 1, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        ce.generateBox(8, 5, 0, 10, 12, 1, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        ce.generateBox(5, 9, 0, 7, 12, 1, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        // Battlements + central lava fountain
        for (int i = 1; i <= 11; i += 2) {
            ce.placeBlock(Blocks::NetherBrickFence, 0, i, 13, 0, reg);
            ce.placeBlock(Blocks::NetherBrickFence, 0, i, 13, 12, reg);
            ce.placeBlock(Blocks::NetherBrickFence, 0, 0, 13, i, reg);
            ce.placeBlock(Blocks::NetherBrickFence, 0, 12, 13, i, reg);
        }
        ce.generateBox(5, 5, 5, 7, 5, 7, Blocks::NetherBricks, Blocks::Lava, reg);
        ce.placeBlock(Blocks::Lava, 0, 6, 5, 6, reg);
        ce.generateBox(2, 11, 2, 10, 12, 10, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        addBridgePiersDown(ce, 0, 2, 0, 2);
        addBridgePiersDown(ce, 10, 12, 0, 2);
        addBridgePiersDown(ce, 0, 2, 10, 12);
        addBridgePiersDown(ce, 10, 12, 10, 12);
    }

    // 3. CastleStalkRoom (13x14x13) on South arm (Soul Sand + Nether Wart stairs!)
    BBox srBox = orientBox(cx - 6, cy, cz + 10, 0, 0, 0, 13, 14, 13, baseOrient);
    {
        PieceCanvas sr{out, srBox, baseOrient};
        sr.generateBox(0, 3, 0, 12, 4, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        sr.generateAirBox(0, 5, 0, 12, 13, 12, reg);
        sr.generateBox(0, 5, 0, 1, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        sr.generateBox(11, 5, 0, 12, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        sr.generateBox(2, 5, 11, 4, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        sr.generateBox(8, 5, 11, 10, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        sr.generateBox(5, 9, 11, 7, 12, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        sr.generateBox(2, 5, 0, 4, 12, 1, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        sr.generateBox(8, 5, 0, 10, 12, 1, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        sr.generateBox(5, 9, 0, 7, 12, 1, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        for (int z = 3; z <= 9; z += 2) {
            sr.generateBox(1, 7, z, 1, 8, z, Blocks::NetherBrickFence, Blocks::NetherBrickFence, reg);
            sr.generateBox(11, 7, z, 11, 8, z, Blocks::NetherBrickFence, Blocks::NetherBrickFence, reg);
        }
        // Central Nether Brick staircase + Soul Sand + Nether Wart planters
        for (int st = 0; st <= 6; ++st) {
            int rz = st + 4;
            for (int x = 5; x <= 7; ++x) sr.placeBlock(Blocks::NetherBrickStairs, 0, x, 5 + st, rz, reg);
            if (rz <= 8) sr.generateBox(5, 5, rz, 7, 4 + st, rz, Blocks::NetherBricks, Blocks::NetherBricks, reg);
            if (st >= 1) sr.generateAirBox(5, 6 + st, rz, 7, 9 + st, rz, reg);
        }
        sr.generateBox(3, 4, 4, 4, 4, 8, Blocks::SoulSand, Blocks::SoulSand, reg);
        sr.generateBox(8, 4, 4, 9, 4, 8, Blocks::SoulSand, Blocks::SoulSand, reg);
        sr.generateBox(3, 5, 4, 4, 5, 8, Blocks::NetherWart, Blocks::NetherWart, reg);
        sr.generateBox(8, 5, 4, 9, 5, 8, Blocks::NetherWart, Blocks::NetherWart, reg);
        sr.generateBox(4, 2, 0, 8, 2, 12, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        addBridgePiersDown(sr, 0, 1, 0, 1);
        addBridgePiersDown(sr, 11, 12, 0, 1);
        addBridgePiersDown(sr, 0, 1, 11, 12);
        addBridgePiersDown(sr, 11, 12, 11, 12);
    }

    // 4. BridgeStraight (19 blocks) + MonsterThrone (Blaze Spawner Balcony 7x8x9) on East arm
    BBox brBox = orientBox(cx + 10, cy, cz - 2, 0, 0, 0, 19, 10, 5, PD_EAST);
    {
        PieceCanvas br{out, brBox, baseOrient};
        br.generateBox(0, 3, 0, 18, 4, 4, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        br.generateAirBox(0, 5, 1, 18, 7, 3, reg);
        br.generateBox(0, 5, 0, 18, 5, 0, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        br.generateBox(0, 5, 4, 18, 5, 4, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        addBridgePiersDown(br, 7, 9, 0, 4);
    }
    BBox mtBox = orientBox(cx - 21, cy, cz - 3, 0, 0, 0, 7, 8, 9, PD_WEST);
    {
        PieceCanvas mt{out, mtBox, PD_WEST};
        mt.generateAirBox(0, 2, 0, 6, 7, 7, reg);
        mt.generateBox(1, 0, 0, 5, 1, 7, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        mt.generateBox(1, 2, 1, 5, 2, 7, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        mt.generateBox(1, 3, 2, 5, 3, 7, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        mt.generateBox(1, 4, 3, 5, 4, 7, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        mt.generateBox(1, 2, 0, 1, 4, 2, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        mt.generateBox(5, 2, 0, 5, 4, 2, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        mt.generateBox(0, 5, 3, 0, 5, 8, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        mt.generateBox(6, 5, 3, 6, 5, 8, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        mt.generateBox(1, 5, 8, 5, 5, 8, Blocks::NetherBricks, Blocks::NetherBricks, reg);
        mt.generateBox(0, 6, 4, 0, 6, 7, Blocks::NetherBrickFence, Blocks::NetherBrickFence, reg);
        mt.generateBox(6, 6, 4, 6, 6, 7, Blocks::NetherBrickFence, Blocks::NetherBrickFence, reg);
        mt.generateBox(1, 6, 8, 5, 6, 8, Blocks::NetherBrickFence, Blocks::NetherBrickFence, reg);
        mt.placeBlock(Blocks::Spawner, 0, 3, 5, 5, reg);
        addBridgePiersDown(mt, 0, 6, 0, 6);
    }
}

// ============================================================================
// 6. OCEAN MONUMENT (Mojang MonumentBuilding 58x23x58 exact shell & Core Room)
// ============================================================================
void WorldGen::assembleOceanMonument(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    const int baseY = 39; // Mojang fixed base Y = 39 in deep ocean
    BBox b = {info.wx - 29, baseY, info.wz - 29, info.wx + 28, baseY + 22, info.wz + 28};
    PieceCanvas m{out, b, static_cast<int>(info.variantHash & 3)};

    // Clear Monument volume with Water
    m.generateBox(0, 1, 0, 57, 22, 57, Blocks::Water, Blocks::Water, reg);

    // Corner/Perimeter support pillars down to seabed (7x7 Mojang grid at *9 offsets)
    for (int gx = 0; gx < 7; ++gx) {
        for (int gz = 0; gz < 7; ++gz) {
            if (gz == 0 && gx == 3) continue;
            int px = gx * 9, pz = gz * 9;
            for (int dx = 0; dx < 4; ++dx) {
                for (int dz = 0; dz < 4; ++dz) {
                    int surf = static_cast<int>(std::floor(sampleColumn(m.worldX(px + dx, pz + dz), m.worldZ(px + dx, pz + dz)).baseHeight));
                    m.placeBlock(Blocks::PrismarineBricks, 0, px + dx, 0, pz + dz, reg);
                    m.fillColumnDown(Blocks::PrismarineBricks, px + dx, -1, pz + dz, std::max(15, surf - 2), reg);
                }
            }
            if (gx != 0 && gx != 6) gz += 5;
        }
    }

    // Two Symmetric Stepped Side Wings (x=0, x=33)
    for (int side = 0; side < 2; ++side) {
        int wx0 = (side == 0) ? 0 : 33;
        m.generateBox(wx0, 0, 0, wx0 + 24, 0, 20, Blocks::Prismarine, Blocks::Prismarine, reg);
        for (int s = 0; s < 4; ++s) {
            m.generateBox(wx0 + s, s + 1, s, wx0 + s, s + 1, 20, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
            m.generateBox(wx0 + s + 7, s + 5, s + 7, wx0 + s + 7, s + 5, 20, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
            m.generateBox(wx0 + 17 - s, s + 5, s + 7, wx0 + 17 - s, s + 5, 20, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
            m.generateBox(wx0 + 24 - s, s + 1, s, wx0 + 24 - s, s + 1, 20, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
            m.generateBox(wx0 + s + 1, s + 1, s, wx0 + 23 - s, s + 1, s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
            m.generateBox(wx0 + s + 8, s + 5, s + 7, wx0 + 16 - s, s + 5, s + 7, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        }
        m.generateBox(wx0 + 4, 4, 4, wx0 + 6, 4, 20, Blocks::Prismarine, Blocks::Prismarine, reg);
        m.generateBox(wx0 + 7, 4, 4, wx0 + 17, 4, 6, Blocks::Prismarine, Blocks::Prismarine, reg);
        m.generateBox(wx0 + 18, 4, 4, wx0 + 20, 4, 20, Blocks::Prismarine, Blocks::Prismarine, reg);
        m.generateBox(wx0 + 11, 8, 11, wx0 + 13, 8, 20, Blocks::Prismarine, Blocks::Prismarine, reg);
        m.placeBlock(Blocks::DarkPrismarine, 0, wx0 + 12, 9, 12, reg);
        m.placeBlock(Blocks::DarkPrismarine, 0, wx0 + 12, 9, 15, reg);
        m.placeBlock(Blocks::DarkPrismarine, 0, wx0 + 12, 9, 18, reg);
        m.placeBlock(Blocks::SeaLantern, 0, wx0 + 12, 7, 15, reg);
    }

    // Main Stepped Temple Pyramid Body (z = 21..57, x = 0..57)
    m.generateBox(0, 0, 21, 57, 0, 57, Blocks::Prismarine, Blocks::Prismarine, reg);
    for (int s = 0; s < 4; ++s) {
        m.generateBox(s, s + 1, 21, s, s + 1, 57 - s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        m.generateBox(57 - s, s + 1, 21, 57 - s, s + 1, 57 - s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        m.generateBox(s + 1, s + 1, 57 - s, 56 - s, s + 1, 57 - s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        m.generateBox(14 + s, s + 9, 21, 14 + s, s + 9, 43 - s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        m.generateBox(43 - s, s + 9, 21, 43 - s, s + 9, 43 - s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        m.generateBox(15 + s, s + 9, 43 - s, 42 - s, s + 9, 43 - s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        m.generateBox(21 + s, 13 + s, 22 + s, 21 + s, 13 + s, 35 - s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        m.generateBox(36 - s, 13 + s, 22 + s, 36 - s, 13 + s, 35 - s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        m.generateBox(22 + s, 13 + s, 22 + s, 35 - s, 13 + s, 22 + s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
        m.generateBox(22 + s, 13 + s, 35 - s, 35 - s, 13 + s, 35 - s, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
    }

    // Front Entrance Wall & Columns (z = 21) + Sea Lantern Archway
    m.generateBox(15, 0, 21, 42, 0, 21, Blocks::Prismarine, Blocks::Prismarine, reg);
    m.generateBox(21, 12, 21, 36, 12, 21, Blocks::Prismarine, Blocks::Prismarine, reg);
    m.generateBox(17, 11, 21, 40, 11, 21, Blocks::Prismarine, Blocks::Prismarine, reg);
    m.generateBox(16, 10, 21, 41, 10, 21, Blocks::Prismarine, Blocks::Prismarine, reg);
    for (int col : {21, 27, 30, 36}) {
        m.generateBox(col, 1, 21, col, 9, 21, Blocks::DarkPrismarine, Blocks::DarkPrismarine, reg);
        m.placeBlock(Blocks::SeaLantern, 0, col, 10, 21, reg);
    }
    m.generateBox(28, 1, 21, 29, 4, 21, Blocks::Water, Blocks::Water, reg); // entrance portal

    // Roof Pavilion Crown (x=25..32, y=16..21, z=25..32) with 4 Sea Lanterns
    m.generateBox(25, 16, 25, 32, 16, 32, Blocks::Prismarine, Blocks::Prismarine, reg);
    m.generateBox(25, 17, 25, 25, 19, 25, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
    m.generateBox(32, 17, 25, 32, 19, 25, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
    m.generateBox(25, 17, 32, 25, 19, 32, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
    m.generateBox(32, 17, 32, 32, 19, 32, Blocks::PrismarineBricks, Blocks::PrismarineBricks, reg);
    m.placeBlock(Blocks::SeaLantern, 0, 27, 20, 27, reg);
    m.placeBlock(Blocks::SeaLantern, 0, 27, 20, 30, reg);
    m.placeBlock(Blocks::SeaLantern, 0, 30, 20, 30, reg);
    m.placeBlock(Blocks::SeaLantern, 0, 30, 20, 27, reg);
    m.placeBlock(Blocks::PrismarineBricks, 0, 27, 21, 27, reg);
    m.placeBlock(Blocks::PrismarineBricks, 0, 27, 21, 30, reg);
    m.placeBlock(Blocks::PrismarineBricks, 0, 30, 21, 30, reg);
    m.placeBlock(Blocks::PrismarineBricks, 0, 30, 21, 27, reg);
    m.generateBox(28, 21, 27, 29, 21, 27, Blocks::Prismarine, Blocks::Prismarine, reg);
    m.generateBox(27, 21, 28, 27, 21, 29, Blocks::Prismarine, Blocks::Prismarine, reg);
    m.generateBox(28, 21, 30, 29, 21, 30, Blocks::Prismarine, Blocks::Prismarine, reg);
    m.generateBox(30, 21, 28, 30, 21, 29, Blocks::Prismarine, Blocks::Prismarine, reg);

    // Core Treasure Room (centered around (21..36, 1..8, 31..46)) with 8 Gold Blocks inside Dark Prismarine + Wet Sponges
    m.generateBox(21, 1, 31, 36, 8, 46, Blocks::Prismarine, Blocks::Water, reg);
    m.generateBox(27, 2, 37, 30, 5, 40, Blocks::DarkPrismarine, Blocks::GoldBlock, reg);
    m.placeBlock(Blocks::SeaLantern, 0, 22, 6, 32, reg);
    m.placeBlock(Blocks::SeaLantern, 0, 35, 6, 32, reg);
    m.placeBlock(Blocks::SeaLantern, 0, 22, 6, 45, reg);
    m.placeBlock(Blocks::SeaLantern, 0, 35, 6, 45, reg);
    m.generateBox(14, 9, 28, 17, 9, 31, Blocks::WetSponge, Blocks::WetSponge, reg);
    m.generateBox(40, 9, 28, 43, 9, 31, Blocks::WetSponge, Blocks::WetSponge, reg);
}

// ============================================================================
// 7. MINESHAFT (Mojang MineshaftPieces: Dirt Room + Plank/Fence/Rail/Cobweb Corridors)
// ============================================================================
void WorldGen::assembleMineshaft(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    const int cx = info.wx, cy = info.wy, cz = info.wz;
    auto bCenter = sampleColumn(cx, cz).biome;
    bool mesa = (bCenter == BiomeID::Badlands || bCenter == BiomeID::Desert || bCenter == BiomeID::Savanna);
    BlockID plank = mesa ? Blocks::DarkOakPlanks : Blocks::OakPlanks;
    BlockID fence = mesa ? Blocks::DarkOakFence : Blocks::OakFence;

    // 1. MineShaftRoom (11x5x11 dirt vault floor, arched ceiling)
    for (int x = -5; x <= 5; ++x) {
        for (int z = -5; z <= 5; ++z) {
            out.addVoxel(cx + x, cy - 1, cz + z, Blocks::Dirt, 0, false);
            for (int y = 0; y <= 3; ++y) out.addVoxel(cx + x, cy + y, cz + z, Blocks::Air, 0, false);
        }
    }

    // 2. Branching Corridors N/S/E/W with oak/dark-oak supports, fences, rails, torches, cobwebs & chests
    auto buildCorridor = [&](int sx, int sy, int sz, int dx, int dz, int segs) {
        int px = -dz, pz = dx; // perpendicular
        for (int s = 0; s < segs * 5; ++s) {
            int wx = sx + dx * s;
            int wz = sz + dz * s;
            for (int w = -1; w <= 1; ++w) {
                int bx = wx + px * w, bz = wz + pz * w;
                out.addVoxel(bx, sy - 1, bz, plank, 0, false);
                out.addVoxel(bx, sy, bz, Blocks::Air, 0, false);
                out.addVoxel(bx, sy + 1, bz, Blocks::Air, 0, false);
                out.addVoxel(bx, sy + 2, bz, Blocks::Air, 0, false);
            }
            out.addVoxel(wx, sy, wz, Blocks::Rail, 0, false);
            if (s % 5 == 2) {
                out.addVoxel(wx - px, sy, wz - pz, fence, 0, false);
                out.addVoxel(wx - px, sy + 1, wz - pz, fence, 0, false);
                out.addVoxel(wx + px, sy, wz + pz, fence, 0, false);
                out.addVoxel(wx + px, sy + 1, wz + pz, fence, 0, false);
                for (int w = -1; w <= 1; ++w) {
                    out.addVoxel(wx + px * w, sy + 2, wz + pz * w, plank, 0, false);
                }
                if (s % 10 == 2) {
                    out.addVoxel(wx, sy + 1, wz, Blocks::Torch, 0, false);
                } else if ((hash3D(wx, sy, wz, seed_) % 3) == 0) {
                    out.addVoxel(wx - px, sy + 1, wz - pz, Blocks::Cobweb, 0, false);
                }
            }
            if (s == segs * 5 - 3 && (hash3D(wx, s, wz, seed_) % 2 == 0)) {
                out.addVoxel(wx + px, sy, wz + pz, Blocks::Chest, 0, false);
            }
        }
    };

    buildCorridor(cx, cy, cz - 6, 0, -1, 5);
    buildCorridor(cx, cy, cz + 6, 0, 1, 5);
    buildCorridor(cx - 6, cy, cz, -1, 0, 4);
    buildCorridor(cx + 6, cy, cz, 1, 0, 4);
    buildCorridor(cx - 14, cy, cz - 14, 0, 1, 4);
}

// ============================================================================
// 8. IGLOO (Mojang REAL .nbt: igloo/top + optional middle shafts + bottom)
// ============================================================================
void WorldGen::assembleIgloo(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    int rot = static_cast<int>(info.variantHash & 3);
    int topY = std::clamp(info.wy - 1, SEA_LEVEL + 1, CHUNK_H - 12);
    stampNbtPiece(out, "igloo/top", info.wx - 3, topY, info.wz - 4, rot, reg, info.variantHash, false, info.wy, true);

    // 50% of Mojang Igloos have the secret ladder shaft & laboratory basement!
    if ((info.variantHash >> 8) % 2 == 0) {
        int midCount = 1 + static_cast<int>((info.variantHash >> 10) % 5);
        int curY = topY - 3;
        for (int i = 0; i < midCount; ++i) {
            int ox = 2, oz = 4, rx, rz;
            NbtStructureLibrary::rotatePos(ox, oz, 7, 8, rot, rx, rz);
            stampNbtPiece(out, "igloo/middle", info.wx - 3 + rx, curY, info.wz - 4 + rz, rot, reg, info.variantHash, false, info.wy, true);
            curY -= 3;
        }
        int bx = 0, bz = 2, rbx, rbz;
        NbtStructureLibrary::rotatePos(bx, bz, 7, 8, rot, rbx, rbz);
        stampNbtPiece(out, "igloo/bottom", info.wx - 3 + rbx, curY, info.wz - 4 + rbz, rot, reg, info.variantHash, false, info.wy, true);
    }
}

// ============================================================================
// 9. END CITY (Mojang REAL .nbt modules: base_floor, floors, fat_tower, bridge, ship!)
// ============================================================================
void WorldGen::assembleEndCity(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    int cx = info.wx, cy = info.wy, cz = info.wz;
    int rot = static_cast<int>(info.variantHash & 3);

    // Base Tower House Tree using Mojang's exact end_city .nbt parts
    stampNbtPiece(out, "end_city/base_floor", cx - 5, cy, cz - 5, rot, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/second_floor_1", cx - 6, cy + 4, cz - 6, rot, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/third_floor_1", cx - 7, cy + 12, cz - 7, rot, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/third_roof", cx - 8, cy + 20, cz - 8, rot, reg, info.variantHash, false, cy, false);

    // Bridge arm leading east to Fat Tower + Ship
    for (int seg = 0; seg < 4; ++seg) {
        stampNbtPiece(out, "end_city/bridge_piece", cx + 7 + seg * 4, cy + 12, cz - 2, 1, reg, info.variantHash, false, cy, false);
    }
    stampNbtPiece(out, "end_city/fat_tower_base", cx + 23, cy + 8, cz - 6, 0, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/fat_tower_middle", cx + 23, cy + 12, cz - 6, 0, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/fat_tower_top", cx + 21, cy + 20, cz - 8, 0, reg, info.variantHash, false, cy, false);

    // Bridge arm north to tall Tower + Top Spire
    stampNbtPiece(out, "end_city/bridge_steep_stairs", cx - 2, cy + 12, cz - 11, 0, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/tower_base", cx - 3, cy + 16, cz - 18, 0, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/tower_piece", cx - 3, cy + 23, cz - 18, 0, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/tower_piece", cx - 3, cy + 27, cz - 18, 0, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/tower_top", cx - 4, cy + 31, cz - 19, 0, reg, info.variantHash, false, cy, false);

    // Authentic Mojang End Ship floating off west pier
    stampNbtPiece(out, "end_city/bridge_piece", cx - 11, cy + 12, cz - 2, 3, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/bridge_end", cx - 15, cy + 12, cz - 2, 3, reg, info.variantHash, false, cy, false);
    stampNbtPiece(out, "end_city/ship", cx - 36, cy + 15, cz - 6, 1, reg, info.variantHash, false, cy, false);
}

// ============================================================================
// 10. WOODLAND MANSION (Mojang REAL woodland_mansion/*.nbt rooms on 8x8 grid)
// ============================================================================
void WorldGen::assembleWoodlandMansion(AssembledStructure& out, const StructureInfo& info, const BlockRegistry& reg) const {
    const int cx = info.wx, cy = info.wy, cz = info.wz;
    const uint32_t h = info.variantHash;

    // Deep Cobblestone foundation under 36x32 mansion footprint
    for (int dx = -16; dx <= 19; ++dx) {
        for (int dz = -16; dz <= 15; ++dz) {
            int sy = static_cast<int>(std::floor(sampleColumn(cx + dx, cz + dz).baseHeight));
            for (int wy = std::max(40, sy - 5); wy <= cy; ++wy) {
                out.addVoxel(cx + dx, wy, cz + dz, Blocks::Cobblestone, 0, false);
            }
        }
    }

    // Place Mojang's grand Entrance Foyer + 1x2 / 2x2 / 1x1 interior room .nbt modules
    stampNbtPiece(out, "woodland_mansion/entrance", cx - 10, cy, cz - 16, 0, reg, h, false, cy, true);

    static constexpr const char* k1x1[] = {"woodland_mansion/1x1_a1", "woodland_mansion/1x1_a2", "woodland_mansion/1x1_a3", "woodland_mansion/1x1_a4", "woodland_mansion/1x1_b1", "woodland_mansion/1x1_b2"};
    static constexpr const char* k1x2[] = {"woodland_mansion/1x2_a1", "woodland_mansion/1x2_a2", "woodland_mansion/1x2_b1", "woodland_mansion/1x2_c1", "woodland_mansion/1x2_c_stairs", "woodland_mansion/1x2_d1", "woodland_mansion/1x2_d_stairs"};
    static constexpr const char* k2x2[] = {"woodland_mansion/2x2_a1", "woodland_mansion/2x2_a2", "woodland_mansion/2x2_b1", "woodland_mansion/2x2_b2", "woodland_mansion/2x2_s1"};

    // Ground floor (cy) & Second floor (cy + 8) room wings using real Mojang .nbt templates
    stampNbtPiece(out, k2x2[(h >> 2) % 5], cx - 15, cy, cz, 0, reg, h + 1, false, cy, true);
    stampNbtPiece(out, k1x2[(h >> 5) % 7], cx + 1, cy, cz, 0, reg, h + 2, false, cy, true);
    stampNbtPiece(out, k1x1[(h >> 8) % 6], cx + 9, cy, cz, 0, reg, h + 3, false, cy, true);
    stampNbtPiece(out, k1x1[(h >> 11) % 6], cx + 9, cy, cz + 8, 1, reg, h + 4, false, cy, true);

    stampNbtPiece(out, "woodland_mansion/corridor_floor", cx - 1, cy, cz, 0, reg, h, false, cy, true);
    stampNbtPiece(out, k2x2[(h >> 13) % 5], cx - 15, cy + 8, cz, 2, reg, h + 5, false, cy, true);
    stampNbtPiece(out, k1x2[(h >> 16) % 7], cx + 1, cy + 8, cz, 0, reg, h + 6, false, cy, true);
    stampNbtPiece(out, k1x1[(h >> 19) % 6], cx + 9, cy + 8, cz, 0, reg, h + 7, false, cy, true);

    // Perimeter dark oak + cobblestone exterior walls & peaked roof ridge enclosing assembled rooms
    BlockID paneId = reg.findBlockByName("glass_pane");
    if (paneId == Blocks::Air) paneId = Blocks::Glass;
    for (int y = cy + 1; y <= cy + 15; ++y) {
        for (int dx = -16; dx <= 16; ++dx) {
            out.addVoxel(cx + dx, y, cz + 15, (y == cy + 1 || y == cy + 8) ? Blocks::DarkOakLog : Blocks::DarkOakPlanks, 0, false);
            if (y % 4 == 2 && std::abs(dx) % 4 == 2) out.addVoxel(cx + dx, y, cz + 15, paneId, 0, false);
        }
        for (int dz = -15; dz <= 15; ++dz) {
            for (int wx : {cx - 16, cx + 16}) {
                out.addVoxel(wx, y, cz + dz, Blocks::DarkOakPlanks, 0, false);
                if (y % 4 == 2 && std::abs(dz) % 4 == 2) out.addVoxel(wx, y, cz + dz, paneId, 0, false);
            }
        }
    }
    for (int step = 0; step <= 8; ++step) {
        int ry = cy + 16 + step / 2;
        for (int dx = -16 + step; dx <= 16 - step; ++dx) {
            for (int dz = 0; dz <= 15; ++dz) {
                if (dx == -16 + step || dx == 16 - step || step == 8 || dz == 0 || dz == 15) {
                    out.addVoxel(cx + dx, ry, cz + dz, step == 0 ? Blocks::Cobblestone : Blocks::DarkOakPlanks, 0, false);
                }
            }
        }
    }
}

} // namespace mc
