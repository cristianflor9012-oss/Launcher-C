#include "world/ChunkMesher.hpp"

#include <algorithm>
#include <cmath>

namespace mc {

namespace {

inline uint32_t packRGBA8(float r, float g, float b, float a) {
    uint32_t R = static_cast<uint32_t>(std::clamp(r * 255.0f, 0.0f, 255.0f));
    uint32_t G = static_cast<uint32_t>(std::clamp(g * 255.0f, 0.0f, 255.0f));
    uint32_t B = static_cast<uint32_t>(std::clamp(b * 255.0f, 0.0f, 255.0f));
    uint32_t A = static_cast<uint32_t>(std::clamp(a * 255.0f, 0.0f, 255.0f));
    return (A << 24) | (B << 16) | (G << 8) | R;
}

inline uint32_t packLight(float sky01, float blk01, uint8_t flags, float extra01 = 1.0f) {
    uint32_t S = static_cast<uint32_t>(std::clamp(std::round(sky01 * 255.0f), 0.0f, 255.0f));
    uint32_t B = static_cast<uint32_t>(std::clamp(std::round(blk01 * 255.0f), 0.0f, 255.0f));
    uint32_t F = static_cast<uint32_t>(flags);
    uint32_t E = static_cast<uint32_t>(std::clamp(std::round(extra01 * 255.0f), 0.0f, 255.0f));
    return (E << 24) | (F << 16) | (B << 8) | S;
}

float directionalShade(FaceDir d) {
    switch (d) {
        case FaceDir::Up:    return 1.00f;
        case FaceDir::North:
        case FaceDir::South: return 0.84f;
        case FaceDir::East:
        case FaceDir::West:  return 0.70f;
        case FaceDir::Down:  return 0.54f;
        default:             return 0.90f;
    }
}

void faceOffset(FaceDir d, int& dx, int& dy, int& dz) {
    dx = dy = dz = 0;
    switch (d) {
        case FaceDir::Down:  dy = -1; break;
        case FaceDir::Up:    dy =  1; break;
        case FaceDir::North: dz = -1; break;
        case FaceDir::South: dz =  1; break;
        case FaceDir::West:  dx = -1; break;
        case FaceDir::East:  dx =  1; break;
        default: break;
    }
}

glm::vec3 computeTint(TintType tint, int lx, int lz, const ChunkNeighborView& neighbors, const BiomeRegistry& biomes) {
    if (tint == TintType::None) return glm::vec3(1.0f);
    if (tint == TintType::Spruce || tint == TintType::Birch) {
        return resolveBlockTint(tint, glm::vec3(1.0f), glm::vec3(1.0f));
    }

    // 3x3 smooth biome blend
    glm::vec3 acc(0.0f);
    for (int oz = -1; oz <= 1; ++oz) {
        for (int ox = -1; ox <= 1; ++ox) {
            const auto& b = biomes.get(neighbors.getBiome(lx + ox, lz + oz));
            acc += resolveBlockTint(tint, b.grassColor, b.foliageColor, b.waterColor);
        }
    }
    return acc / 9.0f;
}

} // namespace

BlockID ChunkNeighborView::getBlock(int lx, int y, int lz) const {
    if (y < 0 || y >= CHUNK_H) return Blocks::Air;
    int cx = 1, cz = 1;
    if (lx < 0) { cx = 0; lx += CHUNK_W; }
    else if (lx >= CHUNK_W) { cx = 2; lx -= CHUNK_W; }
    if (lz < 0) { cz = 0; lz += CHUNK_D; }
    else if (lz >= CHUNK_D) { cz = 2; lz -= CHUNK_D; }
    const Chunk* c = grid[cz * 3 + cx];
    if (!c) return Blocks::Air;
    return c->getBlock(lx, y, lz);
}

uint8_t ChunkNeighborView::getMeta(int lx, int y, int lz) const {
    if (y < 0 || y >= CHUNK_H) return 0;
    int cx = 1, cz = 1;
    if (lx < 0) { cx = 0; lx += CHUNK_W; }
    else if (lx >= CHUNK_W) { cx = 2; lx -= CHUNK_W; }
    if (lz < 0) { cz = 0; lz += CHUNK_D; }
    else if (lz >= CHUNK_D) { cz = 2; lz -= CHUNK_D; }
    const Chunk* c = grid[cz * 3 + cx];
    if (!c) return 0;
    return c->getMeta(lx, y, lz);
}

bool ChunkNeighborView::isWaterAt(int lx, int y, int lz, const BlockRegistry& blocks) const {
    BlockID bid = getBlock(lx, y, lz);
    if (bid == Blocks::Water) return true;
    if (bid == Blocks::Air || bid == Blocks::Lava) return false;
    uint8_t m = getMeta(lx, y, lz);
    return isMetaWaterlogged(m) && blocks.isWaterloggable(bid, m);
}

uint8_t ChunkNeighborView::getSkyLight(int lx, int y, int lz) const {
    if (y < 0) return 0;
    if (y >= CHUNK_H) return 15;
    int cx = 1, cz = 1;
    if (lx < 0) { cx = 0; lx += CHUNK_W; }
    else if (lx >= CHUNK_W) { cx = 2; lx -= CHUNK_W; }
    if (lz < 0) { cz = 0; lz += CHUNK_D; }
    else if (lz >= CHUNK_D) { cz = 2; lz -= CHUNK_D; }
    const Chunk* c = grid[cz * 3 + cx];
    if (!c) return 15;
    return c->getSkyLight(lx, y, lz);
}

uint8_t ChunkNeighborView::getBlockLight(int lx, int y, int lz) const {
    if (y < 0 || y >= CHUNK_H) return 0;
    int cx = 1, cz = 1;
    if (lx < 0) { cx = 0; lx += CHUNK_W; }
    else if (lx >= CHUNK_W) { cx = 2; lx -= CHUNK_W; }
    if (lz < 0) { cz = 0; lz += CHUNK_D; }
    else if (lz >= CHUNK_D) { cz = 2; lz -= CHUNK_D; }
    const Chunk* c = grid[cz * 3 + cx];
    if (!c) return 0;
    return c->getBlockLight(lx, y, lz);
}

BiomeID ChunkNeighborView::getBiome(int lx, int lz) const {
    int cx = 1, cz = 1;
    if (lx < 0) { cx = 0; lx += CHUNK_W; }
    else if (lx >= CHUNK_W) { cx = 2; lx -= CHUNK_W; }
    if (lz < 0) { cz = 0; lz += CHUNK_D; }
    else if (lz >= CHUNK_D) { cz = 2; lz -= CHUNK_D; }
    const Chunk* c = grid[cz * 3 + cx];
    if (!c) return BiomeID::Plains;
    return c->getBiome(lx, lz);
}

void ChunkMesher::buildMesh(Chunk& chunk, const ChunkNeighborView& neighbors,
                            const BlockRegistry& blocks, const BiomeRegistry& biomes,
                            bool smoothLighting) {
    std::vector<ChunkVertex> opaqueVerts;
    std::vector<ChunkVertex> waterVerts;
    std::vector<glm::ivec3> endPortals;
    opaqueVerts.reserve(16384);
    waterVerts.reserve(2048);

    const float baseX = static_cast<float>(chunk.coord().x * CHUNK_W);
    const float baseZ = static_cast<float>(chunk.coord().z * CHUNK_D);

    auto isOpaqueAt = [&](int lx, int y, int lz) -> bool {
        return blocks.get(neighbors.getBlock(lx, y, lz)).opaque;
    };

    for (int y = 0; y < CHUNK_H; ++y) {
        for (int z = 0; z < CHUNK_D; ++z) {
            for (int x = 0; x < CHUNK_W; ++x) {
                BlockID bid = chunk.getBlock(x, y, z);
                if (bid == Blocks::Air) continue;

                if (bid == Blocks::EndPortal) {
                    endPortals.push_back({static_cast<int>(baseX) + x, y, static_cast<int>(baseZ) + z});
                    continue;
                }
                const BlockDef& def = blocks.get(bid);
                if (def.layer == RenderLayer::None) continue;

                bool isFluid = (def.layer == RenderLayer::Fluid);
                bool isTranslucent = (def.layer == RenderLayer::Translucent) || isFluid;
                auto& target = isTranslucent ? waterVerts : opaqueVerts;

                uint8_t rawMeta = chunk.getMeta(x, y, z);
                uint8_t meta = rawMeta & META_STATE_MASK;
                bool isWaterlogged = (!isFluid && blocks.isWaterloggable(bid, meta) && isMetaWaterlogged(rawMeta));

                glm::vec3 biomeTint = computeTint(def.tint, x, z, neighbors, biomes);
                float alpha = (bid == Blocks::Water) ? 0.78f : ((bid == Blocks::Ice) ? 0.85f : 1.0f);
                uint8_t flags = 0;
                if (def.lightEmit > 0) flags |= 1;

                if (isFluid || isWaterlogged) {
                    const BlockID fBid = isFluid ? bid : Blocks::Water;
                    const BlockDef& fDef = isFluid ? def : blocks.get(Blocks::Water);
                    const glm::vec3 fluidTint = isFluid ? biomeTint : computeTint(fDef.tint, x, z, neighbors, biomes);
                    const float fluidAlpha = (fBid == Blocks::Water) ? 0.78f : 1.0f;
                    const uint8_t fFlags = (fDef.lightEmit > 0) ? 1 : 0;
                    const uint8_t fFall = (fBid == Blocks::Water) ? 8 : 15;
                    auto hasNeighborChunkAt = [&](int lx, int lz) -> bool {
                        int cx = 1, cz = 1;
                        if (lx < 0) cx = 0;
                        else if (lx >= CHUNK_W) cx = 2;
                        if (lz < 0) cz = 0;
                        else if (lz >= CHUNK_D) cz = 2;
                        return neighbors.grid[cz * 3 + cx] != nullptr;
                    };
                    auto sameFluidAt = [&](int lx, int cy, int lz) -> bool {
                        return (fBid == Blocks::Water)
                            ? neighbors.isWaterAt(lx, cy, lz, blocks)
                            : (neighbors.getBlock(lx, cy, lz) == fBid);
                    };
                    auto fluidMetaAt = [&](int lx, int cy, int lz) -> uint8_t {
                        BlockID nb = neighbors.getBlock(lx, cy, lz);
                        if (nb == fBid) return neighbors.getMeta(lx, cy, lz);
                        return 0; // Waterlogged block behaves as source
                    };

                    auto metaToHeight = [&](uint8_t m) -> float {
                        if (m == 0 || m >= fFall) return 8.0f / 9.0f;
                        if (fBid == Blocks::Water) return static_cast<float>(8 - (m & 7)) / 9.0f;
                        return std::clamp((8.5f - 0.85f * static_cast<float>(std::min<int>(m, 9))) / 9.0f, 0.08f, 8.0f / 9.0f);
                    };

                    auto ownFluidHeight = [&](int lx, int cy, int lz) -> float {
                        if (!sameFluidAt(lx, cy, lz)) return 0.0f;
                        if (sameFluidAt(lx, cy + 1, lz)) return 1.0f;
                        return metaToHeight(fluidMetaAt(lx, cy, lz));
                    };

                    auto cornerHeight = [&](int vx, int vz) -> float {
                        float sum = 0.0f;
                        float weight = 0.0f;
                        for (int oz = -1; oz <= 0; ++oz) {
                            for (int ox = -1; ox <= 0; ++ox) {
                                int cx = vx + ox, cz = vz + oz;
                                if (!hasNeighborChunkAt(cx, cz)) {
                                    sum += 8.0f / 9.0f;
                                    weight += 1.0f;
                                    continue;
                                }
                                if (sameFluidAt(cx, y + 1, cz)) {
                                    return 1.0f;
                                }
                                BlockID cb = neighbors.getBlock(cx, y, cz);
                                if (sameFluidAt(cx, y, cz)) {
                                    uint8_t cm = fluidMetaAt(cx, y, cz);
                                    float ch = metaToHeight(cm);
                                    if (cm == 0 || cm >= fFall) {
                                        sum += ch * 10.0f;
                                        weight += 10.0f;
                                    }
                                    sum += ch;
                                    weight += 1.0f;
                                } else if (!blocks.get(cb).solid) {
                                    weight += 1.0f;
                                }
                            }
                        }
                        return (weight > 0.0f) ? std::clamp(sum / weight, 0.03f, 1.0f) : (8.0f / 9.0f);
                    };

                    float h00 = cornerHeight(x, z);
                    float h10 = cornerHeight(x + 1, z);
                    float h11 = cornerHeight(x + 1, z + 1);
                    float h01 = cornerHeight(x, z + 1);

                    // Horizontal flow direction for flowing top UV orientation
                    float myH = ownFluidHeight(x, y, z);
                    float fx = 0.0f, fz = 0.0f;
                    static constexpr int kDX[4] = {1, -1, 0, 0};
                    static constexpr int kDZ[4] = {0, 0, 1, -1};
                    for (int d = 0; d < 4; ++d) {
                        int nx = x + kDX[d], nz = z + kDZ[d];
                        if (!hasNeighborChunkAt(nx, nz)) continue;
                        BlockID nb = neighbors.getBlock(nx, y, nz);
                        if (sameFluidAt(nx, y, nz)) {
                            float nh = ownFluidHeight(nx, y, nz);
                            float diff = myH - nh;
                            fx += static_cast<float>(kDX[d]) * diff;
                            fz += static_cast<float>(kDZ[d]) * diff;
                        } else if (!blocks.get(nb).solid) {
                            if (sameFluidAt(nx, y - 1, nz)) {
                                fx += static_cast<float>(kDX[d]) * (myH + 8.0f / 9.0f);
                                fz += static_cast<float>(kDZ[d]) * (myH + 8.0f / 9.0f);
                            } else if (y > 1 && !blocks.get(neighbors.getBlock(nx, y - 1, nz)).solid) {
                                fx += static_cast<float>(kDX[d]) * myH;
                                fz += static_cast<float>(kDZ[d]) * myH;
                            }
                        }
                    }

                    float flowLen = std::hypot(fx, fz);
                    bool flowingTop = (flowLen > 1e-4f);
                    int stillLayer = fDef.iconTexLayer;
                    int flowLayer = (fDef.fluidFlowLayer >= 0) ? fDef.fluidFlowLayer : stillLayer;

                    auto emitFluidQuad = [&](const std::array<glm::vec3, 4>& posArr,
                                             const std::array<glm::vec2, 4>& uvArr,
                                             int texLayer, FaceDir shadeFace,
                                             int sx, int sy, int sz, bool twoSidedTop) {
                        uint8_t sLight = neighbors.getSkyLight(sx, sy, sz);
                        uint8_t bLight = std::max(fDef.lightEmit, neighbors.getBlockLight(sx, sy, sz));
                        float sh = (fDef.lightEmit > 0) ? 1.0f : directionalShade(shadeFace);
                        std::array<ChunkVertex, 4> wv{};
                        uint32_t col = packRGBA8(fluidTint.r * sh, fluidTint.g * sh, fluidTint.b * sh, fluidAlpha);
                        uint32_t lgt = packLight(static_cast<float>(sLight) / 15.0f, static_cast<float>(bLight) / 15.0f, fFlags);
                        for (int i = 0; i < 4; ++i) {
                            wv[i].pos = glm::vec3(baseX + x + posArr[i].x, static_cast<float>(y) + posArr[i].y, baseZ + z + posArr[i].z);
                            wv[i].uv = uvArr[i];
                            wv[i].texLayer = static_cast<float>(texLayer);
                            wv[i].colorRGBA = col;
                            wv[i].lightData = lgt;
                        }
                        waterVerts.push_back(wv[0]);
                        waterVerts.push_back(wv[1]);
                        waterVerts.push_back(wv[2]);
                        waterVerts.push_back(wv[0]);
                        waterVerts.push_back(wv[2]);
                        waterVerts.push_back(wv[3]);
                        if (twoSidedTop) {
                            waterVerts.push_back(wv[0]);
                            waterVerts.push_back(wv[2]);
                            waterVerts.push_back(wv[1]);
                            waterVerts.push_back(wv[0]);
                            waterVerts.push_back(wv[3]);
                            waterVerts.push_back(wv[2]);
                        }
                    };

                    // Top face (with smooth corner heights + oriented flow UVs)
                    if (!sameFluidAt(x, y + 1, z) && !blocks.get(neighbors.getBlock(x, y + 1, z)).opaque) {
                        std::array<glm::vec3, 4> topPos = {
                            glm::vec3(0.0f, h00, 0.0f),
                            glm::vec3(0.0f, h01, 1.0f),
                            glm::vec3(1.0f, h11, 1.0f),
                            glm::vec3(1.0f, h10, 0.0f)
                        };
                        std::array<glm::vec2, 4> topUV = {
                            glm::vec2(0.0f, 0.0f), glm::vec2(0.0f, 1.0f),
                            glm::vec2(1.0f, 1.0f), glm::vec2(1.0f, 0.0f)
                        };
                        if (flowingTop) {
                            float nfx = fx / flowLen;
                            float nfz = fz / flowLen;
                            for (int i = 0; i < 4; ++i) {
                                float dx = topPos[i].x - 0.5f;
                                float dz = topPos[i].z - 0.5f;
                                topUV[i] = glm::vec2(0.5f + (dx * nfz - dz * nfx),
                                                     0.5f + (dx * nfx + dz * nfz));
                            }
                        }
                        emitFluidQuad(topPos, topUV, flowingTop ? flowLayer : stillLayer,
                                      FaceDir::Up, x, y + 1, z, fBid == Blocks::Water);
                    }

                    // Bottom face
                    if (y > 0) {
                        BlockID bb = neighbors.getBlock(x, y - 1, z);
                        if (!sameFluidAt(x, y - 1, z) && !blocks.get(bb).opaque) {
                            emitFluidQuad({glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 0.0f, 0.0f),
                                           glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 1.0f)},
                                          {glm::vec2(0.0f, 0.0f), glm::vec2(0.0f, 1.0f),
                                           glm::vec2(1.0f, 1.0f), glm::vec2(1.0f, 0.0f)},
                                          stillLayer, FaceDir::Down, x, y - 1, z, false);
                        }
                    }

                    // Side faces (cascades & flowing rims aligned seamlessly to top corners)
                    auto checkSide = [&](int nx, int nz, FaceDir fd,
                                         const glm::vec3& p0, const glm::vec3& p1,
                                         const glm::vec3& p2, const glm::vec3& p3,
                                         float hL, float hR) {
                        BlockID nb = neighbors.getBlock(nx, y, nz);
                        if (sameFluidAt(nx, y, nz) || blocks.get(nb).opaque) return;
                        emitFluidQuad({p0, p1, p2, p3},
                                      {glm::vec2(0.0f, 1.0f - hL), glm::vec2(0.0f, 1.0f),
                                       glm::vec2(1.0f, 1.0f),      glm::vec2(1.0f, 1.0f - hR)},
                                      flowLayer, fd, nx, y, nz, false);
                    };
                    checkSide(x, z - 1, FaceDir::North,
                              glm::vec3(1.0f, h10, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f),
                              glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, h00, 0.0f), h10, h00);
                    checkSide(x, z + 1, FaceDir::South,
                              glm::vec3(0.0f, h01, 1.0f), glm::vec3(0.0f, 0.0f, 1.0f),
                              glm::vec3(1.0f, 0.0f, 1.0f), glm::vec3(1.0f, h11, 1.0f), h01, h11);
                    checkSide(x - 1, z, FaceDir::West,
                              glm::vec3(0.0f, h00, 0.0f), glm::vec3(0.0f, 0.0f, 0.0f),
                              glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, h01, 1.0f), h00, h01);
                    checkSide(x + 1, z, FaceDir::East,
                              glm::vec3(1.0f, h11, 1.0f), glm::vec3(1.0f, 0.0f, 1.0f),
                              glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(1.0f, h10, 0.0f), h11, h10);

                    if (isFluid) continue;
                }

                bool fluidAirAbove = false;

                auto computeStairShape = [&]() -> uint8_t {
                    // dir: 0=N(-Z), 1=S(+Z), 2=W(-X), 3=E(+X)
                    static constexpr int kDX[4] = {0, 0, -1, 1};
                    static constexpr int kDZ[4] = {-1, 1, 0, 0};
                    static constexpr int kOpp[4] = {1, 0, 3, 2};
                    static constexpr int kCCW[4] = {2, 3, 1, 0};
                    static constexpr int kCW[4] = {3, 2, 0, 1};
                    uint8_t half = (meta & 0x04);
                    uint8_t dir = (meta & 0x03);
                    auto matchStair = [&](int sx, int sy, int sz, uint8_t& outDir) -> bool {
                        BlockID nb = neighbors.getBlock(sx, sy, sz);
                        if (blocks.get(nb).shapeKind != BlockShapeKind::Stairs) return false;
                        uint8_t nm = neighbors.getMeta(sx, sy, sz);
                        if ((nm & 0x04) != half) return false;
                        outDir = (nm & 0x03);
                        return true;
                    };
                    uint8_t nd = 0;
                    if (matchStair(x + kDX[dir], y, z + kDZ[dir], nd) && nd != dir && nd != kOpp[dir]) {
                        uint8_t sideDir = 0;
                        if (nd == kCCW[dir]) {
                            if (!matchStair(x + kDX[kCW[dir]], y, z + kDZ[kCW[dir]], sideDir) || sideDir != dir) return 1; // inner_left
                        } else if (nd == kCW[dir]) {
                            if (!matchStair(x + kDX[kCCW[dir]], y, z + kDZ[kCCW[dir]], sideDir) || sideDir != dir) return 2; // inner_right
                        }
                    }
                    if (matchStair(x - kDX[dir], y, z - kDZ[dir], nd) && nd != dir && nd != kOpp[dir]) {
                        uint8_t sideDir = 0;
                        if (nd == kCCW[dir]) {
                            if (!matchStair(x + kDX[kCW[dir]], y, z + kDZ[kCW[dir]], sideDir) || sideDir != dir) return 3; // outer_left
                        } else if (nd == kCW[dir]) {
                            if (!matchStair(x + kDX[kCCW[dir]], y, z + kDZ[kCCW[dir]], sideDir) || sideDir != dir) return 4; // outer_right
                        }
                    }
                    return 0;
                };

                auto emitQuad = [&](const BakedQuad& q, bool allowAO, bool grassCompositeSide = false) {
                    bool isCompositeSide = grassCompositeSide && q.shadeDir != FaceDir::Up && q.shadeDir != FaceDir::Down;
                    if (isCompositeSide && q.tintIndex < 0) {
                        return; // Base dirt quad merged cleanly into the single overlay quad in CHUNK_FRAG
                    }
                    int nx = 0, ny = 0, nz = 0;
                    if (q.cullFace != FaceDir::None) {
                        faceOffset(q.cullFace, nx, ny, nz);
                        BlockID nbid = neighbors.getBlock(x + nx, y + ny, z + nz);
                        const BlockDef& ndef = blocks.get(nbid);
                        if (ndef.opaque) return;
                        if (def.cullSameType && nbid == bid) return;
                    }

                    // Sample light at adjacent open space (or self for non-culled interiors like cross flowers)
                    int lxSample = (q.cullFace != FaceDir::None) ? (x + nx) : x;
                    int lySample = (q.cullFace != FaceDir::None) ? (y + ny) : y;
                    int lzSample = (q.cullFace != FaceDir::None) ? (z + nz) : z;
                    uint8_t baseSky = neighbors.getSkyLight(lxSample, lySample, lzSample);
                    uint8_t baseBlk = std::max(def.lightEmit, neighbors.getBlockLight(lxSample, lySample, lzSample));

                    glm::vec3 quadTint = (q.tintIndex >= 0) ? biomeTint : glm::vec3(1.0f);
                    float shade = (def.lightEmit > 0 || !q.shade) ? 1.0f : directionalShade(q.shadeDir);

                    std::array<ChunkVertex, 4> cv{};
                    std::array<float, 4> aoVals{1.0f, 1.0f, 1.0f, 1.0f};

                    for (int v = 0; v < 4; ++v) {
                        glm::vec3 p = q.pos[v];
                        if (fluidAirAbove && p.y > 0.9f) {
                            p.y = 0.875f;
                        }

                        float ao = 1.0f;
                        float vSky = static_cast<float>(baseSky) / 15.0f;
                        float vBlk = static_cast<float>(baseBlk) / 15.0f;

                        if (smoothLighting && allowAO && q.cullFace != FaceDir::None && !isFluid) {
                            int sx = (p.x > 0.5f) ? 1 : -1;
                            int sy = (p.y > 0.5f) ? 1 : -1;
                            int sz = (p.z > 0.5f) ? 1 : -1;

                            int s1 = 0, s2 = 0, diag = 0;
                            int ax = x + nx, ay = y + ny, az = z + nz;

                            std::array<glm::ivec3, 3> sidePos{};
                            if (ny != 0) {
                                sidePos[0] = {ax + sx, ay, az};
                                sidePos[1] = {ax, ay, az + sz};
                                sidePos[2] = {ax + sx, ay, az + sz};
                            } else if (nz != 0) {
                                sidePos[0] = {ax + sx, ay, az};
                                sidePos[1] = {ax, ay + sy, az};
                                sidePos[2] = {ax + sx, ay + sy, az};
                            } else {
                                sidePos[0] = {ax, ay + sy, az};
                                sidePos[1] = {ax, ay, az + sz};
                                sidePos[2] = {ax, ay + sy, az + sz};
                            }

                            s1 = isOpaqueAt(sidePos[0].x, sidePos[0].y, sidePos[0].z) ? 1 : 0;
                            s2 = isOpaqueAt(sidePos[1].x, sidePos[1].y, sidePos[1].z) ? 1 : 0;
                            diag = isOpaqueAt(sidePos[2].x, sidePos[2].y, sidePos[2].z) ? 1 : 0;

                            if (def.lightEmit == 0) {
                                int occ = (s1 && s2) ? 3 : (s1 + s2 + diag);
                                static constexpr float aoCurve[4] = {1.00f, 0.83f, 0.67f, 0.50f};
                                ao = aoCurve[occ];
                            }

                            // Real Minecraft smooth light blending across 4 neighboring air cells
                            float cSky = static_cast<float>(baseSky);
                            float cBlk = static_cast<float>(baseBlk);
                            auto sampleSky = [&](int i, bool blocked) -> float {
                                if (blocked) return cSky;
                                return static_cast<float>(neighbors.getSkyLight(sidePos[i].x, sidePos[i].y, sidePos[i].z));
                            };
                            auto sampleBlk = [&](int i, bool blocked) -> float {
                                if (blocked) return cBlk;
                                return static_cast<float>(neighbors.getBlockLight(sidePos[i].x, sidePos[i].y, sidePos[i].z));
                            };

                            bool diagBlocked = (s1 && s2) || (diag != 0);
                            float skySum = cSky + sampleSky(0, s1 != 0) + sampleSky(1, s2 != 0) + sampleSky(2, diagBlocked);
                            float blkSum = cBlk + sampleBlk(0, s1 != 0) + sampleBlk(1, s2 != 0) + sampleBlk(2, diagBlocked);
                            vSky = skySum * (0.25f / 15.0f);
                            vBlk = std::max(static_cast<float>(def.lightEmit) / 15.0f, blkSum * (0.25f / 15.0f));
                        }

                        aoVals[v] = ao;
                        float factor = shade * ao;
                        uint8_t qFlags = isCompositeSide ? static_cast<uint8_t>(flags | 4u) : flags;
                        cv[v].pos = glm::vec3(baseX + x + p.x, static_cast<float>(y) + p.y, baseZ + z + p.z);
                        cv[v].uv = q.uv[v];
                        cv[v].texLayer = static_cast<float>(q.textureLayer);
                        cv[v].colorRGBA = packRGBA8(quadTint.r * factor, quadTint.g * factor, quadTint.b * factor, alpha);
                        cv[v].lightData = packLight(vSky, vBlk, qFlags, factor);
                    }

                    // Flip quad triangulation diagonal if needed to prevent AO anisotropy
                    if (aoVals[0] + aoVals[2] > aoVals[1] + aoVals[3]) {
                        target.push_back(cv[0]);
                        target.push_back(cv[1]);
                        target.push_back(cv[2]);
                        target.push_back(cv[0]);
                        target.push_back(cv[2]);
                        target.push_back(cv[3]);
                    } else {
                        target.push_back(cv[1]);
                        target.push_back(cv[2]);
                        target.push_back(cv[3]);
                        target.push_back(cv[1]);
                        target.push_back(cv[3]);
                        target.push_back(cv[0]);
                    }
                };

                if (blocks.hasMultipart(bid)) {
                    const MultipartBlockModels& mp = blocks.getMultipart(bid);
                    int8_t cn = blocks.canConnect(neighbors.getBlock(x, y, z - 1), def.shapeKind) ? 1 : 0;
                    int8_t cs = blocks.canConnect(neighbors.getBlock(x, y, z + 1), def.shapeKind) ? 1 : 0;
                    int8_t cw = blocks.canConnect(neighbors.getBlock(x - 1, y, z), def.shapeKind) ? 1 : 0;
                    int8_t ce = blocks.canConnect(neighbors.getBlock(x + 1, y, z), def.shapeKind) ? 1 : 0;
                    int8_t cup = 1;
                    if (mp.isWall) {
                        BlockID above = neighbors.getBlock(x, y + 1, z);
                        bool aboveSolid = blocks.get(above).solid;
                        if (aboveSolid) {
                            if (cn) cn = 2;
                            if (cs) cs = 2;
                            if (cw) cw = 2;
                            if (ce) ce = 2;
                        }
                        bool straightNS = (cn > 0 && cs > 0 && cw == 0 && ce == 0);
                        bool straightEW = (cn == 0 && cs == 0 && cw > 0 && ce > 0);
                        cup = (above == Blocks::Air && (straightNS || straightEW)) ? 0 : 1;
                    }
                    for (const auto& cl : mp.clauses) {
                        if (cl.matches(cn, cs, cw, ce, cup)) {
                            for (const BakedQuad& q : cl.model.quads) {
                                emitQuad(q, cl.model.ambientOcclusion);
                            }
                        }
                    }
                } else {
                    uint8_t stairShape = (def.shapeKind == BlockShapeKind::Stairs) ? computeStairShape() : 0;
                    const BakedModel& model = blocks.getDynamicModel(bid, meta, stairShape);
                    bool grassCompositeSide = false;
                    if (bid == Blocks::GrassBlock) {
                        for (const BakedQuad& mq : model.quads) {
                            if (mq.tintIndex >= 0 && mq.shadeDir != FaceDir::Up && mq.shadeDir != FaceDir::Down) {
                                grassCompositeSide = true;
                                break;
                            }
                        }
                    }
                    for (const BakedQuad& q : model.quads) {
                        emitQuad(q, model.ambientOcclusion, grassCompositeSide);
                    }
                }
            }
        }
    }

    chunk.pendingOpaque = std::move(opaqueVerts);
    chunk.pendingWater = std::move(waterVerts);
    chunk.pendingEndPortals = std::move(endPortals);
    chunk.hasPendingMesh.store(true);
    chunk.meshDirty.store(false);
    chunk.state.store(ChunkState::Ready);
}

} // namespace mc
