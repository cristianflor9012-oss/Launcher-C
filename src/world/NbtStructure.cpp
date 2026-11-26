#include "world/NbtStructure.hpp"
#include "core/Logger.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <nlohmann/json.hpp>
#include <zlib.h>

namespace mc {

namespace {

inline int floorDiv16(int a) {
    int q = a / 16;
    if (a < 0 && (a % 16) != 0) --q;
    return q;
}

inline uint8_t floorMod16u(int a) {
    int r = a % 16;
    if (r < 0) r += 16;
    return static_cast<uint8_t>(r);
}

bool gunzipFile(const std::filesystem::path& path, std::vector<uint8_t>& outBytes) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in.is_open()) return false;
    std::streamsize sz = in.tellg();
    if (sz <= 0) return false;
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> compressed(static_cast<size_t>(sz));
    if (!in.read(reinterpret_cast<char*>(compressed.data()), sz)) return false;

    // Check if gzip magic (1f 8b) or zlib header
    if (compressed.size() >= 2 && compressed[0] == 0x1f && compressed[1] == 0x8b) {
        z_stream zs{};
        zs.next_in = compressed.data();
        zs.avail_in = static_cast<uInt>(compressed.size());
        if (inflateInit2(&zs, 16 + MAX_WBITS) != Z_OK) return false;

        std::array<uint8_t, 16384> buf{};
        int ret = Z_OK;
        do {
            zs.next_out = buf.data();
            zs.avail_out = static_cast<uInt>(buf.size());
            ret = inflate(&zs, 0);
            if (outBytes.size() < zs.total_out) {
                size_t have = buf.size() - zs.avail_out;
                outBytes.insert(outBytes.end(), buf.data(), buf.data() + have);
            }
        } while (ret == Z_OK);
        inflateEnd(&zs);
        return ret == Z_STREAM_END;
    }

    outBytes = std::move(compressed);
    return true;
}

class NbtCursor {
public:
    explicit NbtCursor(const std::vector<uint8_t>& data) : data_(data.data()), size_(data.size()) {}

    bool ok() const { return !err_; }
    size_t pos() const { return pos_; }
    size_t size() const { return size_; }

    uint8_t u8() {
        if (pos_ + 1 > size_) { err_ = true; return 0; }
        return data_[pos_++];
    }

    int16_t i16() {
        if (pos_ + 2 > size_) { err_ = true; return 0; }
        int16_t v = static_cast<int16_t>((static_cast<uint16_t>(data_[pos_]) << 8) | data_[pos_ + 1]);
        pos_ += 2;
        return v;
    }

    uint16_t u16() {
        return static_cast<uint16_t>(i16());
    }

    int32_t i32() {
        if (pos_ + 4 > size_) { err_ = true; return 0; }
        uint32_t v = (static_cast<uint32_t>(data_[pos_]) << 24) |
                     (static_cast<uint32_t>(data_[pos_ + 1]) << 16) |
                     (static_cast<uint32_t>(data_[pos_ + 2]) << 8) |
                     static_cast<uint32_t>(data_[pos_ + 3]);
        pos_ += 4;
        return static_cast<int32_t>(v);
    }

    std::string str() {
        uint16_t len = u16();
        if (err_ || pos_ + len > size_) { err_ = true; return ""; }
        std::string s(reinterpret_cast<const char*>(data_ + pos_), len);
        pos_ += len;
        return s;
    }

    void skipBytes(size_t n) {
        if (pos_ + n > size_) { err_ = true; pos_ = size_; return; }
        pos_ += n;
    }

    void skipTag(uint8_t tid) {
        if (err_) return;
        switch (tid) {
            case 0: break;
            case 1: skipBytes(1); break;
            case 2: skipBytes(2); break;
            case 3:
            case 5: skipBytes(4); break;
            case 4:
            case 6: skipBytes(8); break;
            case 7: { int32_t l = i32(); if (l > 0) skipBytes(static_cast<size_t>(l)); break; }
            case 8: { uint16_t l = u16(); skipBytes(l); break; }
            case 9: {
                uint8_t et = u8();
                int32_t l = i32();
                if (et != 0 && l > 0) {
                    for (int32_t i = 0; i < l && ok(); ++i) skipTag(et);
                }
                break;
            }
            case 10: {
                while (ok()) {
                    uint8_t ct = u8();
                    if (ct == 0) break;
                    (void)str();
                    skipTag(ct);
                }
                break;
            }
            case 11: { int32_t l = i32(); if (l > 0) skipBytes(static_cast<size_t>(l) * 4); break; }
            case 12: { int32_t l = i32(); if (l > 0) skipBytes(static_cast<size_t>(l) * 8); break; }
            default: err_ = true; break;
        }
    }

private:
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t pos_ = 0;
    bool err_ = false;
};

int dirNameToFacingMeta(const std::string& f) {
    if (f == "north") return 0;
    if (f == "south") return 1;
    if (f == "west")  return 2;
    if (f == "east")  return 3;
    return 0;
}

} // namespace

std::string NbtPaletteEntry::getProp(const std::string& k) const {
    for (const auto& kv : props) {
        if (kv.key == k) return kv.val;
    }
    return "";
}

void AssembledStructure::addVoxel(int wx, int wy, int wz, BlockID bid, uint8_t meta, bool replaceOnlyAir) {
    if (wy < 1 || wy >= CHUNK_H) return;
    if (buckets.empty()) {
        minX = maxX = wx;
        minZ = maxZ = wz;
    } else {
        minX = std::min(minX, wx);
        maxX = std::max(maxX, wx);
        minZ = std::min(minZ, wz);
        maxZ = std::max(maxZ, wz);
    }
    ChunkCoord cc{floorDiv16(wx), floorDiv16(wz)};
    StructureVoxel v;
    v.lx = floorMod16u(wx);
    v.lz = floorMod16u(wz);
    v.wy = static_cast<int16_t>(wy);
    v.bid = bid;
    v.meta = meta;
    v.flags = replaceOnlyAir ? 1 : 0;
    buckets[cc].push_back(v);
}

void AssembledStructure::applyToChunk(Chunk& chunk) const {
    auto it = buckets.find(chunk.coord());
    if (it == buckets.end()) return;
    for (const auto& v : it->second) {
        if (v.flags & 1) {
            BlockID cur = chunk.getBlock(v.lx, v.wy, v.lz);
            if (cur != Blocks::Air && cur != Blocks::ShortGrass &&
                cur != Blocks::Fern && cur != Blocks::SnowLayer) {
                continue;
            }
        }
        chunk.setBlock(v.lx, v.wy, v.lz, v.bid, v.meta);
    }
}

void NbtStructureLibrary::init(const std::filesystem::path& mcDataDir) {
    std::unique_lock<std::shared_mutex> lock(cacheMutex_);
    dataDir_ = mcDataDir;
    templates_.clear();
    pools_.clear();
}

std::string NbtStructureLibrary::stripNs(const std::string& s) {
    if (s.rfind("minecraft:", 0) == 0) return s.substr(10);
    return s;
}

bool NbtStructureLibrary::loadNbtFromFile(const std::filesystem::path& p, NbtTemplate& out) {
    std::vector<uint8_t> raw;
    if (!gunzipFile(p, raw)) return false;

    NbtCursor cur(raw);
    uint8_t rootType = cur.u8();
    if (rootType != 10 || !cur.ok()) return false;
    (void)cur.str(); // root name

    auto readPaletteList = [&](std::vector<NbtPaletteEntry>& dst) {
        uint8_t et = cur.u8();
        int32_t len = cur.i32();
        if (et == 10 && len > 0) {
            dst.reserve(static_cast<size_t>(len));
            for (int32_t i = 0; i < len && cur.ok(); ++i) {
                NbtPaletteEntry entry;
                while (cur.ok()) {
                    uint8_t ct = cur.u8();
                    if (ct == 0) break;
                    std::string k = cur.str();
                    if ((k == "id" || k == "Name") && ct == 8) {
                        entry.blockName = stripNs(cur.str());
                    } else if ((k == "properties" || k == "Properties") && ct == 10) {
                        while (cur.ok()) {
                            uint8_t pt = cur.u8();
                            if (pt == 0) break;
                            std::string pk = cur.str();
                            if (pt == 8) {
                                entry.props.push_back({std::move(pk), cur.str()});
                            } else {
                                cur.skipTag(pt);
                            }
                        }
                    } else {
                        cur.skipTag(ct);
                    }
                }
                dst.push_back(std::move(entry));
            }
        } else if (len > 0) {
            for (int32_t i = 0; i < len; ++i) cur.skipTag(et);
        }
    };

    while (cur.ok()) {
        uint8_t tid = cur.u8();
        if (tid == 0) break;
        std::string field = cur.str();

        if (field == "size" && tid == 9) {
            uint8_t et = cur.u8();
            int32_t len = cur.i32();
            if (et == 3 && len >= 3) {
                out.sizeX = cur.i32();
                out.sizeY = cur.i32();
                out.sizeZ = cur.i32();
                for (int32_t i = 3; i < len; ++i) cur.i32();
            } else if (len > 0) {
                for (int32_t i = 0; i < len; ++i) cur.skipTag(et);
            }
        } else if (field == "palette" && tid == 9) {
            readPaletteList(out.palette);
        } else if (field == "palettes" && tid == 9) {
            uint8_t outerEt = cur.u8();
            int32_t outerLen = cur.i32();
            if (outerEt == 9 && outerLen > 0) {
                out.palettes.reserve(static_cast<size_t>(outerLen));
                for (int32_t pIdx = 0; pIdx < outerLen && cur.ok(); ++pIdx) {
                    std::vector<NbtPaletteEntry> pal;
                    readPaletteList(pal);
                    out.palettes.push_back(std::move(pal));
                }
                if (out.palette.empty() && !out.palettes.empty()) {
                    out.palette = out.palettes[0];
                }
            } else if (outerLen > 0) {
                for (int32_t i = 0; i < outerLen; ++i) cur.skipTag(outerEt);
            }
        } else if (field == "blocks" && tid == 9) {
            uint8_t et = cur.u8();
            int32_t len = cur.i32();
            if (et == 10 && len > 0) {
                out.blocks.reserve(static_cast<size_t>(len));
                for (int32_t i = 0; i < len && cur.ok(); ++i) {
                    NbtBlockEntry b;
                    while (cur.ok()) {
                        uint8_t ct = cur.u8();
                        if (ct == 0) break;
                        std::string k = cur.str();
                        if (k == "state" && ct == 3) {
                            b.paletteIdx = cur.i32();
                        } else if (k == "pos" && tid == 9 && ct == 9) {
                            uint8_t pet = cur.u8();
                            int32_t plen = cur.i32();
                            if (pet == 3 && plen >= 3) {
                                b.x = cur.i32();
                                b.y = cur.i32();
                                b.z = cur.i32();
                                for (int32_t q = 3; q < plen; ++q) cur.i32();
                            } else if (plen > 0) {
                                for (int32_t q = 0; q < plen; ++q) cur.skipTag(pet);
                            }
                        } else if (k == "nbt" && ct == 10) {
                            std::string nid;
                            NbtJigsawInfo ji;
                            while (cur.ok()) {
                                uint8_t nt = cur.u8();
                                if (nt == 0) break;
                                std::string nk = cur.str();
                                if (nt == 8) {
                                    std::string nv = cur.str();
                                    if (nk == "id") nid = stripNs(nv);
                                    else if (nk == "name") ji.name = stripNs(nv);
                                    else if (nk == "target") ji.target = stripNs(nv);
                                    else if (nk == "pool") ji.pool = stripNs(nv);
                                    else if (nk == "joint") ji.joint = nv;
                                    else if (nk == "final_state") ji.finalState = nv;
                                } else {
                                    cur.skipTag(nt);
                                }
                            }
                            if (nid == "jigsaw") {
                                b.hasJigsaw = true;
                                b.jigsaw = std::move(ji);
                            }
                        } else {
                            cur.skipTag(ct);
                        }
                    }
                    if (b.hasJigsaw) out.jigsaws.push_back(b);
                    out.blocks.push_back(std::move(b));
                }
            } else if (len > 0) {
                for (int32_t i = 0; i < len; ++i) cur.skipTag(et);
            }
        } else {
            cur.skipTag(tid);
        }
    }

    out.valid = cur.ok() && out.sizeX > 0 && out.sizeY > 0 && out.sizeZ > 0 && !out.palette.empty();
    return out.valid;
}

const NbtTemplate* NbtStructureLibrary::getTemplate(const std::string& resourceLoc) {
    std::string key = stripNs(resourceLoc);
    {
        std::shared_lock<std::shared_mutex> lock(cacheMutex_);
        auto it = templates_.find(key);
        if (it != templates_.end()) return it->second.valid ? &it->second : nullptr;
    }

    std::filesystem::path p = dataDir_ / "structure" / (key + ".nbt");
    NbtTemplate tpl;
    loadNbtFromFile(p, tpl);

    std::unique_lock<std::shared_mutex> lock(cacheMutex_);
    auto [ins, _] = templates_.emplace(key, std::move(tpl));
    return ins->second.valid ? &ins->second : nullptr;
}

const TemplatePool* NbtStructureLibrary::getPool(const std::string& poolLoc) {
    std::string key = stripNs(poolLoc);
    if (key.empty() || key == "empty") return nullptr;
    {
        std::shared_lock<std::shared_mutex> lock(cacheMutex_);
        auto it = pools_.find(key);
        if (it != pools_.end()) return it->second.valid ? &it->second : nullptr;
    }

    TemplatePool pool;
    std::filesystem::path p = dataDir_ / "worldgen" / "template_pool" / (key + ".json");
    if (std::filesystem::is_regular_file(p)) {
        try {
            std::ifstream in(p);
            nlohmann::json j;
            in >> j;
            pool.fallback = stripNs(j.value("fallback", "empty"));
            if (j.contains("elements") && j["elements"].is_array()) {
                for (const auto& ej : j["elements"]) {
                    int w = std::max(1, ej.value("weight", 1));
                    if (!ej.contains("element") || !ej["element"].is_object()) continue;
                    const auto& el = ej["element"];
                    TemplatePoolElement item;
                    if (el.contains("location") && el["location"].is_string()) {
                        item.location = stripNs(el["location"].get<std::string>());
                        if (el.contains("processors") && el["processors"].is_string()) {
                            item.processors = stripNs(el["processors"].get<std::string>());
                        }
                        item.terrainMatching = (el.value("projection", "rigid") == "terrain_matching");
                    } else if (el.contains("elements") && el["elements"].is_array()) {
                        for (const auto& sub : el["elements"]) {
                            if (sub.contains("location") && sub["location"].is_string()) {
                                std::string subLoc = stripNs(sub["location"].get<std::string>());
                                std::string subProc;
                                if (sub.contains("processors") && sub["processors"].is_string()) {
                                    subProc = stripNs(sub["processors"].get<std::string>());
                                }
                                if (item.location.empty()) {
                                    item.location = std::move(subLoc);
                                    item.processors = std::move(subProc);
                                    item.terrainMatching = (sub.value("projection", "rigid") == "terrain_matching");
                                } else {
                                    item.extraLocations.push_back({std::move(subLoc), std::move(subProc)});
                                }
                            }
                        }
                    }
                    if (item.location.empty()) continue;
                    item.weight = w;
                    pool.totalWeight += w;
                    pool.elements.push_back(std::move(item));
                }
            }
            pool.valid = !pool.elements.empty();
        } catch (...) {
        }
    }

    std::unique_lock<std::shared_mutex> lock(cacheMutex_);
    auto [ins, _] = pools_.emplace(key, std::move(pool));
    return ins->second.valid ? &ins->second : nullptr;
}

void NbtStructureLibrary::rotatePos(int x, int z, int sx, int sz, int rot, int& outX, int& outZ) {
    switch (rot & 3) {
        case 1: outX = sz - 1 - z; outZ = x; break;           // CW 90
        case 2: outX = sx - 1 - x; outZ = sz - 1 - z; break;  // 180
        case 3: outX = z; outZ = sx - 1 - x; break;           // CCW 90
        default: outX = x; outZ = z; break;                   // NONE
    }
}

void NbtStructureLibrary::rotatedSize(int sx, int sz, int rot, int& outSX, int& outSZ) {
    if ((rot & 1) != 0) { outSX = sz; outSZ = sx; }
    else { outSX = sx; outSZ = sz; }
}

void NbtStructureLibrary::facingToOffset(const std::string& dir, int& dx, int& dy, int& dz) {
    dx = dy = dz = 0;
    if (dir == "north") dz = -1;
    else if (dir == "south") dz = 1;
    else if (dir == "west") dx = -1;
    else if (dir == "east") dx = 1;
    else if (dir == "up") dy = 1;
    else if (dir == "down") dy = -1;
}

std::string NbtStructureLibrary::rotateFacing(const std::string& facing, int rot) {
    static constexpr const char* kCycle[4] = {"north", "east", "south", "west"};
    int idx = -1;
    for (int i = 0; i < 4; ++i) {
        if (facing == kCycle[i]) { idx = i; break; }
    }
    if (idx < 0) return facing;
    return kCycle[(idx + (rot & 3)) & 3];
}

std::string NbtStructureLibrary::rotateOrientation(const std::string& orient, int rot) {
    size_t us = orient.find('_');
    if (us == std::string::npos) return orient;
    std::string front = orient.substr(0, us);
    std::string top = orient.substr(us + 1);
    return rotateFacing(front, rot) + "_" + rotateFacing(top, rot);
}

NbtPaletteEntry NbtStructureLibrary::parseBlockStateString(const std::string& str) {
    NbtPaletteEntry entry;
    size_t br = str.find('[');
    std::string rawName = (br == std::string::npos) ? str : str.substr(0, br);
    entry.blockName = stripNs(rawName);
    if (br != std::string::npos) {
        size_t endBr = str.find(']', br);
        std::string inner = (endBr == std::string::npos) ? str.substr(br + 1) : str.substr(br + 1, endBr - br - 1);
        size_t pos = 0;
        while (pos < inner.size()) {
            size_t comma = inner.find(',', pos);
            std::string tok = (comma == std::string::npos) ? inner.substr(pos) : inner.substr(pos, comma - pos);
            size_t eq = tok.find('=');
            if (eq != std::string::npos) {
                entry.props.push_back({tok.substr(0, eq), tok.substr(eq + 1)});
            }
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
    }
    return entry;
}

namespace {

std::string mapAliasedBlockName(const NbtPaletteEntry& entry) {
    std::string bname = entry.blockName;
    if (bname.rfind("minecraft:", 0) == 0) bname = bname.substr(10);

    // Direct renames across Java legacy/1.20+ and Bedrock
    static const std::pair<const char*, const char*> kAliases[] = {
        {"grass", "short_grass"},
        {"flowing_water", "water"},
        {"flowing_lava", "lava"},
        {"magma", "magma_block"},
        {"brick_block", "bricks"},
        {"melon_block", "melon"},
        {"nether_brick", "nether_bricks"},
        {"red_nether_brick", "red_nether_bricks"},
        {"hardened_clay", "terracotta"},
        {"wooden_door", "oak_door"},
        {"trapdoor", "oak_trapdoor"},
        {"fence", "oak_fence"},
        {"fence_gate", "oak_fence_gate"},
        {"snow_layer", "snow"},
        {"reeds", "sugar_cane"},
        {"lit_pumpkin", "jack_o_lantern"},
        {"slime", "slime_block"},
        {"web", "cobweb"},
        {"end_bricks", "end_stone_bricks"},
        {"deadbush", "dead_bush"},
        {"mob_spawner", "spawner"},
        {"noteblock", "note_block"},
        {"waterlily", "lily_pad"},
        {"stone_stairs", "cobblestone_stairs"},
        {"lit_furnace", "furnace"},
        {"lit_redstone_ore", "redstone_ore"},
        {"lit_deepslate_redstone_ore", "deepslate_redstone_ore"},
        {"standing_sign", "oak_sign"},
        {"wall_sign", "oak_wall_sign"},
        {"seagrass", "seagrass"},
    };
    for (const auto& [src, dst] : kAliases) {
        if (bname == src) {
            bname = dst;
            break;
        }
    }

    // Bedrock property-based variants
    if (bname == "stone") {
        std::string st = entry.getProp("stone_type");
        if (st == "granite" || st == "diorite" || st == "andesite" ||
            st == "granite_smooth" || st == "diorite_smooth" || st == "andesite_smooth") {
            if (st == "granite_smooth") return "polished_granite";
            if (st == "diorite_smooth") return "polished_diorite";
            if (st == "andesite_smooth") return "polished_andesite";
            return st;
        }
    } else if (bname == "planks") {
        std::string wt = entry.getProp("wood_type");
        return (wt.empty() ? "oak" : wt) + "_planks";
    } else if (bname == "log" || bname == "log2") {
        std::string wt = entry.getProp("old_log_type");
        if (wt.empty()) wt = entry.getProp("new_log_type");
        if (wt == "dark_oak" || wt == "acacia" || wt == "spruce" || wt == "birch" || wt == "jungle" || wt == "oak") {
            return wt + "_log";
        }
        return "oak_log";
    } else if (bname == "leaves" || bname == "leaves2") {
        std::string lt = entry.getProp("old_leaf_type");
        if (lt.empty()) lt = entry.getProp("new_leaf_type");
        return (lt.empty() ? "oak" : lt) + "_leaves";
    } else if (bname == "wool" || bname == "concrete" || bname == "concrete_powder" ||
               bname == "stained_glass" || bname == "stained_glass_pane" || bname == "carpet") {
        std::string col = entry.getProp("color");
        if (!col.empty()) {
            if (col == "silver") col = "light_gray";
            if (bname == "carpet") return col + "_carpet";
            return col + "_" + bname;
        }
    } else if (bname == "stained_hardened_clay") {
        std::string col = entry.getProp("color");
        if (!col.empty()) {
            if (col == "silver") col = "light_gray";
            return col + "_terracotta";
        }
        return "terracotta";
    } else if (bname == "tallgrass") {
        std::string t = entry.getProp("tall_grass_type");
        return (t == "fern") ? "fern" : "short_grass";
    } else if (bname == "double_plant") {
        std::string t = entry.getProp("double_plant_type");
        if (t == "sunflower") return "sunflower";
        if (t == "syringa") return "lilac";
        if (t == "rose") return "rose_bush";
        if (t == "paeonia") return "peony";
        if (t == "fern") return "large_fern";
        return "tall_grass";
    } else if (bname == "stonebrick") {
        std::string t = entry.getProp("stone_brick_type");
        if (t == "mossy") return "mossy_stone_bricks";
        if (t == "cracked") return "cracked_stone_bricks";
        if (t == "chiseled") return "chiseled_stone_bricks";
        return "stone_bricks";
    } else if (bname == "dirt") {
        if (entry.getProp("dirt_type") == "coarse") return "coarse_dirt";
    } else if (bname == "sand") {
        if (entry.getProp("sand_type") == "red") return "red_sand";
    } else if (bname == "stone_slab" || bname == "stone_slab2") {
        std::string t = entry.getProp("stone_slab_type");
        if (!t.empty()) {
            if (t == "cobblestone") return "cobblestone_slab";
            if (t == "sandstone") return "sandstone_slab";
            if (t == "stone_brick") return "stone_brick_slab";
            if (t == "brick") return "brick_slab";
            if (t == "nether_brick") return "nether_brick_slab";
            if (t == "quartz") return "quartz_slab";
            if (t == "smooth_stone") return "smooth_stone_slab";
        }
        return "stone_slab";
    } else if (bname == "wooden_slab") {
        std::string wt = entry.getProp("wood_type");
        return (wt.empty() ? "oak" : wt) + "_slab";
    } else if (bname == "bed") {
        return "red_bed";
    }
    return bname;
}

} // namespace

std::pair<BlockID, uint8_t> NbtStructureLibrary::resolveBlockState(const NbtPaletteEntry& entry, int rot, const BlockRegistry& reg) {
    std::string bname = mapAliasedBlockName(entry);
    if (bname == "air" || bname == "cave_air" || bname == "void_air" || bname == "structure_void" || bname == "structure_block") {
        return {Blocks::Air, 0};
    }

    BlockID bid = reg.findBlockByName(bname);
    if (bid == Blocks::Air) {
        if (bname == "water") bid = Blocks::Water;
        else if (bname == "lava") bid = Blocks::Lava;
        else if (bname == "snow") bid = Blocks::SnowLayer;
        else if (bname == "light_weighted_pressure_plate" || bname == "heavy_weighted_pressure_plate") bid = Blocks::StoneSlab;
        else return {Blocks::Air, 0};
    }

    const BlockDef& def = reg.get(bid);
    uint8_t meta = 0;

    std::string facingProp = entry.getProp("facing");
    if (facingProp.empty()) {
        std::string fd = entry.getProp("facing_direction");
        if (fd == "2") facingProp = "north";
        else if (fd == "3") facingProp = "south";
        else if (fd == "4") facingProp = "west";
        else if (fd == "5") facingProp = "east";
        std::string wc = entry.getProp("weirdo_direction");
        if (facingProp.empty() && !wc.empty()) {
            if (wc == "0") facingProp = "east";
            else if (wc == "1") facingProp = "west";
            else if (wc == "2") facingProp = "south";
            else if (wc == "3") facingProp = "north";
        }
        std::string cd = entry.getProp("minecraft:cardinal_direction");
        if (facingProp.empty() && !cd.empty()) facingProp = cd;
    }

    if (def.placement == PlacementType::Axis) {
        std::string ax = entry.getProp("axis");
        if (ax.empty()) ax = entry.getProp("pillar_axis");
        if ((rot & 1) != 0) {
            if (ax == "x") ax = "z";
            else if (ax == "z") ax = "x";
        }
        if (ax == "x") meta = 1;
        else if (ax == "z") meta = 2;
        else meta = 0;
    } else if (def.placement == PlacementType::Slab) {
        std::string tp = entry.getProp("type");
        if (tp == "top" || entry.getProp("top_bit") == "1" || entry.getProp("minecraft:vertical_half") == "top") meta = 1;
        else if (tp == "double") meta = 2;
        else meta = 0;
    } else if (def.placement == PlacementType::Door) {
        std::string facing = rotateFacing(facingProp, rot);
        int fMeta = dirNameToFacingMeta(facing);
        bool upper = (entry.getProp("half") == "upper" || entry.getProp("upper_block_bit") == "1");
        bool open = (entry.getProp("open") == "true" || entry.getProp("open_bit") == "1");
        meta = static_cast<uint8_t>(fMeta | (upper ? 4 : 0) | (open ? 8 : 0));
    } else if (def.placement == PlacementType::Trapdoor) {
        std::string facing = rotateFacing(facingProp, rot);
        int fMeta = dirNameToFacingMeta(facing);
        bool top = (entry.getProp("half") == "top" || entry.getProp("upside_down_bit") == "1");
        bool open = (entry.getProp("open") == "true" || entry.getProp("open_bit") == "1");
        meta = static_cast<uint8_t>(fMeta | (top ? 4 : 0) | (open ? 8 : 0));
    } else if (def.placement == PlacementType::FenceGate) {
        std::string facing = rotateFacing(facingProp, rot);
        int fMeta = dirNameToFacingMeta(facing);
        bool open = (entry.getProp("open") == "true" || entry.getProp("open_bit") == "1");
        meta = static_cast<uint8_t>(fMeta | (open ? 8 : 0));
    } else if (def.placement == PlacementType::Bed) {
        std::string facing = rotateFacing(facingProp, rot);
        int fMeta = dirNameToFacingMeta(facing);
        bool head = (entry.getProp("part") == "head" || entry.getProp("head_piece_bit") == "1");
        meta = static_cast<uint8_t>(fMeta | (head ? 4 : 0));
    } else if (def.placement == PlacementType::Lantern) {
        meta = (entry.getProp("hanging") == "true" || entry.getProp("hanging") == "1") ? 1 : 0;
    } else if (def.placement == PlacementType::Facing4) {
        std::string facing = rotateFacing(facingProp, rot);
        int fMeta = dirNameToFacingMeta(facing);
        if (def.variantCount == 8 && (entry.getProp("half") == "top" || entry.getProp("upside_down_bit") == "1")) {
            fMeta += 4;
        }
        meta = static_cast<uint8_t>(fMeta);
    } else if (bid == Blocks::EndPortalFrame) {
        if (entry.getProp("eye") == "true" || entry.getProp("end_portal_eye_bit") == "1") meta = 1;
    } else if (bid == Blocks::Water || bid == Blocks::Lava) {
        std::string lv = entry.getProp("level");
        if (lv.empty()) lv = entry.getProp("liquid_depth");
        if (!lv.empty()) {
            try { meta = static_cast<uint8_t>(std::clamp(std::stoi(lv), 0, 15)); } catch (...) {}
        }
    }

    if (def.waterloggable && (entry.getProp("waterlogged") == "true" || entry.getProp("waterlogged") == "1")) {
        meta |= META_WATERLOGGED;
    }

    return {bid, meta};
}

std::pair<BlockID, uint8_t> NbtStructureLibrary::resolveLegacyBlock(uint16_t numericId, uint8_t data, const BlockRegistry& reg) {
    static constexpr const char* kColors[16] = {
        "white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
        "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black"
    };
    static constexpr const char* kWood4[4] = {"oak", "spruce", "birch", "jungle"};
    static constexpr const char* kWood6[6] = {"oak", "spruce", "birch", "jungle", "acacia", "dark_oak"};
    uint8_t d4 = data & 0x0Fu;

    auto resolve = [&](const std::string& name, uint8_t m = 0) -> std::pair<BlockID, uint8_t> {
        BlockID bid = reg.findBlockByName(name);
        if (bid == Blocks::Air) return {Blocks::Air, 0};
        return {bid, m};
    };

    switch (numericId) {
        case 0: return {Blocks::Air, 0};
        case 1: {
            static constexpr const char* kStone[] = {"stone", "granite", "polished_granite", "diorite", "polished_diorite", "andesite", "polished_andesite"};
            return resolve(kStone[d4 < 7 ? d4 : 0]);
        }
        case 2: return {Blocks::GrassBlock, 0};
        case 3: return (d4 == 1) ? resolve("coarse_dirt") : (d4 == 2 ? resolve("podzol") : std::pair<BlockID, uint8_t>{Blocks::Dirt, 0});
        case 4: return {Blocks::Cobblestone, 0};
        case 5: return resolve(std::string(kWood6[d4 < 6 ? d4 : 0]) + "_planks");
        case 6: return resolve(std::string(kWood6[(d4 & 7) < 6 ? (d4 & 7) : 0]) + "_sapling");
        case 7: return {Blocks::Bedrock, 0};
        case 8: case 9: return {Blocks::Water, static_cast<uint8_t>(d4 & 7)};
        case 10: case 11: return {Blocks::Lava, static_cast<uint8_t>(d4 & 7)};
        case 12: return (d4 == 1) ? resolve("red_sand") : std::pair<BlockID, uint8_t>{Blocks::Sand, 0};
        case 13: return {Blocks::Gravel, 0};
        case 14: return {Blocks::GoldOre, 0};
        case 15: return {Blocks::IronOre, 0};
        case 16: return {Blocks::CoalOre, 0};
        case 17: {
            uint8_t axisBits = (data >> 2) & 3;
            uint8_t m = (axisBits == 1) ? 1 : (axisBits == 2 ? 2 : 0);
            return resolve(std::string(kWood4[data & 3]) + "_log", m);
        }
        case 18: return resolve(std::string(kWood4[data & 3]) + "_leaves");
        case 19: return (d4 & 1) ? std::pair<BlockID, uint8_t>{Blocks::WetSponge, 0} : std::pair<BlockID, uint8_t>{Blocks::Sponge, 0};
        case 20: return {Blocks::Glass, 0};
        case 21: return {Blocks::LapisOre, 0};
        case 22: return resolve("lapis_block");
        case 24: return {Blocks::Sandstone, 0};
        case 30: return {Blocks::Cobweb, 0};
        case 31: return (d4 == 2) ? resolve("fern") : resolve("short_grass");
        case 32: return resolve("dead_bush");
        case 35: return resolve(std::string(kColors[d4]) + "_wool");
        case 37: return resolve("dandelion");
        case 38: return resolve("poppy");
        case 39: return resolve("brown_mushroom");
        case 40: return resolve("red_mushroom");
        case 41: return {Blocks::GoldBlock, 0};
        case 42: return {Blocks::IronBlock, 0};
        case 43: return {Blocks::SmoothStoneSlab, 2};
        case 44: return {Blocks::SmoothStoneSlab, static_cast<uint8_t>((data & 8) ? 1 : 0)};
        case 45: return resolve("bricks");
        case 46: return {Blocks::TNT, 0};
        case 47: return {Blocks::Bookshelf, 0};
        case 48: return {Blocks::MossyCobblestone, 0};
        case 49: return {Blocks::Obsidian, 0};
        case 50: return {Blocks::Torch, 0};
        case 52: return {Blocks::Spawner, 0};
        case 53: return resolve("oak_stairs", static_cast<uint8_t>((data & 4) | (data & 3)));
        case 54: return {Blocks::Chest, 0};
        case 56: return {Blocks::DiamondOre, 0};
        case 57: return {Blocks::DiamondBlock, 0};
        case 58: return {Blocks::CraftingTable, 0};
        case 60: return resolve("farmland");
        case 61: case 62: return {Blocks::Furnace, 0};
        case 64: return {Blocks::OakDoor, static_cast<uint8_t>((data & 8) ? 4 : 0)};
        case 65: return {Blocks::Ladder, 0};
        case 66: return {Blocks::Rail, 0};
        case 67: return {Blocks::CobblestoneStairs, static_cast<uint8_t>((data & 4) | (data & 3))};
        case 73: case 74: return {Blocks::RedstoneOre, 0};
        case 78: return {Blocks::SnowLayer, 0};
        case 79: return {Blocks::Ice, 0};
        case 80: return {Blocks::SnowBlock, 0};
        case 81: return {Blocks::Cactus, 0};
        case 82: return {Blocks::Clay, 0};
        case 83: return resolve("sugar_cane");
        case 85: return {Blocks::OakFence, 0};
        case 86: return resolve("carved_pumpkin");
        case 87: return {Blocks::Netherrack, 0};
        case 88: return {Blocks::SoulSand, 0};
        case 89: return {Blocks::Glowstone, 0};
        case 90: return {Blocks::NetherPortal, 0};
        case 95: return resolve(std::string(kColors[d4]) + "_stained_glass");
        case 98: return (d4 == 1) ? resolve("mossy_stone_bricks") : (d4 == 2 ? std::pair<BlockID, uint8_t>{Blocks::CrackedStoneBricks, 0} : std::pair<BlockID, uint8_t>{Blocks::StoneBricks, 0});
        case 101: return {Blocks::IronBars, 0};
        case 102: return resolve("glass_pane");
        case 103: return resolve("melon");
        case 106: return {Blocks::Vine, 0};
        case 107: return resolve("oak_fence_gate", (data & 4) ? 8 : 0);
        case 108: return resolve("brick_stairs", static_cast<uint8_t>((data & 4) | (data & 3)));
        case 109: return {Blocks::StoneBrickStairs, static_cast<uint8_t>((data & 4) | (data & 3))};
        case 110: return resolve("mycelium");
        case 111: return resolve("lily_pad");
        case 112: return {Blocks::NetherBricks, 0};
        case 113: return {Blocks::NetherBrickFence, 0};
        case 114: return {Blocks::NetherBrickStairs, static_cast<uint8_t>((data & 4) | (data & 3))};
        case 116: return resolve("enchanting_table");
        case 118: return {Blocks::Cauldron, 0};
        case 119: return {Blocks::EndPortal, 0};
        case 120: return {Blocks::EndPortalFrame, static_cast<uint8_t>((data & 4) ? 1 : 0)};
        case 121: return {Blocks::EndStone, 0};
        case 125: return resolve(std::string(kWood6[data < 6 ? data : 0]) + "_slab", 2);
        case 126: return resolve(std::string(kWood6[(data & 7) < 6 ? (data & 7) : 0]) + "_slab", (data & 8) ? 1 : 0);
        case 128: return {Blocks::SandstoneStairs, static_cast<uint8_t>((data & 4) | (data & 3))};
        case 129: return {Blocks::EmeraldOre, 0};
        case 130: return resolve("ender_chest");
        case 133: return {Blocks::EmeraldBlock, 0};
        case 134: return resolve("spruce_stairs", static_cast<uint8_t>((data & 4) | (data & 3)));
        case 135: return resolve("birch_stairs", static_cast<uint8_t>((data & 4) | (data & 3)));
        case 136: return resolve("jungle_stairs", static_cast<uint8_t>((data & 4) | (data & 3)));
        case 139: return {Blocks::CobblestoneWall, 0};
        case 152: return resolve("redstone_block");
        case 153: return {Blocks::NetherQuartzOre, 0};
        case 155: return resolve("quartz_block");
        case 159: return resolve(std::string(kColors[d4]) + "_terracotta");
        case 161: return resolve((data & 1) ? "dark_oak_leaves" : "acacia_leaves");
        case 162: {
            uint8_t axisBits = (data >> 2) & 3;
            uint8_t m = (axisBits == 1) ? 1 : (axisBits == 2 ? 2 : 0);
            return resolve((data & 1) ? "dark_oak_log" : "acacia_log", m);
        }
        case 163: return resolve("acacia_stairs", static_cast<uint8_t>((data & 4) | (data & 3)));
        case 164: return resolve("dark_oak_stairs", static_cast<uint8_t>((data & 4) | (data & 3)));
        case 165: return resolve("slime_block");
        case 168: return (d4 == 1) ? std::pair<BlockID, uint8_t>{Blocks::PrismarineBricks, 0} : (d4 == 2 ? std::pair<BlockID, uint8_t>{Blocks::DarkPrismarine, 0} : std::pair<BlockID, uint8_t>{Blocks::Prismarine, 0});
        case 169: return {Blocks::SeaLantern, 0};
        case 170: return resolve("hay_block");
        case 172: return {Blocks::Terracotta, 0};
        case 173: return {Blocks::CoalBlock, 0};
        case 174: return {Blocks::PackedIce, 0};
        case 175: return (d4 == 0) ? resolve("sunflower") : resolve("tall_grass");
        case 179: return resolve("red_sandstone");
        case 180: return resolve("red_sandstone_stairs", static_cast<uint8_t>((data & 4) | (data & 3)));
        case 188: return resolve("spruce_fence");
        case 189: return resolve("birch_fence");
        case 190: return resolve("jungle_fence");
        case 191: return {Blocks::DarkOakFence, 0};
        case 192: return resolve("acacia_fence");
        case 201: return {Blocks::PurpurBlock, 0};
        case 206: return {Blocks::EndStoneBricks, 0};
        case 208: return resolve("dirt_path");
        case 213: return {Blocks::MagmaBlock, 0};
        case 214: return {Blocks::NetherWartBlock, 0};
        case 215: return resolve("red_nether_bricks");
        case 251: return resolve(std::string(kColors[d4]) + "_concrete");
        case 252: return resolve(std::string(kColors[d4]) + "_concrete_powder");
        default: return {Blocks::Stone, 0};
    }
}

} // namespace mc
