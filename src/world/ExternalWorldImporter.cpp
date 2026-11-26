#include "world/ExternalWorldImporter.hpp"
#include "core/Logger.hpp"
#include "core/PathUtils.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <map>
#include <nlohmann/json.hpp>
#include <unordered_map>
#include <zlib.h>

#ifdef _WIN32
#include <cstdlib>
#endif

namespace mc {

namespace {

// ============================================================================
// Low-level endian, compression (zlib / gzip / snappy), and ZIP utilities
// ============================================================================

inline uint16_t readU16LE(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline uint32_t readU32LE(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

inline uint64_t readU64LE(const uint8_t* p) {
    return static_cast<uint64_t>(readU32LE(p)) |
           (static_cast<uint64_t>(readU32LE(p + 4)) << 32);
}

inline uint16_t readU16BE(const uint8_t* p) {
    return (static_cast<uint16_t>(p[0]) << 8) | static_cast<uint16_t>(p[1]);
}

inline uint32_t readU32BE(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

inline uint64_t readU64BE(const uint8_t* p) {
    return (static_cast<uint64_t>(readU32BE(p)) << 32) |
           static_cast<uint64_t>(readU32BE(p + 4));
}

inline int floorDiv32(int a) {
    int q = a / 32;
    if (a < 0 && (a % 32) != 0) --q;
    return q;
}

bool readFileBytes(const std::filesystem::path& p, std::vector<uint8_t>& out) {
    std::ifstream in(p, std::ios::binary | std::ios::ate);
    if (!in) return false;
    std::streamsize sz = in.tellg();
    if (sz <= 0) return false;
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(sz));
    return static_cast<bool>(in.read(reinterpret_cast<char*>(out.data()), sz));
}

bool writeFileBytes(const std::filesystem::path& p, const uint8_t* data, size_t len) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::binary);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(len));
    return static_cast<bool>(out);
}

bool decompressZlibWithBits(const uint8_t* src, size_t len, int windowBits, std::vector<uint8_t>& out) {
    out.clear();
    if (!src || len == 0) return false;
    z_stream zs{};
    zs.next_in = const_cast<Bytef*>(src);
    zs.avail_in = static_cast<uInt>(len);
    if (inflateInit2(&zs, windowBits) != Z_OK) return false;

    std::array<uint8_t, 16384> buf{};
    int ret = Z_OK;
    do {
        zs.next_out = buf.data();
        zs.avail_out = static_cast<uInt>(buf.size());
        ret = inflate(&zs, Z_NO_FLUSH);
        size_t have = buf.size() - zs.avail_out;
        if (have > 0) out.insert(out.end(), buf.data(), buf.data() + have);
        if (out.size() > 64ULL * 1024ULL * 1024ULL) {
            inflateEnd(&zs);
            return false;
        }
    } while (ret == Z_OK);
    inflateEnd(&zs);
    return ret == Z_STREAM_END;
}

bool decompressAuto(const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
    if (in.size() >= 2 && in[0] == 0x1F && in[1] == 0x8B) {
        return decompressZlibWithBits(in.data(), in.size(), 16 + MAX_WBITS, out);
    }
    if (in.size() >= 2 && (in[0] & 0x0F) == 0x08 && ((readU16BE(in.data()) % 31) == 0)) {
        if (decompressZlibWithBits(in.data(), in.size(), MAX_WBITS, out)) return true;
    }
    out = in;
    return !out.empty();
}

bool compressZlib(const uint8_t* src, size_t len, std::vector<uint8_t>& out) {
    uLongf bound = compressBound(static_cast<uLong>(len));
    out.resize(bound);
    uLongf destLen = bound;
    if (compress2(out.data(), &destLen, src, static_cast<uLong>(len), 1) != Z_OK) return false;
    out.resize(destLen);
    return true;
}

bool decompressSnappy(const uint8_t* src, size_t len, std::vector<uint8_t>& out) {
    out.clear();
    size_t pos = 0;
    uint64_t expectedLen = 0;
    int shift = 0;
    while (pos < len) {
        uint8_t b = src[pos++];
        expectedLen |= static_cast<uint64_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) break;
        shift += 7;
        if (shift > 35) return false;
    }
    if (expectedLen > 32ULL * 1024ULL * 1024ULL) return false;
    out.reserve(static_cast<size_t>(expectedLen));

    while (pos < len) {
        uint8_t tag = src[pos++];
        uint8_t kind = tag & 0x03;
        if (kind == 0) {
            uint32_t litLen = static_cast<uint32_t>(tag >> 2);
            if (litLen < 60) {
                litLen += 1;
            } else {
                uint32_t extraBytes = litLen - 59; // 1..4
                if (pos + extraBytes > len) return false;
                litLen = 0;
                for (uint32_t i = 0; i < extraBytes; ++i) {
                    litLen |= static_cast<uint32_t>(src[pos++]) << (i * 8);
                }
                litLen += 1;
            }
            if (pos + litLen > len) return false;
            out.insert(out.end(), src + pos, src + pos + litLen);
            pos += litLen;
        } else {
            uint32_t copyLen = 0;
            uint32_t offset = 0;
            if (kind == 1) {
                if (pos + 1 > len) return false;
                copyLen = ((tag >> 2) & 0x07) + 4;
                offset = ((static_cast<uint32_t>(tag & 0xE0)) << 3) | src[pos++];
            } else if (kind == 2) {
                if (pos + 2 > len) return false;
                copyLen = (tag >> 2) + 1;
                offset = readU16LE(src + pos);
                pos += 2;
            } else {
                if (pos + 4 > len) return false;
                copyLen = (tag >> 2) + 1;
                offset = readU32LE(src + pos);
                pos += 4;
            }
            if (offset == 0 || offset > out.size()) return false;
            for (uint32_t i = 0; i < copyLen; ++i) {
                uint8_t byteVal = out[out.size() - offset];
                out.push_back(byteVal);
            }
        }
    }
    return out.size() == expectedLen;
}

bool readVarint32(const uint8_t*& p, const uint8_t* end, uint32_t& out) {
    out = 0;
    for (int shift = 0; shift <= 28 && p < end; shift += 7) {
        uint8_t b = *p++;
        out |= static_cast<uint32_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) return true;
    }
    return false;
}

bool readVarint64(const uint8_t*& p, const uint8_t* end, uint64_t& out) {
    out = 0;
    for (int shift = 0; shift <= 63 && p < end; shift += 7) {
        uint8_t b = *p++;
        out |= static_cast<uint64_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0) return true;
    }
    return false;
}

bool isSafeRelPath(const std::string& rel) {
    if (rel.empty() || rel.front() == '/' || rel.front() == '\\') return false;
    if (rel.find("..") != std::string::npos || rel.find(':') != std::string::npos) return false;
    return true;
}

bool extractZipArchive(const std::filesystem::path& zipPath, const std::filesystem::path& dstDir, std::string& outErr) {
    std::ifstream in(zipPath, std::ios::binary | std::ios::ate);
    if (!in) {
        outErr = "No se pudo abrir el archivo comprimido";
        return false;
    }
    const uint64_t fileSize = static_cast<uint64_t>(in.tellg());
    if (fileSize < 22) {
        outErr = "Archivo ZIP demasiado pequeno";
        return false;
    }
    const uint64_t searchStart = (fileSize > 65557ULL) ? (fileSize - 65557ULL) : 0ULL;
    const size_t searchLen = static_cast<size_t>(fileSize - searchStart);
    std::vector<uint8_t> tail(searchLen);
    in.seekg(static_cast<std::streamoff>(searchStart), std::ios::beg);
    in.read(reinterpret_cast<char*>(tail.data()), static_cast<std::streamsize>(searchLen));

    int64_t eocdOffset = -1;
    for (int64_t i = static_cast<int64_t>(searchLen) - 22; i >= 0; --i) {
        if (tail[i] == 0x50 && tail[i + 1] == 0x4B && tail[i + 2] == 0x05 && tail[i + 3] == 0x06) {
            uint16_t commLen = readU16LE(&tail[static_cast<size_t>(i + 20)]);
            if (static_cast<uint64_t>(i) + 22 + commLen == searchLen) {
                eocdOffset = i;
                break;
            }
        }
    }
    if (eocdOffset < 0) {
        outErr = "Firma EOCD ZIP invalida";
        return false;
    }
    const uint8_t* eocd = tail.data() + eocdOffset;
    uint32_t cdSize = readU32LE(eocd + 12);
    uint32_t cdOffset = readU32LE(eocd + 16);
    if (static_cast<uint64_t>(cdOffset) + cdSize > fileSize) {
        outErr = "Directorio central ZIP invalido";
        return false;
    }
    std::vector<uint8_t> cd(cdSize);
    in.seekg(static_cast<std::streamoff>(cdOffset), std::ios::beg);
    in.read(reinterpret_cast<char*>(cd.data()), static_cast<std::streamsize>(cdSize));

    size_t pos = 0;
    int extracted = 0;
    while (pos + 46 <= cd.size()) {
        if (cd[pos] != 0x50 || cd[pos + 1] != 0x4B || cd[pos + 2] != 0x01 || cd[pos + 3] != 0x02) break;
        uint16_t method = readU16LE(cd.data() + pos + 10);
        uint32_t compSize = readU32LE(cd.data() + pos + 20);
        uint32_t uncompSize = readU32LE(cd.data() + pos + 24);
        uint16_t nameLen = readU16LE(cd.data() + pos + 28);
        uint16_t extraLen = readU16LE(cd.data() + pos + 30);
        uint16_t commLen = readU16LE(cd.data() + pos + 32);
        uint32_t localOff = readU32LE(cd.data() + pos + 42);
        if (pos + 46 + nameLen + extraLen + commLen > cd.size()) break;
        std::string name(reinterpret_cast<const char*>(cd.data() + pos + 46), nameLen);
        pos += 46 + nameLen + extraLen + commLen;

        if (name.empty() || name.back() == '/' || !isSafeRelPath(name)) continue;
        uint8_t lhdr[30]{};
        in.seekg(static_cast<std::streamoff>(localOff), std::ios::beg);
        in.read(reinterpret_cast<char*>(lhdr), 30);
        if (!in || lhdr[0] != 0x50 || lhdr[1] != 0x4B || lhdr[2] != 0x03 || lhdr[3] != 0x04) continue;
        uint16_t lNameLen = readU16LE(lhdr + 26);
        uint16_t lExtraLen = readU16LE(lhdr + 28);
        in.seekg(static_cast<std::streamoff>(localOff) + 30 + lNameLen + lExtraLen, std::ios::beg);

        std::vector<uint8_t> comp(compSize);
        if (compSize > 0) in.read(reinterpret_cast<char*>(comp.data()), compSize);

        std::vector<uint8_t> raw;
        if (method == 0) {
            raw = std::move(comp);
        } else if (method == 8) {
            if (!decompressZlibWithBits(comp.data(), comp.size(), -MAX_WBITS, raw)) continue;
        } else {
            continue;
        }
        if (uncompSize > 0 && raw.size() != uncompSize) continue;

        auto outPath = dstDir / std::filesystem::path(name);
        if (writeFileBytes(outPath, raw.data(), raw.size())) {
            ++extracted;
        }
    }
    if (extracted == 0) {
        outErr = "No se encontraron archivos validos dentro del ZIP";
        return false;
    }
    return true;
}

// ============================================================================
// Universal Big-Endian / Little-Endian Binary NBT DOM Reader
// ============================================================================

struct NbtVal {
    uint8_t type = 0;
    int64_t iVal = 0;
    double dVal = 0.0;
    std::string sVal;
    std::vector<uint8_t> byteArr;
    std::vector<int32_t> intArr;
    std::vector<int64_t> longArr;
    std::vector<NbtVal> listVal;
    std::unordered_map<std::string, NbtVal> mapVal;

    const NbtVal* get(const std::string& k) const {
        if (type != 10) return nullptr;
        auto it = mapVal.find(k);
        return (it != mapVal.end()) ? &it->second : nullptr;
    }

    int64_t asLong(int64_t def = 0) const {
        if (type >= 1 && type <= 4) return iVal;
        if (type == 5 || type == 6) return static_cast<int64_t>(dVal);
        return def;
    }

    int asInt(int def = 0) const { return static_cast<int>(asLong(def)); }

    double asDouble(double def = 0.0) const {
        if (type == 5 || type == 6) return dVal;
        if (type >= 1 && type <= 4) return static_cast<double>(iVal);
        return def;
    }

    std::string asString(const std::string& def = "") const {
        if (type == 8) return sVal;
        if (type >= 1 && type <= 4) return std::to_string(iVal);
        if (type == 5 || type == 6) return std::to_string(dVal);
        return def;
    }
};

class NbtParser {
public:
    NbtParser(const uint8_t* data, size_t len, bool bigEndian)
        : d_(data), n_(len), be_(bigEndian) {}

    bool parseRoot(NbtVal& out, size_t* consumedOut = nullptr) {
        uint8_t rootType = u8();
        if (!ok_ || rootType != 10) return false;
        (void)str();
        if (!ok_) return false;
        out = readPayload(10, 0);
        if (consumedOut) *consumedOut = pos_;
        return ok_;
    }

    void seek(size_t p) { pos_ = p; ok_ = (p <= n_); }

private:
    const uint8_t* d_ = nullptr;
    size_t n_ = 0;
    size_t pos_ = 0;
    bool be_ = true;
    bool ok_ = true;

    uint8_t u8() {
        if (pos_ + 1 > n_) { ok_ = false; return 0; }
        return d_[pos_++];
    }

    uint16_t u16() {
        if (pos_ + 2 > n_) { ok_ = false; return 0; }
        uint16_t v = be_ ? readU16BE(d_ + pos_) : readU16LE(d_ + pos_);
        pos_ += 2;
        return v;
    }

    int16_t i16() { return static_cast<int16_t>(u16()); }

    uint32_t u32() {
        if (pos_ + 4 > n_) { ok_ = false; return 0; }
        uint32_t v = be_ ? readU32BE(d_ + pos_) : readU32LE(d_ + pos_);
        pos_ += 4;
        return v;
    }

    int32_t i32() { return static_cast<int32_t>(u32()); }

    int64_t i64() {
        if (pos_ + 8 > n_) { ok_ = false; return 0; }
        uint64_t v = be_ ? readU64BE(d_ + pos_) : readU64LE(d_ + pos_);
        pos_ += 8;
        return static_cast<int64_t>(v);
    }

    float f32() {
        uint32_t raw = u32();
        float f = 0.0f;
        std::memcpy(&f, &raw, 4);
        return f;
    }

    double f64() {
        uint64_t raw = static_cast<uint64_t>(i64());
        double dv = 0.0;
        std::memcpy(&dv, &raw, 8);
        return dv;
    }

    std::string str() {
        uint16_t len = u16();
        if (!ok_ || pos_ + len > n_) { ok_ = false; return {}; }
        std::string s(reinterpret_cast<const char*>(d_ + pos_), len);
        pos_ += len;
        return s;
    }

    NbtVal readPayload(uint8_t type, int depth) {
        NbtVal v;
        v.type = type;
        if (!ok_ || depth > 64) { ok_ = false; return v; }

        switch (type) {
            case 1: v.iVal = static_cast<int8_t>(u8()); break;
            case 2: v.iVal = i16(); break;
            case 3: v.iVal = i32(); break;
            case 4: v.iVal = i64(); break;
            case 5: v.dVal = static_cast<double>(f32()); break;
            case 6: v.dVal = f64(); break;
            case 7: {
                int32_t len = i32();
                if (!ok_ || len < 0 || pos_ + static_cast<size_t>(len) > n_) { ok_ = false; break; }
                v.byteArr.assign(d_ + pos_, d_ + pos_ + len);
                pos_ += static_cast<size_t>(len);
                break;
            }
            case 8: v.sVal = str(); break;
            case 9: {
                uint8_t et = u8();
                int32_t len = i32();
                if (!ok_ || len < 0 || len > 1000000) { ok_ = false; break; }
                v.listVal.reserve(static_cast<size_t>(len));
                for (int32_t i = 0; i < len && ok_; ++i) {
                    v.listVal.push_back(readPayload(et, depth + 1));
                }
                break;
            }
            case 10: {
                while (ok_) {
                    uint8_t ct = u8();
                    if (ct == 0 || !ok_) break;
                    std::string k = str();
                    if (!ok_) break;
                    v.mapVal.emplace(std::move(k), readPayload(ct, depth + 1));
                }
                break;
            }
            case 11: {
                int32_t len = i32();
                if (!ok_ || len < 0 || pos_ + static_cast<size_t>(len) * 4 > n_) { ok_ = false; break; }
                v.intArr.resize(static_cast<size_t>(len));
                for (int32_t i = 0; i < len; ++i) v.intArr[static_cast<size_t>(i)] = i32();
                break;
            }
            case 12: {
                int32_t len = i32();
                if (!ok_ || len < 0 || pos_ + static_cast<size_t>(len) * 8 > n_) { ok_ = false; break; }
                v.longArr.resize(static_cast<size_t>(len));
                for (int32_t i = 0; i < len; ++i) v.longArr[static_cast<size_t>(i)] = i64();
                break;
            }
            default:
                ok_ = false;
                break;
        }
        return v;
    }
};

// ============================================================================
// Item, Palette, Dimension & Folder Utilities
// ============================================================================

std::string stripNs(const std::string& s) {
    if (s.rfind("minecraft:", 0) == 0) return s.substr(10);
    return s;
}

std::string formatCurrentTimestamp() {
    std::time_t nowT = std::time(nullptr);
    char tbuf[32]{};
    std::tm tmLocal{};
    PathUtils::safeLocaltime(nowT, tmLocal);
    std::strftime(tbuf, sizeof(tbuf), "%d/%m/%Y %H:%M", &tmLocal);
    return std::string(tbuf);
}

std::string sanitizeFolderName(const std::string& rawName) {
    std::string clean;
    clean.reserve(rawName.size());
    for (unsigned char c : rawName) {
        if (std::isalnum(c) || c == '_' || c == '-' || c == ' ') {
            clean.push_back(c == ' ' ? '_' : static_cast<char>(c));
        }
    }
    while (!clean.empty() && (clean.front() == '_' || clean.front() == '.')) clean.erase(clean.begin());
    while (!clean.empty() && clean.back() == '_') clean.pop_back();
    return clean.empty() ? "Imported_World" : clean;
}

std::filesystem::path makeUniqueSubdir(const std::filesystem::path& root, const std::string& baseName) {
    std::string base = sanitizeFolderName(baseName);
    auto cand = root / base;
    if (!std::filesystem::exists(cand)) return cand;
    for (int i = 2; i < 1000; ++i) {
        cand = root / (base + "_" + std::to_string(i));
        if (!std::filesystem::exists(cand)) return cand;
    }
    return root / (base + "_" + std::to_string(std::time(nullptr)));
}

int parseJavaDimension(const NbtVal* dimTag) {
    if (!dimTag) return 0;
    if (dimTag->type == 8) {
        std::string ds = stripNs(dimTag->sVal);
        if (ds == "the_nether" || ds == "nether") return 1;
        if (ds == "the_end" || ds == "end") return 2;
        return 0;
    }
    int d = dimTag->asInt(0);
    if (d == -1) return 1;
    if (d == 1) return 2;
    return 0;
}

void extractJavaInventory(const NbtVal& playerTag,
                          std::array<std::pair<std::string, int>, 36>& mainSlots,
                          std::array<std::pair<std::string, int>, 4>& armorSlots,
                          std::pair<std::string, int>& offhandSlot,
                          int& selectedHotbar,
                          int& outItemCount) {
    outItemCount = 0;
    if (const auto* sel = playerTag.get("SelectedItemSlot")) {
        selectedHotbar = std::clamp(sel->asInt(0), 0, 8);
    }

    auto parseItem = [](const NbtVal& itemTag) -> std::pair<std::string, int> {
        const auto* idTag = itemTag.get("id");
        if (!idTag) idTag = itemTag.get("Name");
        if (!idTag || idTag->sVal.empty()) return {"", 0};
        const auto* cTag = itemTag.get("count");
        if (!cTag) cTag = itemTag.get("Count");
        int cnt = cTag ? std::max(1, cTag->asInt(1)) : 1;
        int dmg = 0;
        if (const auto* dTag = itemTag.get("Damage")) dmg = dTag->asInt(0);
        std::string normId = ExternalWorldImporter::normalizeItemId(idTag->sVal, dmg);
        if (normId.empty()) return {"", 0};
        return {normId, cnt};
    };

    if (const auto* invList = playerTag.get("Inventory")) {
        for (const auto& entry : invList->listVal) {
            auto parsed = parseItem(entry);
            if (parsed.first.empty() || parsed.second <= 0) continue;
            const auto* slotTag = entry.get("Slot");
            int rawSlot = slotTag ? slotTag->asInt(-1) : -1;
            int uSlot = rawSlot < 0 ? (rawSlot + 256) : rawSlot;

            if (rawSlot >= 0 && rawSlot < 36) {
                mainSlots[static_cast<size_t>(rawSlot)] = parsed;
                ++outItemCount;
            } else if (rawSlot == 103) {
                armorSlots[0] = parsed; // Helmet
                ++outItemCount;
            } else if (rawSlot == 102) {
                armorSlots[1] = parsed; // Chestplate
                ++outItemCount;
            } else if (rawSlot == 101) {
                armorSlots[2] = parsed; // Leggings
                ++outItemCount;
            } else if (rawSlot == 100) {
                armorSlots[3] = parsed; // Boots
                ++outItemCount;
            } else if (rawSlot == -106 || uSlot == 150) {
                offhandSlot = parsed;
                ++outItemCount;
            }
        }
    }

    // Java 1.21.5+ equipment compound support
    if (const auto* eq = playerTag.get("equipment")) {
        auto applyEq = [&](const char* key, std::pair<std::string, int>& dst) {
            if (const auto* sub = eq->get(key)) {
                auto parsed = parseItem(*sub);
                if (!parsed.first.empty() && parsed.second > 0 && dst.first.empty()) {
                    dst = parsed;
                    ++outItemCount;
                }
            }
        };
        applyEq("head", armorSlots[0]);
        applyEq("chest", armorSlots[1]);
        applyEq("legs", armorSlots[2]);
        applyEq("feet", armorSlots[3]);
        applyEq("offhand", offhandSlot);
    }
}

void writeInventoryJson(const std::filesystem::path& worldDir,
                        const std::array<std::pair<std::string, int>, 36>& mainSlots,
                        const std::array<std::pair<std::string, int>, 4>& armorSlots,
                        const std::pair<std::string, int>& offhandSlot,
                        int selectedHotbar) {
    nlohmann::json invMain = nlohmann::json::array();
    for (const auto& s : mainSlots) {
        invMain.push_back({{"id", s.first}, {"count", s.second}});
    }
    nlohmann::json invArmor = nlohmann::json::array();
    for (const auto& s : armorSlots) {
        invArmor.push_back({{"id", s.first}, {"count", s.second}});
    }
    nlohmann::json inv = {
        {"main", std::move(invMain)},
        {"armor", std::move(invArmor)},
        {"offhand", {{"id", offhandSlot.first}, {"count", offhandSlot.second}}},
        {"selectedHotbar", selectedHotbar}
    };
    std::ofstream out(worldDir / "inventory.json");
    out << inv.dump(2);
}

void writeChestsJson(const std::filesystem::path& worldDir, const std::vector<RawImportedChest>& chests) {
    if (chests.empty()) return;
    nlohmann::json cj = nlohmann::json::array();
    for (const auto& c : chests) {
        nlohmann::json items = nlohmann::json::array();
        for (const auto& s : c.items) {
            if (!s.itemId.empty() && s.count > 0 && s.slot >= 0 && s.slot < 27) {
                items.push_back({{"slot", s.slot}, {"id", s.itemId}, {"count", s.count}});
            }
        }
        cj.push_back({{"x", c.x}, {"y", c.y}, {"z", c.z}, {"dim", c.dim}, {"items", items}});
    }
    std::ofstream out(worldDir / "chests.json");
    out << cj.dump(2);
}

void writeWorldJson(const std::filesystem::path& worldDir,
                    const std::string& displayName,
                    uint64_t seed,
                    int gameMode,
                    int64_t timeOfDay,
                    int64_t totalTicks,
                    const float playerPos[3],
                    float yaw,
                    float pitch,
                    float health,
                    float hunger,
                    int dimension,
                    int worldType,
                    bool dragonDefeated,
                    const std::string& sourceType,
                    int yOffset) {
    nlohmann::json j = {
        {"displayName", displayName},
        {"seed", seed},
        {"gameMode", gameMode},
        {"timeOfDay", timeOfDay},
        {"totalTicks", totalTicks},
        {"lastPlayed", formatCurrentTimestamp()},
        {"playerPos", {playerPos[0], playerPos[1], playerPos[2]}},
        {"playerYaw", yaw},
        {"playerPitch", pitch},
        {"health", health},
        {"hunger", hunger},
        {"dimension", dimension},
        {"worldType", worldType},
        {"keepInventory", false},
        {"dragonDefeated", dragonDefeated},
        {"sourceType", sourceType},
        {"yOffset", yOffset}
    };
    std::ofstream out(worldDir / "world.json");
    out << j.dump(2);
}

struct JavaParsedWorldMeta {
    bool valid = false;
    std::string displayName;
    uint64_t seed = 4219837ULL;
    int gameMode = 0;
    int64_t timeOfDay = 1200;
    int64_t totalTicks = 1200;
    float playerPos[3]{0.5f, 80.0f, 0.5f};
    float yaw = -90.0f;
    float pitch = 0.0f;
    float health = 20.0f;
    float hunger = 20.0f;
    int dimension = 0;
    int worldType = 0;
    bool dragonDefeated = false;
    int yOffset = 0;
    int selectedHotbar = 0;
    int itemsImported = 0;
    std::array<std::pair<std::string, int>, 36> mainSlots{};
    std::array<std::pair<std::string, int>, 4> armorSlots{};
    std::pair<std::string, int> offhandSlot{};
};

bool parseJavaWorldDirMeta(const std::filesystem::path& worldDir, JavaParsedWorldMeta& out) {
    std::vector<uint8_t> comp, raw;
    if (!readFileBytes(worldDir / "level.dat", comp)) return false;
    if (!decompressAuto(comp, raw)) return false;

    NbtVal root;
    NbtParser parser(raw.data(), raw.size(), true);
    if (!parser.parseRoot(root)) return false;
    const NbtVal* data = root.get("Data");
    if (!data || data->type != 10) return false;

    out.valid = true;
    out.displayName = data->get("LevelName") ? data->get("LevelName")->asString() : worldDir.filename().string();
    if (out.displayName.empty()) out.displayName = worldDir.filename().string();

    if (const auto* wgs = data->get("WorldGenSettings")) {
        if (const auto* seedTag = wgs->get("seed")) out.seed = static_cast<uint64_t>(seedTag->asLong(4219837LL));
        if (const auto* dims = wgs->get("dimensions")) {
            const NbtVal* ow = dims->get("minecraft:overworld");
            if (!ow) ow = dims->get("overworld");
            if (ow) {
                if (const auto* gen = ow->get("generator")) {
                    if (const auto* gt = gen->get("type")) {
                        std::string gts = stripNs(gt->asString());
                        if (gts == "flat") out.worldType = 1;
                    }
                }
            }
        }
    }
    if (const auto* rs = data->get("RandomSeed")) {
        out.seed = static_cast<uint64_t>(rs->asLong(4219837LL));
    }

    if (const auto* gname = data->get("generatorName")) {
        if (stripNs(gname->asString()) == "flat") out.worldType = 1;
    }

    int gt = data->get("GameType") ? data->get("GameType")->asInt(0) : 0;
    out.gameMode = (gt == 1 || gt == 3) ? 1 : 0;
    out.totalTicks = data->get("Time") ? data->get("Time")->asLong(1200LL) : 1200LL;
    out.timeOfDay = data->get("DayTime") ? (data->get("DayTime")->asLong(out.totalTicks) % 24000LL) : 1200LL;

    int spawnX = data->get("SpawnX") ? data->get("SpawnX")->asInt(0) : 0;
    int spawnY = data->get("SpawnY") ? data->get("SpawnY")->asInt(80) : 80;
    int spawnZ = data->get("SpawnZ") ? data->get("SpawnZ")->asInt(0) : 0;
    if (const auto* spawnTag = data->get("spawn")) {
        if (const auto* pArr = spawnTag->get("pos")) {
            if (pArr->intArr.size() >= 3) {
                spawnX = pArr->intArr[0];
                spawnY = pArr->intArr[1];
                spawnZ = pArr->intArr[2];
            }
        }
    }
    out.playerPos[0] = static_cast<float>(spawnX) + 0.5f;
    out.playerPos[1] = static_cast<float>(spawnY);
    out.playerPos[2] = static_cast<float>(spawnZ) + 0.5f;

    if (const auto* df = data->get("DragonFight")) {
        if (const auto* dk = df->get("DragonKilled")) {
            if (dk->asInt(0) != 0) out.dragonDefeated = true;
        }
        if (const auto* pk = df->get("PreviouslyKilled")) {
            if (pk->asInt(0) != 0) out.dragonDefeated = true;
        }
    }

    // Read player NBT from Data.Player or newest playerdata/*.dat
    NbtVal playerFileRoot;
    const NbtVal* playerTag = data->get("Player");
    if (!playerTag || playerTag->type != 10) {
        auto pdDir = worldDir / "playerdata";
        if (std::filesystem::is_directory(pdDir)) {
            std::filesystem::path newestFile;
            std::filesystem::file_time_type newestTime{};
            std::error_code ec;
            for (const auto& entry : std::filesystem::directory_iterator(pdDir, ec)) {
                if (!entry.is_regular_file()) continue;
                if (entry.path().extension() != ".dat") continue;
                auto ft = entry.last_write_time(ec);
                if (newestFile.empty() || ft > newestTime) {
                    newestFile = entry.path();
                    newestTime = ft;
                }
            }
            std::vector<uint8_t> pcomp, praw;
            if (!newestFile.empty() && readFileBytes(newestFile, pcomp) && decompressAuto(pcomp, praw)) {
                NbtParser pp(praw.data(), praw.size(), true);
                if (pp.parseRoot(playerFileRoot)) playerTag = &playerFileRoot;
            }
        }
    }

    if (playerTag && playerTag->type == 10) {
        if (const auto* pgt = playerTag->get("playerGameType")) {
            int pMode = pgt->asInt(gt);
            out.gameMode = (pMode == 1 || pMode == 3) ? 1 : 0;
        }
        if (const auto* posList = playerTag->get("Pos"); posList && posList->listVal.size() >= 3) {
            out.playerPos[0] = static_cast<float>(posList->listVal[0].asDouble(out.playerPos[0]));
            out.playerPos[1] = static_cast<float>(posList->listVal[1].asDouble(out.playerPos[1]));
            out.playerPos[2] = static_cast<float>(posList->listVal[2].asDouble(out.playerPos[2]));
        }
        if (const auto* rotList = playerTag->get("Rotation"); rotList && rotList->listVal.size() >= 2) {
            out.yaw = static_cast<float>(rotList->listVal[0].asDouble(-90.0)) - 90.0f;
            out.pitch = std::clamp(static_cast<float>(rotList->listVal[1].asDouble(0.0)), -89.0f, 89.0f);
        }
        out.dimension = parseJavaDimension(playerTag->get("Dimension"));
        out.health = std::clamp(static_cast<float>(playerTag->get("Health") ? playerTag->get("Health")->asDouble(20.0) : 20.0), 1.0f, 20.0f);
        out.hunger = std::clamp(static_cast<float>(playerTag->get("foodLevel") ? playerTag->get("foodLevel")->asDouble(20.0) : 20.0), 0.0f, 20.0f);
        extractJavaInventory(*playerTag, out.mainSlots, out.armorSlots, out.offhandSlot, out.selectedHotbar, out.itemsImported);
    }

    // Shift modern 1.18+ Superflat worlds (whose terrain sits at y = -64..-61) cleanly into [0..255]
    int dataVer = data->get("DataVersion") ? data->get("DataVersion")->asInt(0) : 0;
    if ((out.worldType == 1 && (out.playerPos[1] < 0.0f || spawnY < 0 || dataVer >= 2834)) || out.playerPos[1] < 0.0f) {
        if (out.playerPos[1] < 2.0f || spawnY < 0) {
            out.yOffset = 64;
            out.playerPos[1] += 64.0f;
        }
    }
    out.playerPos[1] = std::clamp(out.playerPos[1], 1.5f, 254.0f);
    return true;
}

// ============================================================================
// Bedrock LevelDB (.ldb + .log) Minimal Pure-C++ Reader
// ============================================================================

struct ParsedBedrockMeta {
    bool valid = false;
    std::string displayName;
    uint64_t seed = 4219837ULL;
    int gameMode = 0;
    int worldType = 0;
    int64_t totalTicks = 1200;
    int64_t timeOfDay = 1200;
    int spawnX = 0, spawnY = 80, spawnZ = 0;
};

bool parseBedrockLevelDat(const std::filesystem::path& worldDir, ParsedBedrockMeta& out) {
    std::vector<uint8_t> buf;
    if (!readFileBytes(worldDir / "level.dat", buf) || buf.size() < 12) return false;

    // Bedrock level.dat begins with [int32 formatVersion][int32 payloadSize] followed by LE NBT.
    uint32_t ver = readU32LE(buf.data());
    uint32_t payloadSz = readU32LE(buf.data() + 4);
    if (ver > 100 || payloadSz == 0 || payloadSz > buf.size()) return false;

    NbtVal root;
    NbtParser parser(buf.data() + 8, std::min<size_t>(payloadSz, buf.size() - 8), false);
    if (!parser.parseRoot(root)) return false;

    out.valid = true;
    std::ifstream ln(worldDir / "levelname.txt");
    if (ln) std::getline(ln, out.displayName);
    while (!out.displayName.empty() && (out.displayName.back() == '\r' || out.displayName.back() == '\n')) {
        out.displayName.pop_back();
    }
    if (out.displayName.empty()) {
        out.displayName = root.get("LevelName") ? root.get("LevelName")->asString() : worldDir.filename().string();
    }
    if (out.displayName.empty()) out.displayName = worldDir.filename().string();

    if (const auto* rs = root.get("RandomSeed")) out.seed = static_cast<uint64_t>(rs->asLong(4219837LL));
    int gt = root.get("GameType") ? root.get("GameType")->asInt(0) : 0;
    out.gameMode = (gt == 1 || gt == 3) ? 1 : 0;
    int gen = root.get("Generator") ? root.get("Generator")->asInt(1) : 1;
    out.worldType = (gen == 2) ? 1 : (gen == 0 ? 3 : 0); // 2=Flat, 0=Old, 1=Normal
    out.totalTicks = root.get("Time") ? root.get("Time")->asLong(1200LL) : 1200LL;
    out.timeOfDay = out.totalTicks % 24000LL;
    out.spawnX = root.get("SpawnX") ? root.get("SpawnX")->asInt(0) : 0;
    out.spawnY = root.get("SpawnY") ? root.get("SpawnY")->asInt(80) : 80;
    out.spawnZ = root.get("SpawnZ") ? root.get("SpawnZ")->asInt(0) : 0;
    return true;
}

bool decodeLevelDbBlock(const std::vector<uint8_t>& fileBytes, uint64_t offset, uint64_t size,
                        std::vector<uint8_t>& outBlock) {
    if (offset + size + 5 > fileBytes.size()) return false;
    const uint8_t* raw = fileBytes.data() + offset;
    uint8_t ctype = fileBytes[static_cast<size_t>(offset + size)];
    if (ctype == 0) {
        outBlock.assign(raw, raw + size);
        return true;
    }
    if (ctype == 1) {
        return decompressSnappy(raw, static_cast<size_t>(size), outBlock);
    }
    if (ctype == 2) {
        return decompressZlibWithBits(raw, static_cast<size_t>(size), MAX_WBITS, outBlock);
    }
    if (ctype == 4) {
        return decompressZlibWithBits(raw, static_cast<size_t>(size), -MAX_WBITS, outBlock);
    }
    return false;
}

void iterateLevelDbKvBlock(const std::vector<uint8_t>& block,
                           const std::function<void(const std::string& key, const uint8_t* val, size_t valLen)>& cb) {
    if (block.size() < 4) return;
    uint32_t numRestarts = readU32LE(block.data() + block.size() - 4);
    size_t restartsByteLen = static_cast<size_t>(numRestarts) * 4 + 4;
    if (restartsByteLen > block.size()) return;
    const uint8_t* p = block.data();
    const uint8_t* limit = block.data() + block.size() - restartsByteLen;

    std::string curKey;
    while (p < limit) {
        uint32_t shared = 0, unshared = 0, valLen = 0;
        if (!readVarint32(p, limit, shared) ||
            !readVarint32(p, limit, unshared) ||
            !readVarint32(p, limit, valLen)) {
            break;
        }
        if (p + unshared + valLen > limit || shared > curKey.size()) break;
        curKey.resize(shared);
        curKey.append(reinterpret_cast<const char*>(p), unshared);
        p += unshared;
        cb(curKey, p, valLen);
        p += valLen;
    }
}

void readBedrockDb(const std::filesystem::path& dbDir,
                   std::unordered_map<std::string, std::vector<uint8_t>>& kvOut) {
    if (!std::filesystem::is_directory(dbDir)) return;

    struct DbFileEntry {
        uint64_t num = 0;
        bool isLog = false;
        std::filesystem::path path;
    };
    std::vector<DbFileEntry> files;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(dbDir, ec)) {
        if (!e.is_regular_file()) continue;
        auto ext = e.path().extension().string();
        if (ext != ".ldb" && ext != ".sst" && ext != ".log") continue;
        std::string stem = e.path().stem().string();
        uint64_t num = 0;
        try { num = std::stoull(stem); } catch (...) {}
        files.push_back({num, ext == ".log", e.path()});
    }
    std::sort(files.begin(), files.end(), [](const DbFileEntry& a, const DbFileEntry& b) {
        if (a.isLog != b.isLog) return !a.isLog; // SSTables first, WAL logs last
        return a.num < b.num;
    });

    for (const auto& f : files) {
        std::vector<uint8_t> bytes;
        if (!readFileBytes(f.path, bytes)) continue;

        if (!f.isLog) {
            if (bytes.size() < 48) continue;
            const uint8_t* footer = bytes.data() + bytes.size() - 48;
            if (readU64LE(footer + 40) != 0xDB4775248B80FB57ULL) continue;

            const uint8_t* fp = footer;
            const uint8_t* fend = footer + 40;
            uint64_t metaOff = 0, metaSz = 0, idxOff = 0, idxSz = 0;
            if (!readVarint64(fp, fend, metaOff) || !readVarint64(fp, fend, metaSz) ||
                !readVarint64(fp, fend, idxOff) || !readVarint64(fp, fend, idxSz)) {
                continue;
            }
            (void)metaOff;
            (void)metaSz;

            std::vector<uint8_t> indexBlock;
            if (!decodeLevelDbBlock(bytes, idxOff, idxSz, indexBlock)) continue;

            std::vector<std::pair<uint64_t, uint64_t>> dataHandles;
            iterateLevelDbKvBlock(indexBlock, [&](const std::string&, const uint8_t* val, size_t valLen) {
                const uint8_t* vp = val;
                const uint8_t* vend = val + valLen;
                uint64_t dOff = 0, dSz = 0;
                if (readVarint64(vp, vend, dOff) && readVarint64(vp, vend, dSz)) {
                    dataHandles.push_back({dOff, dSz});
                }
            });

            std::vector<uint8_t> dataBlock;
            for (const auto& [dOff, dSz] : dataHandles) {
                if (!decodeLevelDbBlock(bytes, dOff, dSz, dataBlock)) continue;
                iterateLevelDbKvBlock(dataBlock, [&](const std::string& internalKey, const uint8_t* val, size_t valLen) {
                    if (internalKey.size() < 8) return;
                    uint64_t tag = readU64LE(reinterpret_cast<const uint8_t*>(internalKey.data()) + internalKey.size() - 8);
                    uint8_t vtype = static_cast<uint8_t>(tag & 0xFF);
                    std::string userKey = internalKey.substr(0, internalKey.size() - 8);
                    if (vtype == 0) {
                        kvOut.erase(userKey);
                    } else if (vtype == 1) {
                        kvOut[userKey].assign(val, val + valLen);
                    }
                });
            }
        } else {
            // Reassemble WAL WriteBatch records across 32KB LevelDB blocks
            constexpr size_t kBlockSize = 32768;
            std::vector<uint8_t> recordBuf;
            for (size_t blkOff = 0; blkOff < bytes.size(); blkOff += kBlockSize) {
                size_t blkEnd = std::min(bytes.size(), blkOff + kBlockSize);
                size_t p = blkOff;
                while (p + 7 <= blkEnd) {
                    uint16_t recLen = readU16LE(bytes.data() + p + 4);
                    uint8_t recType = bytes[p + 6];
                    p += 7;
                    if (recType == 0 || p + recLen > blkEnd) break;
                    recordBuf.insert(recordBuf.end(), bytes.data() + p, bytes.data() + p + recLen);
                    p += recLen;
                    if (recType == 1 || recType == 4) {
                        if (recordBuf.size() >= 12) {
                            uint32_t count = readU32LE(recordBuf.data() + 8);
                            const uint8_t* wp = recordBuf.data() + 12;
                            const uint8_t* wend = recordBuf.data() + recordBuf.size();
                            for (uint32_t i = 0; i < count && wp < wend; ++i) {
                                uint8_t kind = *wp++;
                                uint32_t klen = 0;
                                if (!readVarint32(wp, wend, klen) || wp + klen > wend) break;
                                std::string key(reinterpret_cast<const char*>(wp), klen);
                                wp += klen;
                                if (kind == 1) {
                                    uint32_t vlen = 0;
                                    if (!readVarint32(wp, wend, vlen) || wp + vlen > wend) break;
                                    kvOut[key].assign(wp, wp + vlen);
                                    wp += vlen;
                                } else if (kind == 0) {
                                    kvOut.erase(key);
                                }
                            }
                        }
                        recordBuf.clear();
                    }
                }
            }
        }
    }
}

void writeStr(std::vector<uint8_t>& buf, const std::string& s) {
    uint16_t n = static_cast<uint16_t>(std::min<size_t>(s.size(), 65535));
    buf.push_back(static_cast<uint8_t>(n & 0xFF));
    buf.push_back(static_cast<uint8_t>((n >> 8) & 0xFF));
    buf.insert(buf.end(), s.begin(), s.begin() + n);
}

std::string readStr(const uint8_t*& p, const uint8_t* end, bool& ok) {
    if (p + 2 > end) { ok = false; return {}; }
    uint16_t n = readU16LE(p);
    p += 2;
    if (p + n > end) { ok = false; return {}; }
    std::string s(reinterpret_cast<const char*>(p), n);
    p += n;
    return s;
}

bool writeBedrockChunkFile(const std::filesystem::path& outPath,
                           const std::vector<RawBlockPaletteEntry>& palette,
                           const std::vector<uint16_t>& blocksIdx,
                           const uint8_t biomes[256]) {
    if (blocksIdx.size() != 16 * 256 * 16) return false;
    std::vector<uint8_t> raw;
    raw.reserve(16384);
    uint16_t palCnt = static_cast<uint16_t>(std::min<size_t>(palette.size(), 65535));
    raw.push_back(static_cast<uint8_t>(palCnt & 0xFF));
    raw.push_back(static_cast<uint8_t>((palCnt >> 8) & 0xFF));
    for (uint16_t i = 0; i < palCnt; ++i) {
        writeStr(raw, palette[i].name);
        uint16_t pcnt = static_cast<uint16_t>(std::min<size_t>(palette[i].props.size(), 65535));
        raw.push_back(static_cast<uint8_t>(pcnt & 0xFF));
        raw.push_back(static_cast<uint8_t>((pcnt >> 8) & 0xFF));
        for (uint16_t j = 0; j < pcnt; ++j) {
            writeStr(raw, palette[i].props[j].key);
            writeStr(raw, palette[i].props[j].val);
        }
    }
    raw.insert(raw.end(), biomes, biomes + 256);
    for (size_t i = 0; i < blocksIdx.size();) {
        uint16_t val = blocksIdx[i];
        uint16_t run = 1;
        while (i + run < blocksIdx.size() && run < 65535 && blocksIdx[i + run] == val) ++run;
        raw.push_back(static_cast<uint8_t>(run & 0xFF));
        raw.push_back(static_cast<uint8_t>((run >> 8) & 0xFF));
        raw.push_back(static_cast<uint8_t>(val & 0xFF));
        raw.push_back(static_cast<uint8_t>((val >> 8) & 0xFF));
        i += run;
    }

    std::vector<uint8_t> comp;
    if (!compressZlib(raw.data(), raw.size(), comp)) return false;
    std::vector<uint8_t> fileOut;
    fileOut.reserve(8 + comp.size());
    fileOut.push_back('M'); fileOut.push_back('C'); fileOut.push_back('B'); fileOut.push_back('1');
    uint32_t uncompLen = static_cast<uint32_t>(raw.size());
    fileOut.push_back(static_cast<uint8_t>(uncompLen & 0xFF));
    fileOut.push_back(static_cast<uint8_t>((uncompLen >> 8) & 0xFF));
    fileOut.push_back(static_cast<uint8_t>((uncompLen >> 16) & 0xFF));
    fileOut.push_back(static_cast<uint8_t>((uncompLen >> 24) & 0xFF));
    fileOut.insert(fileOut.end(), comp.begin(), comp.end());
    return writeFileBytes(outPath, fileOut.data(), fileOut.size());
}

} // namespace

// ============================================================================
// Public ExternalWorldImporter API
// ============================================================================

std::vector<std::filesystem::path> ExternalWorldImporter::detectJavaSavesDirs() {
    std::vector<std::filesystem::path> out;
    auto mc = PathUtils::defaultMinecraftDir();
    auto saves = mc / "saves";
    std::error_code ec;
    if (std::filesystem::is_directory(saves, ec)) out.push_back(saves);
    return out;
}

std::vector<std::filesystem::path> ExternalWorldImporter::detectBedrockSavesDirs() {
    std::vector<std::filesystem::path> out;
    std::vector<std::filesystem::path> cands;
#ifdef __APPLE__
    const char* home = std::getenv("HOME");
    if (home) {
        std::filesystem::path h(home);
        cands.push_back(h / "Library" / "Application Support" / "mcpelauncher" / "games" / "com.mojang" / "minecraftWorlds");
        cands.push_back(h / "Library" / "Application Support" / "minecraftpe" / "games" / "com.mojang" / "minecraftWorlds");
        cands.push_back(h / "Library" / "Application Support" / "minecraft-education" / "games" / "com.mojang" / "minecraftWorlds");
    }
#elif defined(_WIN32)
    const char* localApp = std::getenv("LOCALAPPDATA");
    if (localApp) {
        std::filesystem::path la(localApp);
        cands.push_back(la / "Packages" / "Microsoft.MinecraftUWP_8wekyb3d8bbwe" / "LocalState" / "games" / "com.mojang" / "minecraftWorlds");
        cands.push_back(la / "Packages" / "Microsoft.MinecraftWindowsBeta_8wekyb3d8bbwe" / "LocalState" / "games" / "com.mojang" / "minecraftWorlds");
        cands.push_back(la / "Packages" / "Microsoft.MinecraftEducationEdition_8wekyb3d8bbwe" / "LocalState" / "games" / "com.mojang" / "minecraftWorlds");
    }
    const char* appData = std::getenv("APPDATA");
    if (appData) {
        cands.push_back(std::filesystem::path(appData) / "Minecraft Bedrock" / "Users" / "Shared" / "games" / "com.mojang" / "minecraftWorlds");
    }
#else
    const char* home = std::getenv("HOME");
    if (home) {
        std::filesystem::path h(home);
        cands.push_back(h / ".local" / "share" / "mcpelauncher" / "games" / "com.mojang" / "minecraftWorlds");
    }
#endif
    std::error_code ec;
    for (const auto& c : cands) {
        if (std::filesystem::is_directory(c, ec)) out.push_back(c);
    }
    return out;
}

ExternalEdition ExternalWorldImporter::detectWorldPathEdition(const std::filesystem::path& path) {
    std::error_code ec;
    if (std::filesystem::is_regular_file(path, ec)) {
        auto ext = path.extension().string();
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext == ".mcworld") return ExternalEdition::Bedrock;
        if (ext == ".zip") return ExternalEdition::Java;
        return ExternalEdition::Unknown;
    }
    if (!std::filesystem::is_directory(path, ec)) return ExternalEdition::Unknown;

    bool hasDb = std::filesystem::is_directory(path / "db", ec);
    bool hasLevelTxt = std::filesystem::is_regular_file(path / "levelname.txt", ec);
    if (hasDb || hasLevelTxt) return ExternalEdition::Bedrock;

    if (std::filesystem::is_regular_file(path / "level.dat", ec)) {
        std::vector<uint8_t> bytes;
        if (readFileBytes(path / "level.dat", bytes) && bytes.size() >= 8) {
            if (bytes[0] == 0x1F && bytes[1] == 0x8B) return ExternalEdition::Java;
            uint32_t ver = readU32LE(bytes.data());
            uint32_t plen = readU32LE(bytes.data() + 4);
            if (ver > 0 && ver <= 100 && plen > 0 && plen <= bytes.size()) {
                return ExternalEdition::Bedrock;
            }
        }
        return ExternalEdition::Java;
    }
    if (std::filesystem::is_directory(path / "region", ec)) return ExternalEdition::Java;
    return ExternalEdition::Unknown;
}

std::vector<DetectedExternalWorld> ExternalWorldImporter::scanJavaWorlds() {
    std::vector<DetectedExternalWorld> out;
    std::error_code ec;
    for (const auto& savesDir : detectJavaSavesDirs()) {
        for (const auto& entry : std::filesystem::directory_iterator(savesDir, ec)) {
            if (!entry.is_directory(ec)) continue;
            if (!std::filesystem::is_regular_file(entry.path() / "level.dat", ec)) continue;
            JavaParsedWorldMeta meta;
            if (!parseJavaWorldDirMeta(entry.path(), meta)) continue;
            DetectedExternalWorld w;
            w.edition = ExternalEdition::Java;
            w.folderName = entry.path().filename().string();
            w.displayName = (meta.displayName != w.folderName && !w.folderName.empty())
                ? (meta.displayName + " [" + w.folderName + "]")
                : meta.displayName;
            w.sourcePath = entry.path();
            w.seed = meta.seed;
            w.worldType = meta.worldType;
            w.hasRegionsOrDb = std::filesystem::is_directory(entry.path() / "region", ec) &&
                               !std::filesystem::is_empty(entry.path() / "region", ec);
            w.valid = true;
            out.push_back(std::move(w));
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        if (a.hasRegionsOrDb != b.hasRegionsOrDb) return a.hasRegionsOrDb > b.hasRegionsOrDb;
        return a.displayName < b.displayName;
    });
    return out;
}

std::vector<DetectedExternalWorld> ExternalWorldImporter::scanBedrockWorlds() {
    std::vector<DetectedExternalWorld> out;
    std::error_code ec;
    for (const auto& savesDir : detectBedrockSavesDirs()) {
        for (const auto& entry : std::filesystem::directory_iterator(savesDir, ec)) {
            if (!entry.is_directory(ec)) continue;
            ParsedBedrockMeta meta;
            if (!parseBedrockLevelDat(entry.path(), meta)) continue;
            DetectedExternalWorld w;
            w.edition = ExternalEdition::Bedrock;
            w.displayName = meta.displayName;
            w.folderName = entry.path().filename().string();
            w.sourcePath = entry.path();
            w.seed = meta.seed;
            w.worldType = meta.worldType;
            w.valid = true;
            out.push_back(std::move(w));
        }
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.displayName < b.displayName;
    });
    return out;
}

bool ExternalWorldImporter::ensureWorldMetadataInitialized(const std::filesystem::path& saveWorldDir) {
    std::error_code ec;
    if (!std::filesystem::is_directory(saveWorldDir, ec)) return false;
    if (std::filesystem::is_regular_file(saveWorldDir / "world.json", ec)) return true;

    ExternalEdition ed = detectWorldPathEdition(saveWorldDir);
    if (ed == ExternalEdition::Java) {
        JavaParsedWorldMeta meta;
        if (!parseJavaWorldDirMeta(saveWorldDir, meta)) return false;
        writeWorldJson(saveWorldDir, meta.displayName, meta.seed, meta.gameMode, meta.timeOfDay,
                       meta.totalTicks, meta.playerPos, meta.yaw, meta.pitch, meta.health,
                       meta.hunger, meta.dimension, meta.worldType, meta.dragonDefeated, "java", meta.yOffset);
        if (!std::filesystem::is_regular_file(saveWorldDir / "inventory.json", ec)) {
            writeInventoryJson(saveWorldDir, meta.mainSlots, meta.armorSlots, meta.offhandSlot, meta.selectedHotbar);
        }
        return true;
    }
    if (ed == ExternalEdition::Bedrock) {
        return importBedrockWorld(saveWorldDir, saveWorldDir).success;
    }
    return false;
}

std::string ExternalWorldImporter::normalizeItemId(const std::string& rawId, int damage) {
    std::string id = stripNs(rawId);
    for (char& c : id) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    static constexpr const char* kColors[16] = {
        "white", "orange", "magenta", "light_blue", "yellow", "lime", "pink", "gray",
        "light_gray", "cyan", "purple", "blue", "brown", "green", "red", "black"
    };
    static constexpr const char* kDyes[16] = {
        "ink_sac", "red_dye", "green_dye", "cocoa_beans", "lapis_lazuli", "purple_dye",
        "cyan_dye", "light_gray_dye", "gray_dye", "pink_dye", "lime_dye", "yellow_dye",
        "light_blue_dye", "magenta_dye", "orange_dye", "bone_meal"
    };
    static constexpr const char* kWoods[6] = {
        "oak", "spruce", "birch", "jungle", "acacia", "dark_oak"
    };

    // Bedrock / legacy variant items using Damage
    if (id == "wool" || id == "concrete" || id == "concrete_powder" || id == "stained_glass" ||
        id == "stained_glass_pane" || id == "carpet" || id == "terracotta") {
        int colIdx = std::clamp(damage, 0, 15);
        return std::string(kColors[colIdx]) + "_" + id;
    }
    if (id == "stained_hardened_clay") {
        return std::string(kColors[std::clamp(damage, 0, 15)]) + "_terracotta";
    }
    if (id == "planks" || id == "sapling") {
        return std::string(kWoods[std::clamp(damage, 0, 5)]) + "_" + id;
    }
    if (id == "log") return std::string(kWoods[std::clamp(damage, 0, 3)]) + "_log";
    if (id == "log2") return std::string(kWoods[4 + std::clamp(damage, 0, 1)]) + "_log";
    if (id == "leaves") return std::string(kWoods[std::clamp(damage, 0, 3)]) + "_leaves";
    if (id == "leaves2") return std::string(kWoods[4 + std::clamp(damage, 0, 1)]) + "_leaves";
    if (id == "dye") return kDyes[std::clamp(damage, 0, 15)];
    if (id == "coal" && damage == 1) return "charcoal";
    if (id == "tallgrass") return (damage == 2) ? "fern" : "short_grass";
    if (id == "bed") return "red_bed";

    static const std::pair<const char*, const char*> kItemAliases[] = {
        {"grass", "short_grass"},
        {"reeds", "sugar_cane"},
        {"melon", "melon_slice"},
        {"melon_block", "melon"},
        {"speckled_melon", "glistering_melon_slice"},
        {"wooden_door", "oak_door"},
        {"trapdoor", "oak_trapdoor"},
        {"fence", "oak_fence"},
        {"fence_gate", "oak_fence_gate"},
        {"sign", "oak_sign"},
        {"oak_sign", "oak_sign"},
        {"brick_block", "bricks"},
        {"hardened_clay", "terracotta"},
        {"lit_pumpkin", "jack_o_lantern"},
        {"magma", "magma_block"},
        {"slime", "slime_block"},
        {"web", "cobweb"},
        {"end_bricks", "end_stone_bricks"},
        {"nether_brick", "nether_bricks"},
        {"netherbrick", "nether_brick"},
        {"totem", "totem_of_undying"},
        {"turtle_shell_piece", "turtle_scute"},
        {"snow_layer", "snow"},
        {"waterlily", "lily_pad"},
        {"noteblock", "note_block"},
        {"mob_spawner", "spawner"},
        {"fish", "cod"},
        {"cooked_fish", "cooked_cod"},
        {"clownfish", "tropical_fish"},
        {"record_13", "music_disc_13"},
        {"record_cat", "music_disc_cat"},
        {"record_blocks", "music_disc_blocks"},
        {"record_chirp", "music_disc_chirp"},
        {"record_far", "music_disc_far"},
        {"record_mall", "music_disc_mall"},
        {"record_mellohi", "music_disc_mellohi"},
        {"record_stal", "music_disc_stal"},
        {"record_strad", "music_disc_strad"},
        {"record_ward", "music_disc_ward"},
        {"record_11", "music_disc_11"},
        {"record_wait", "music_disc_wait"},
        {"enchanted_book", "book"},
        {"written_book", "writable_book"},
    };
    for (const auto& [src, dst] : kItemAliases) {
        if (id == src) return dst;
    }
    return id;
}

uint8_t ExternalWorldImporter::mapBiomeName(const std::string& rawBiome) {
    std::string b = stripNs(rawBiome);
    for (char& c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (b.find("deep_") != std::string::npos && b.find("ocean") != std::string::npos) return 20; // DeepOcean
    if (b.find("frozen") != std::string::npos && b.find("ocean") != std::string::npos) return 21; // FrozenOcean
    if (b.find("ocean") != std::string::npos) return 0; // Ocean
    if (b.find("river") != std::string::npos) return 1; // River
    if (b.find("beach") != std::string::npos || b.find("shore") != std::string::npos) return 2; // Beach
    if (b == "meadow") return 4;
    if (b.find("birch") != std::string::npos) return 6; // BirchForest
    if (b.find("cherry") != std::string::npos) return 7; // CherryGrove
    if (b.find("dark_forest") != std::string::npos || b == "roofed_forest") return 23; // DarkForest
    if (b.find("forest") != std::string::npos && b.find("crimson") == std::string::npos && b.find("warped") == std::string::npos) return 5; // Forest
    if (b.find("taiga") != std::string::npos || b.find("grove") != std::string::npos) return 8; // Taiga
    if (b.find("stony_peaks") != std::string::npos) return 24;
    if (b.find("peaks") != std::string::npos || b.find("snowy") != std::string::npos || b.find("ice") != std::string::npos || b.find("frozen") != std::string::npos) return 9; // SnowyPeaks
    if (b.find("desert") != std::string::npos) return 10; // Desert
    if (b.find("savanna") != std::string::npos) return 11; // Savanna
    if (b.find("jungle") != std::string::npos || b.find("bamboo") != std::string::npos) return 12; // Jungle
    if (b.find("swamp") != std::string::npos || b.find("mangrove") != std::string::npos) return 13; // Swamp
    if (b.find("crimson") != std::string::npos) return 15; // CrimsonForest
    if (b.find("warped") != std::string::npos) return 16; // WarpedForest
    if (b.find("soul_sand") != std::string::npos) return 17; // SoulSandValley
    if (b.find("basalt") != std::string::npos) return 18; // BasaltDeltas
    if (b.find("nether") != std::string::npos || b == "hell") return 14; // NetherWastes
    if (b.find("end") != std::string::npos || b == "sky") return 19; // TheEnd
    if (b.find("badlands") != std::string::npos || b.find("mesa") != std::string::npos) return 22; // Badlands
    if (b.find("sunflower") != std::string::npos) return 25; // SunflowerPlains
    if (b.find("windswept") != std::string::npos || b.find("hills") != std::string::npos || b.find("mountains") != std::string::npos) return 26; // WindsweptHills
    return 3; // Plains
}

WorldImportResult ExternalWorldImporter::importJavaWorld(const std::filesystem::path& srcPathOrZip,
                                                         const std::filesystem::path& dstSavesDir,
                                                         const ProgressCallback& cb,
                                                         std::atomic<bool>* cancelFlag) {
    WorldImportResult res;
    res.edition = ExternalEdition::Java;

    auto report = [&](int done, int total, const std::string& phase, const std::string& detail) {
        if (!cb) return;
        WorldImportProgress p;
        p.running = true;
        p.completed = done;
        p.total = total;
        p.phase = phase;
        p.detail = detail;
        cb(p);
    };

    std::error_code ec;
    std::filesystem::create_directories(dstSavesDir, ec);

    std::filesystem::path srcDir = srcPathOrZip;
    std::filesystem::path tempUnzip;
    if (std::filesystem::is_regular_file(srcPathOrZip, ec)) {
        tempUnzip = dstSavesDir / (".tmp_java_" + std::to_string(std::time(nullptr)));
        report(0, 4, "Extrayendo archivo ZIP Java...", srcPathOrZip.filename().string());
        std::string zipErr;
        if (!extractZipArchive(srcPathOrZip, tempUnzip, zipErr)) {
            std::filesystem::remove_all(tempUnzip, ec);
            res.error = zipErr;
            return res;
        }
        if (std::filesystem::is_regular_file(tempUnzip / "level.dat", ec)) {
            srcDir = tempUnzip;
        } else {
            // Find nested folder containing level.dat
            for (const auto& e : std::filesystem::directory_iterator(tempUnzip, ec)) {
                if (e.is_directory(ec) && std::filesystem::is_regular_file(e.path() / "level.dat", ec)) {
                    srcDir = e.path();
                    break;
                }
            }
        }
    }

    if (!std::filesystem::is_regular_file(srcDir / "level.dat", ec)) {
        if (!tempUnzip.empty()) std::filesystem::remove_all(tempUnzip, ec);
        res.error = "La carpeta seleccionada no contiene level.dat de Minecraft Java.";
        return res;
    }

    report(1, 4, "Leyendo level.dat e inventario...", srcDir.filename().string());
    JavaParsedWorldMeta meta;
    if (!parseJavaWorldDirMeta(srcDir, meta)) {
        if (!tempUnzip.empty()) std::filesystem::remove_all(tempUnzip, ec);
        res.error = "No se pudo decodificar el NBT de level.dat.";
        return res;
    }

    auto dstDir = makeUniqueSubdir(dstSavesDir, meta.displayName);
    std::filesystem::create_directories(dstDir, ec);

    // Copy source Java level.dat, playerdata, icon, and Anvil region files (.mca / .mcr)
    if (std::filesystem::is_regular_file(srcDir / "level.dat", ec)) {
        std::filesystem::copy_file(srcDir / "level.dat", dstDir / "level.dat",
                                   std::filesystem::copy_options::overwrite_existing, ec);
    }
    if (std::filesystem::is_regular_file(srcDir / "icon.png", ec)) {
        std::filesystem::copy_file(srcDir / "icon.png", dstDir / "icon.png",
                                   std::filesystem::copy_options::overwrite_existing, ec);
    }

    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> filesToCopy;
    auto collectDir = [&](const std::filesystem::path& sub) {
        auto s = srcDir / sub;
        if (!std::filesystem::is_directory(s, ec)) return;
        for (const auto& entry : std::filesystem::directory_iterator(s, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            filesToCopy.push_back({entry.path(), dstDir / "java_anvil" / sub / entry.path().filename()});
        }
    };
    collectDir("region");
    collectDir(std::filesystem::path("DIM-1") / "region");
    collectDir(std::filesystem::path("DIM1") / "region");

    int totalSteps = std::max(2, static_cast<int>(filesToCopy.size()));
    int copiedRegions = 0;
    for (int i = 0; i < static_cast<int>(filesToCopy.size()); ++i) {
        if (cancelFlag && cancelFlag->load()) {
            std::filesystem::remove_all(dstDir, ec);
            if (!tempUnzip.empty()) std::filesystem::remove_all(tempUnzip, ec);
            res.error = "Importacion cancelada.";
            return res;
        }
        const auto& [fromP, toP] = filesToCopy[static_cast<size_t>(i)];
        std::filesystem::create_directories(toP.parent_path(), ec);
        std::filesystem::copy_file(fromP, toP, std::filesystem::copy_options::overwrite_existing, ec);
        ++copiedRegions;
        report(i + 1, totalSteps, "Importando regiones Java (.mca)...", fromP.filename().string());
    }

    if (std::filesystem::is_directory(srcDir / "playerdata", ec)) {
        std::filesystem::create_directories(dstDir / "playerdata", ec);
        std::filesystem::copy(srcDir / "playerdata", dstDir / "playerdata",
                              std::filesystem::copy_options::overwrite_existing | std::filesystem::copy_options::recursive, ec);
    }

    writeWorldJson(dstDir, meta.displayName, meta.seed, meta.gameMode, meta.timeOfDay,
                   meta.totalTicks, meta.playerPos, meta.yaw, meta.pitch, meta.health,
                   meta.hunger, meta.dimension, meta.worldType, meta.dragonDefeated, "java", meta.yOffset);
    writeInventoryJson(dstDir, meta.mainSlots, meta.armorSlots, meta.offhandSlot, meta.selectedHotbar);

    if (!tempUnzip.empty()) std::filesystem::remove_all(tempUnzip, ec);

    res.success = true;
    res.folderName = dstDir.filename().string();
    res.displayName = meta.displayName;
    res.seed = meta.seed;
    res.worldType = meta.worldType;
    res.yOffset = meta.yOffset;
    res.itemsImported = meta.itemsImported;
    res.chunksOrRegions = copiedRegions;

    if (cb) {
        WorldImportProgress doneP;
        doneP.done = true;
        doneP.success = true;
        doneP.completed = totalSteps;
        doneP.total = totalSteps;
        doneP.phase = "Mundo Java importado";
        doneP.detail = meta.displayName;
        cb(doneP);
    }
    return res;
}

bool ExternalWorldImporter::loadJavaAnvilChunk(const std::filesystem::path& worldDir, int dim, int cx, int cz,
                                               int yOffset, uint64_t /*fallbackSeed*/, RawImportedChunk& out) {
    out = RawImportedChunk{};
    out.chunkX = cx;
    out.chunkZ = cz;
    out.yOffset = yOffset;

    std::filesystem::path relReg = (dim == 1)
        ? (std::filesystem::path("DIM-1") / "region")
        : ((dim == 2) ? (std::filesystem::path("DIM1") / "region") : std::filesystem::path("region"));

    int rx = floorDiv32(cx);
    int rz = floorDiv32(cz);
    std::string mcaName = "r." + std::to_string(rx) + "." + std::to_string(rz) + ".mca";
    std::string mcrName = "r." + std::to_string(rx) + "." + std::to_string(rz) + ".mcr";

    std::error_code ec;
    std::filesystem::path regFile;
    const std::filesystem::path candidates[] = {
        worldDir / "java_anvil" / relReg / mcaName,
        worldDir / relReg / mcaName,
        worldDir / "java_anvil" / relReg / mcrName,
        worldDir / relReg / mcrName,
    };
    for (const auto& c : candidates) {
        if (std::filesystem::is_regular_file(c, ec)) {
            regFile = c;
            break;
        }
    }
    if (regFile.empty()) return false;

    std::ifstream in(regFile, std::ios::binary);
    if (!in) return false;
    uint8_t header[4096]{};
    in.read(reinterpret_cast<char*>(header), 4096);
    if (!in) return false;

    int localX = ((cx % 32) + 32) % 32;
    int localZ = ((cz % 32) + 32) % 32;
    int idx = localX + localZ * 32;
    uint32_t sectorOff = (static_cast<uint32_t>(header[idx * 4]) << 16) |
                         (static_cast<uint32_t>(header[idx * 4 + 1]) << 8) |
                         static_cast<uint32_t>(header[idx * 4 + 2]);
    uint8_t sectorCnt = header[idx * 4 + 3];
    if (sectorOff < 2 || sectorCnt == 0) return false;

    in.seekg(static_cast<std::streamoff>(sectorOff) * 4096, std::ios::beg);
    uint8_t cHdr[5]{};
    in.read(reinterpret_cast<char*>(cHdr), 5);
    if (!in) return false;
    uint32_t compLen = readU32BE(cHdr);
    uint8_t compType = cHdr[4];
    if (compLen <= 1 || compLen > 16U * 1024U * 1024U) return false;

    std::vector<uint8_t> compData(compLen - 1);
    in.read(reinterpret_cast<char*>(compData.data()), compLen - 1);
    if (!in) return false;

    std::vector<uint8_t> rawNbt;
    if (compType == 2) {
        if (!decompressZlibWithBits(compData.data(), compData.size(), MAX_WBITS, rawNbt)) return false;
    } else if (compType == 1) {
        if (!decompressZlibWithBits(compData.data(), compData.size(), 16 + MAX_WBITS, rawNbt)) return false;
    } else if (compType == 3) {
        rawNbt = std::move(compData);
    } else {
        return false;
    }

    NbtVal root;
    NbtParser parser(rawNbt.data(), rawNbt.size(), true);
    if (!parser.parseRoot(root)) return false;

    int dataVer = root.get("DataVersion") ? root.get("DataVersion")->asInt(0) : 0;
    const NbtVal* levelTag = root.get("Level");
    const NbtVal* sections = root.get("sections");
    if (!sections && levelTag) sections = levelTag->get("Sections");
    if (!sections || sections->listVal.empty()) return false;

    // Default biome fill
    uint8_t defaultBiome = (dim == 1) ? 14 : (dim == 2 ? 19 : 3);
    std::fill(std::begin(out.biomes), std::end(out.biomes), defaultBiome);

    if (const NbtVal* bArr = levelTag ? levelTag->get("Biomes") : root.get("Biomes")) {
        if (bArr->intArr.size() >= 1024) {
            // 4x4 biome cells (1.15-1.17)
            for (int z = 0; z < 16; ++z) {
                for (int x = 0; x < 16; ++x) {
                    int bx = x >> 2, bz = z >> 2, by = std::clamp((64 - yOffset) >> 2, 0, 63);
                    int bidx = (by * 4 + bz) * 4 + bx;
                    if (bidx < static_cast<int>(bArr->intArr.size())) {
                        int nid = bArr->intArr[static_cast<size_t>(bidx)];
                        out.biomes[z * 16 + x] = (dim == 1) ? 14 : (dim == 2 ? 19 : ((nid == 2) ? 10 : (nid == 4 ? 5 : (nid == 6 ? 13 : (nid == 21 ? 12 : 3)))));
                    }
                }
            }
        }
    }

    // Determine whether this is modern paletted Anvil or legacy <= 1.12.2
    bool hasModernPalette = false;
    bool hasLegacyBytes = false;
    for (const auto& sec : sections->listVal) {
        if (sec.get("block_states") || sec.get("Palette")) hasModernPalette = true;
        if (sec.get("Blocks")) hasLegacyBytes = true;
    }

    if (hasModernPalette) {
        out.isLegacy = false;
        out.blockPaletteIndices.assign(16 * 256 * 16, 0);
        out.palette.push_back({"air", {}});
        std::unordered_map<std::string, uint16_t> globalPalLookup;
        globalPalLookup["air"] = 0;

        for (const auto& sec : sections->listVal) {
            int secY = sec.get("Y") ? sec.get("Y")->asInt(0) : 0;
            int baseY = secY * 16 + yOffset;
            if (baseY + 15 < 0 || baseY >= 256) continue;

            // Sample modern chunk biomes around surface sections
            if (const auto* biomesTag = sec.get("biomes")) {
                if (const auto* bPal = biomesTag->get("palette"); bPal && !bPal->listVal.empty()) {
                    std::vector<uint8_t> mappedBiomes;
                    for (const auto& be : bPal->listVal) mappedBiomes.push_back(mapBiomeName(be.asString()));
                    const auto* bData = biomesTag->get("data");
                    if (mappedBiomes.size() == 1 || !bData || bData->longArr.empty()) {
                        std::fill(std::begin(out.biomes), std::end(out.biomes), mappedBiomes[0]);
                    } else if (baseY >= 48 && baseY <= 96) {
                        int bBits = 1;
                        while ((1 << bBits) < static_cast<int>(mappedBiomes.size())) ++bBits;
                        int perLong = 64 / bBits;
                        uint64_t mask = (1ULL << bBits) - 1ULL;
                        for (int z = 0; z < 16; ++z) {
                            for (int x = 0; x < 16; ++x) {
                                int cellIdx = (1 * 4 + (z >> 2)) * 4 + (x >> 2); // mid-section Y=1
                                int lIdx = cellIdx / perLong;
                                int bitInLong = (cellIdx % perLong) * bBits;
                                if (lIdx < static_cast<int>(bData->longArr.size())) {
                                    uint32_t pi = static_cast<uint32_t>((static_cast<uint64_t>(bData->longArr[static_cast<size_t>(lIdx)]) >> bitInLong) & mask);
                                    if (pi < mappedBiomes.size()) out.biomes[z * 16 + x] = mappedBiomes[pi];
                                }
                            }
                        }
                    }
                }
            }

            const NbtVal* bs = sec.get("block_states");
            const NbtVal* palList = bs ? bs->get("palette") : sec.get("Palette");
            const NbtVal* dataTag = bs ? bs->get("data") : sec.get("BlockStates");
            if (!palList || palList->listVal.empty()) continue;

            std::vector<uint16_t> localToGlobal(palList->listVal.size(), 0);
            for (size_t pi = 0; pi < palList->listVal.size(); ++pi) {
                const auto& pe = palList->listVal[pi];
                RawBlockPaletteEntry rpe;
                rpe.name = stripNs(pe.get("Name") ? pe.get("Name")->asString("air") : "air");
                if (const auto* props = pe.get("Properties"); props && props->type == 10) {
                    for (const auto& [pk, pv] : props->mapVal) {
                        rpe.props.push_back({pk, pv.asString()});
                    }
                    std::sort(rpe.props.begin(), rpe.props.end(), [](const auto& a, const auto& b) {
                        return a.key < b.key;
                    });
                }
                std::string sig = rpe.name;
                for (const auto& kv : rpe.props) sig += "|" + kv.key + "=" + kv.val;
                auto git = globalPalLookup.find(sig);
                if (git != globalPalLookup.end()) {
                    localToGlobal[pi] = git->second;
                } else if (out.palette.size() < 65535) {
                    uint16_t newId = static_cast<uint16_t>(out.palette.size());
                    globalPalLookup[sig] = newId;
                    out.palette.push_back(std::move(rpe));
                    localToGlobal[pi] = newId;
                }
            }

            if (palList->listVal.size() == 1 || !dataTag || dataTag->longArr.empty()) {
                uint16_t gId = localToGlobal[0];
                if (gId != 0) {
                    for (int ly = 0; ly < 16; ++ly) {
                        int wy = baseY + ly;
                        if (wy < 0 || wy >= 256) continue;
                        for (int lz = 0; lz < 16; ++lz) {
                            for (int lx = 0; lx < 16; ++lx) {
                                out.blockPaletteIndices[static_cast<size_t>((wy * 16 + lz) * 16 + lx)] = gId;
                            }
                        }
                    }
                }
                continue;
            }

            int bits = 4;
            while ((1 << bits) < static_cast<int>(palList->listVal.size())) ++bits;
            int perLong = 64 / bits;
            size_t nonSpanLongs = static_cast<size_t>((4096 + perLong - 1) / perLong);
            bool nonSpanning = (dataVer >= 2529) || (dataTag->longArr.size() >= nonSpanLongs);
            uint64_t mask = (bits >= 64) ? ~0ULL : ((1ULL << bits) - 1ULL);

            for (int ly = 0; ly < 16; ++ly) {
                int wy = baseY + ly;
                if (wy < 0 || wy >= 256) continue;
                for (int lz = 0; lz < 16; ++lz) {
                    for (int lx = 0; lx < 16; ++lx) {
                        size_t jIdx = static_cast<size_t>((ly * 16 + lz) * 16 + lx);
                        uint32_t palIdx = 0;
                        if (nonSpanning) {
                            size_t lIdx = jIdx / static_cast<size_t>(perLong);
                            int shift = static_cast<int>((jIdx % static_cast<size_t>(perLong)) * bits);
                            if (lIdx < dataTag->longArr.size()) {
                                palIdx = static_cast<uint32_t>((static_cast<uint64_t>(dataTag->longArr[lIdx]) >> shift) & mask);
                            }
                        } else {
                            size_t startBit = jIdx * static_cast<size_t>(bits);
                            size_t lIdx = startBit / 64;
                            int startInLong = static_cast<int>(startBit % 64);
                            if (lIdx < dataTag->longArr.size()) {
                                uint64_t val = static_cast<uint64_t>(dataTag->longArr[lIdx]) >> startInLong;
                                int endInLong = startInLong + bits;
                                if (endInLong > 64 && lIdx + 1 < dataTag->longArr.size()) {
                                    val |= static_cast<uint64_t>(dataTag->longArr[lIdx + 1]) << (64 - startInLong);
                                }
                                palIdx = static_cast<uint32_t>(val & mask);
                            }
                        }
                        if (palIdx < localToGlobal.size()) {
                            out.blockPaletteIndices[static_cast<size_t>((wy * 16 + lz) * 16 + lx)] = localToGlobal[palIdx];
                        }
                    }
                }
            }
        }
    } else if (hasLegacyBytes) {
        out.isLegacy = true;
        out.legacyNumericIds.assign(16 * 256 * 16, 0);
        out.legacyDataNibbles.assign(16 * 256 * 16, 0);
        for (const auto& sec : sections->listVal) {
            int secY = sec.get("Y") ? sec.get("Y")->asInt(0) : 0;
            int baseY = secY * 16 + yOffset;
            if (baseY + 15 < 0 || baseY >= 256) continue;
            const auto* bArr = sec.get("Blocks");
            if (!bArr || bArr->byteArr.size() < 4096) continue;
            const auto* dArr = sec.get("Data");
            const auto* aArr = sec.get("Add");
            for (int ly = 0; ly < 16; ++ly) {
                int wy = baseY + ly;
                if (wy < 0 || wy >= 256) continue;
                for (int lz = 0; lz < 16; ++lz) {
                    for (int lx = 0; lx < 16; ++lx) {
                        size_t jIdx = static_cast<size_t>((ly * 16 + lz) * 16 + lx);
                        uint16_t bid = bArr->byteArr[jIdx];
                        if (aArr && aArr->byteArr.size() >= 2048) {
                            uint8_t ab = aArr->byteArr[jIdx >> 1];
                            uint16_t nib = (jIdx & 1) ? ((ab >> 4) & 0x0F) : (ab & 0x0F);
                            bid |= static_cast<uint16_t>(nib << 8);
                        }
                        uint8_t meta = 0;
                        if (dArr && dArr->byteArr.size() >= 2048) {
                            uint8_t db = dArr->byteArr[jIdx >> 1];
                            meta = (jIdx & 1) ? ((db >> 4) & 0x0F) : (db & 0x0F);
                        }
                        size_t oIdx = static_cast<size_t>((wy * 16 + lz) * 16 + lx);
                        out.legacyNumericIds[oIdx] = bid;
                        out.legacyDataNibbles[oIdx] = meta;
                    }
                }
            }
        }
    } else {
        return false;
    }

    // Extract Java chest/barrel TileEntities / block_entities
    const NbtVal* beList = root.get("block_entities");
    if (!beList && levelTag) beList = levelTag->get("TileEntities");
    if (beList && beList->type == 9) {
        for (const auto& be : beList->listVal) {
            std::string bid = stripNs(be.get("id") ? be.get("id")->asString() : "");
            if (bid != "chest" && bid != "trapped_chest" && bid != "barrel" && bid != "Chest") continue;
            const auto* itemsTag = be.get("Items");
            if (!itemsTag || itemsTag->listVal.empty()) continue;
            RawImportedChest rc;
            rc.x = be.get("x") ? be.get("x")->asInt(0) : 0;
            rc.y = (be.get("y") ? be.get("y")->asInt(0) : 0) + yOffset;
            rc.z = be.get("z") ? be.get("z")->asInt(0) : 0;
            rc.dim = dim;
            if (rc.y < 0 || rc.y >= 256) continue;
            for (const auto& it : itemsTag->listVal) {
                const auto* idT = it.get("id");
                if (!idT) idT = it.get("Name");
                if (!idT || idT->sVal.empty()) continue;
                const auto* cT = it.get("count");
                if (!cT) cT = it.get("Count");
                int cnt = cT ? std::max(1, cT->asInt(1)) : 1;
                int dmg = it.get("Damage") ? it.get("Damage")->asInt(0) : 0;
                int slot = it.get("Slot") ? it.get("Slot")->asInt(-1) : -1;
                std::string normId = normalizeItemId(idT->sVal, dmg);
                if (!normId.empty() && slot >= 0 && slot < 27) {
                    rc.items.push_back({slot, normId, cnt});
                }
            }
            if (!rc.items.empty()) out.chests.push_back(std::move(rc));
        }
    }

    out.found = true;
    return true;
}

WorldImportResult ExternalWorldImporter::importBedrockWorld(const std::filesystem::path& srcPathOrMcworld,
                                                            const std::filesystem::path& dstSavesDir,
                                                            const ProgressCallback& cb,
                                                            std::atomic<bool>* cancelFlag) {
    WorldImportResult res;
    res.edition = ExternalEdition::Bedrock;

    auto report = [&](int done, int total, const std::string& phase, const std::string& detail) {
        if (!cb) return;
        WorldImportProgress p;
        p.running = true;
        p.completed = done;
        p.total = total;
        p.phase = phase;
        p.detail = detail;
        cb(p);
    };

    std::error_code ec;
    std::filesystem::create_directories(dstSavesDir, ec);

    std::filesystem::path srcDir = srcPathOrMcworld;
    std::filesystem::path tempUnzip;
    if (std::filesystem::is_regular_file(srcPathOrMcworld, ec)) {
        tempUnzip = dstSavesDir / (".tmp_bedrock_" + std::to_string(std::time(nullptr)));
        report(0, 4, "Extrayendo paquete .mcworld...", srcPathOrMcworld.filename().string());
        std::string zipErr;
        if (!extractZipArchive(srcPathOrMcworld, tempUnzip, zipErr)) {
            std::filesystem::remove_all(tempUnzip, ec);
            res.error = zipErr;
            return res;
        }
        if (std::filesystem::is_regular_file(tempUnzip / "level.dat", ec)) {
            srcDir = tempUnzip;
        } else {
            for (const auto& e : std::filesystem::directory_iterator(tempUnzip, ec)) {
                if (e.is_directory(ec) && std::filesystem::is_regular_file(e.path() / "level.dat", ec)) {
                    srcDir = e.path();
                    break;
                }
            }
        }
    }

    ParsedBedrockMeta bMeta;
    if (!parseBedrockLevelDat(srcDir, bMeta)) {
        if (!tempUnzip.empty()) std::filesystem::remove_all(tempUnzip, ec);
        res.error = "No se encontro un level.dat valido de Minecraft Bedrock.";
        return res;
    }

    report(1, 4, "Leyendo base LevelDB de Bedrock...", bMeta.displayName);
    std::unordered_map<std::string, std::vector<uint8_t>> dbKv;
    readBedrockDb(srcDir / "db", dbKv);

    // Extract player state & inventory from "~local_player"
    float playerPos[3]{static_cast<float>(bMeta.spawnX) + 0.5f, static_cast<float>(bMeta.spawnY), static_cast<float>(bMeta.spawnZ) + 0.5f};
    float yaw = -90.0f, pitch = 0.0f, health = 20.0f, hunger = 20.0f;
    int playerDim = 0;
    int gameMode = bMeta.gameMode;
    int selectedHotbar = 0;
    int itemsImported = 0;
    std::array<std::pair<std::string, int>, 36> mainSlots{};
    std::array<std::pair<std::string, int>, 4> armorSlots{};
    std::pair<std::string, int> offhandSlot{};

    if (auto it = dbKv.find("~local_player"); it != dbKv.end()) {
        NbtVal lp;
        NbtParser lpp(it->second.data(), it->second.size(), false);
        if (lpp.parseRoot(lp)) {
            if (const auto* pos = lp.get("Pos"); pos && pos->listVal.size() >= 3) {
                playerPos[0] = static_cast<float>(pos->listVal[0].asDouble(playerPos[0]));
                playerPos[1] = static_cast<float>(pos->listVal[1].asDouble(playerPos[1]));
                playerPos[2] = static_cast<float>(pos->listVal[2].asDouble(playerPos[2]));
            }
            if (const auto* rot = lp.get("Rotation"); rot && rot->listVal.size() >= 2) {
                yaw = static_cast<float>(rot->listVal[0].asDouble(-90.0)) - 90.0f;
                pitch = std::clamp(static_cast<float>(rot->listVal[1].asDouble(0.0)), -89.0f, 89.0f);
            }
            if (const auto* dimId = lp.get("DimensionId")) {
                int bd = dimId->asInt(0);
                playerDim = (bd == 1) ? 1 : ((bd == 2) ? 2 : 0);
            }
            if (const auto* gm = lp.get("PlayerGameMode")) {
                int pm = gm->asInt(gameMode);
                gameMode = (pm == 1 || pm == 3 || pm == 6) ? 1 : 0;
            }
            if (const auto* hl = lp.get("Health")) health = std::clamp(static_cast<float>(hl->asDouble(20.0)), 1.0f, 20.0f);

            auto parseBedrockItem = [](const NbtVal& itemTag) -> std::pair<std::string, int> {
                const auto* nm = itemTag.get("Name");
                if (!nm || nm->sVal.empty()) return {"", 0};
                int cnt = itemTag.get("Count") ? std::max(1, itemTag.get("Count")->asInt(1)) : 1;
                int dmg = itemTag.get("Damage") ? itemTag.get("Damage")->asInt(0) : 0;
                std::string nid = normalizeItemId(nm->sVal, dmg);
                if (nid.empty()) return {"", 0};
                return {nid, cnt};
            };

            if (const auto* inv = lp.get("Inventory")) {
                for (const auto& entry : inv->listVal) {
                    auto p = parseBedrockItem(entry);
                    int sl = entry.get("Slot") ? entry.get("Slot")->asInt(-1) : -1;
                    if (!p.first.empty() && sl >= 0 && sl < 36) {
                        mainSlots[static_cast<size_t>(sl)] = p;
                        ++itemsImported;
                    }
                }
            }
            if (const auto* arm = lp.get("Armor")) {
                for (size_t i = 0; i < std::min<size_t>(arm->listVal.size(), 4); ++i) {
                    auto p = parseBedrockItem(arm->listVal[i]);
                    if (!p.first.empty()) {
                        armorSlots[i] = p;
                        ++itemsImported;
                    }
                }
            }
            if (const auto* off = lp.get("Offhand"); off && !off->listVal.empty()) {
                auto p = parseBedrockItem(off->listVal[0]);
                if (!p.first.empty()) {
                    offhandSlot = p;
                    ++itemsImported;
                }
            }
        }
    }

    int yOffset = (bMeta.worldType == 1 && (playerPos[1] < 0.0f || bMeta.spawnY < 0)) ? 64 : 0;
    if (playerPos[1] < 0.0f) {
        yOffset = 64;
        playerPos[1] += 64.0f;
    }
    playerPos[1] = std::clamp(playerPos[1], 1.5f, 254.0f);

    // Group Bedrock SubChunk (0x2F) & BlockEntity (0x31) records per (dim, cx, cz)
    struct ChunkKeyTuple {
        int dim = 0, cx = 0, cz = 0;
        bool operator<(const ChunkKeyTuple& o) const {
            if (dim != o.dim) return dim < o.dim;
            if (cx != o.cx) return cx < o.cx;
            return cz < o.cz;
        }
    };
    struct BedrockSubChunkData {
        int subY = 0;
        std::vector<uint8_t> bytes;
    };
    std::map<ChunkKeyTuple, std::vector<BedrockSubChunkData>> subchunksByChunk;
    std::vector<RawImportedChest> importedChests;

    for (const auto& [key, val] : dbKv) {
        if (key.size() == 10 && key[8] == 0x2F) {
            int cx = static_cast<int>(static_cast<int32_t>(readU32LE(reinterpret_cast<const uint8_t*>(key.data()))));
            int cz = static_cast<int>(static_cast<int32_t>(readU32LE(reinterpret_cast<const uint8_t*>(key.data() + 4))));
            int subY = static_cast<int>(static_cast<int8_t>(key[9]));
            subchunksByChunk[{0, cx, cz}].push_back({subY, val});
        } else if (key.size() == 14 && key[12] == 0x2F) {
            int cx = static_cast<int>(static_cast<int32_t>(readU32LE(reinterpret_cast<const uint8_t*>(key.data()))));
            int cz = static_cast<int>(static_cast<int32_t>(readU32LE(reinterpret_cast<const uint8_t*>(key.data() + 4))));
            int bdim = static_cast<int>(static_cast<int32_t>(readU32LE(reinterpret_cast<const uint8_t*>(key.data() + 8))));
            int engDim = (bdim == 1) ? 1 : ((bdim == 2) ? 2 : 0);
            int subY = static_cast<int>(static_cast<int8_t>(key[13]));
            subchunksByChunk[{engDim, cx, cz}].push_back({subY, val});
        } else if ((key.size() == 9 && key[8] == 0x31) || (key.size() == 13 && key[12] == 0x31)) {
            int engDim = 0;
            if (key.size() == 13) {
                int bdim = static_cast<int>(static_cast<int32_t>(readU32LE(reinterpret_cast<const uint8_t*>(key.data() + 8))));
                engDim = (bdim == 1) ? 1 : ((bdim == 2) ? 2 : 0);
            }
            size_t pos = 0;
            while (pos < val.size()) {
                NbtVal be;
                size_t consumed = 0;
                NbtParser bep(val.data() + pos, val.size() - pos, false);
                if (!bep.parseRoot(be, &consumed) || consumed == 0) break;
                pos += consumed;
                std::string bid = be.get("id") ? be.get("id")->asString() : "";
                if (bid != "Chest" && bid != "TrappedChest" && bid != "Barrel") continue;
                const auto* itemsTag = be.get("Items");
                if (!itemsTag || itemsTag->listVal.empty()) continue;
                RawImportedChest rc;
                rc.x = be.get("x") ? be.get("x")->asInt(0) : 0;
                rc.y = (be.get("y") ? be.get("y")->asInt(0) : 0) + yOffset;
                rc.z = be.get("z") ? be.get("z")->asInt(0) : 0;
                rc.dim = engDim;
                if (rc.y < 0 || rc.y >= 256) continue;
                for (const auto& it : itemsTag->listVal) {
                    const auto* nm = it.get("Name");
                    if (!nm || nm->sVal.empty()) continue;
                    int cnt = it.get("Count") ? std::max(1, it.get("Count")->asInt(1)) : 1;
                    int dmg = it.get("Damage") ? it.get("Damage")->asInt(0) : 0;
                    int sl = it.get("Slot") ? it.get("Slot")->asInt(-1) : -1;
                    std::string nid = normalizeItemId(nm->sVal, dmg);
                    if (!nid.empty() && sl >= 0 && sl < 27) {
                        rc.items.push_back({sl, nid, cnt});
                    }
                }
                if (!rc.items.empty()) importedChests.push_back(std::move(rc));
            }
        }
    }

    bool inPlace = (dstSavesDir == srcDir);
    auto dstDir = inPlace ? srcDir : makeUniqueSubdir(dstSavesDir, bMeta.displayName);
    std::filesystem::create_directories(dstDir / "bedrock_chunks", ec);

    int convertedChunks = 0;
    int totalChunks = std::max(1, static_cast<int>(subchunksByChunk.size()));
    int chunkCounter = 0;

    for (const auto& [ck, subList] : subchunksByChunk) {
        if (cancelFlag && cancelFlag->load()) {
            std::filesystem::remove_all(dstDir, ec);
            if (!tempUnzip.empty()) std::filesystem::remove_all(tempUnzip, ec);
            res.error = "Importacion cancelada.";
            return res;
        }
        ++chunkCounter;
        report(chunkCounter, totalChunks, "Convirtiendo chunks Bedrock...", bMeta.displayName);

        std::vector<RawBlockPaletteEntry> palette;
        palette.push_back({"air", {}});
        std::unordered_map<std::string, uint16_t> palLookup;
        palLookup["air"] = 0;
        std::vector<uint16_t> blockIdx(16 * 256 * 16, 0);
        uint8_t biomes[256]{};
        uint8_t defBiome = (ck.dim == 1) ? 14 : (ck.dim == 2 ? 19 : 3);
        std::fill(std::begin(biomes), std::end(biomes), defBiome);

        auto addPaletteEntry = [&](RawBlockPaletteEntry rpe) -> uint16_t {
            std::sort(rpe.props.begin(), rpe.props.end(), [](const auto& a, const auto& b) {
                return a.key < b.key;
            });
            std::string sig = rpe.name;
            for (const auto& kv : rpe.props) sig += "|" + kv.key + "=" + kv.val;
            auto it = palLookup.find(sig);
            if (it != palLookup.end()) return it->second;
            if (palette.size() >= 65535) return 0;
            uint16_t nid = static_cast<uint16_t>(palette.size());
            palLookup[sig] = nid;
            palette.push_back(std::move(rpe));
            return nid;
        };

        for (const auto& sc : subList) {
            int subY = sc.subY;
            if (sc.bytes.size() < 3) continue;
            uint8_t scVer = sc.bytes[0];
            size_t p = 1;
            int numStorages = 1;
            if (scVer == 8) {
                numStorages = sc.bytes[p++];
            } else if (scVer == 9) {
                numStorages = sc.bytes[p++];
                if (p < sc.bytes.size()) subY = static_cast<int>(static_cast<int8_t>(sc.bytes[p++]));
            } else if (scVer != 1) {
                continue;
            }
            int baseY = subY * 16 + yOffset;
            if (baseY + 15 < 0 || baseY >= 256) continue;

            std::vector<bool> waterloggedLayer(4096, false);
            std::vector<uint16_t> layer0Global(4096, 0);

            for (int st = 0; st < numStorages && p < sc.bytes.size(); ++st) {
                uint8_t flags = sc.bytes[p++];
                int bpb = flags >> 1;
                std::vector<uint32_t> indices(4096, 0);
                if (bpb > 0) {
                    int perWord = 32 / bpb;
                    if (perWord <= 0) break;
                    int wordCount = (4096 + perWord - 1) / perWord;
                    if (p + static_cast<size_t>(wordCount) * 4 > sc.bytes.size()) break;
                    uint32_t mask = (bpb >= 32) ? 0xFFFFFFFFu : ((1u << bpb) - 1u);
                    for (int w = 0; w < wordCount; ++w) {
                        uint32_t word = readU32LE(sc.bytes.data() + p + static_cast<size_t>(w) * 4);
                        for (int k = 0; k < perWord; ++k) {
                            int bIdx = w * perWord + k;
                            if (bIdx < 4096) {
                                indices[static_cast<size_t>(bIdx)] = (word >> (k * bpb)) & mask;
                            }
                        }
                    }
                    p += static_cast<size_t>(wordCount) * 4;
                }
                int palCount = 1;
                if (bpb > 0) {
                    if (p + 4 > sc.bytes.size()) break;
                    palCount = static_cast<int>(readU32LE(sc.bytes.data() + p));
                    p += 4;
                }
                if (palCount <= 0 || palCount > 4096) break;

                std::vector<RawBlockPaletteEntry> scPal(static_cast<size_t>(palCount));
                for (int pi = 0; pi < palCount && p < sc.bytes.size(); ++pi) {
                    NbtVal blkTag;
                    size_t consumed = 0;
                    NbtParser bp(sc.bytes.data() + p, sc.bytes.size() - p, false);
                    if (!bp.parseRoot(blkTag, &consumed) || consumed == 0) break;
                    p += consumed;
                    scPal[static_cast<size_t>(pi)].name = stripNs(blkTag.get("name") ? blkTag.get("name")->asString("air") : "air");
                    if (const auto* states = blkTag.get("states"); states && states->type == 10) {
                        for (const auto& [sk, sv] : states->mapVal) {
                            scPal[static_cast<size_t>(pi)].props.push_back({sk, sv.asString()});
                        }
                    }
                }

                if (st == 0) {
                    std::vector<uint16_t> localMap(scPal.size(), 0);
                    for (size_t pi = 0; pi < scPal.size(); ++pi) {
                        localMap[pi] = addPaletteEntry(scPal[pi]);
                    }
                    for (int i = 0; i < 4096; ++i) {
                        if (indices[static_cast<size_t>(i)] < localMap.size()) {
                            layer0Global[static_cast<size_t>(i)] = localMap[indices[static_cast<size_t>(i)]];
                        }
                    }
                } else if (st == 1) {
                    for (int i = 0; i < 4096; ++i) {
                        uint32_t pi = indices[static_cast<size_t>(i)];
                        if (pi < scPal.size() && (scPal[pi].name == "water" || scPal[pi].name == "flowing_water")) {
                            waterloggedLayer[static_cast<size_t>(i)] = true;
                        }
                    }
                }
            }

            // Bedrock subchunks store voxel coordinates in XZY order: ((lx * 16) + lz) * 16 + ly
            for (int lx = 0; lx < 16; ++lx) {
                for (int lz = 0; lz < 16; ++lz) {
                    for (int ly = 0; ly < 16; ++ly) {
                        int wy = baseY + ly;
                        if (wy < 0 || wy >= 256) continue;
                        size_t brIdx = static_cast<size_t>((lx * 16 + lz) * 16 + ly);
                        uint16_t gIdx = layer0Global[brIdx];
                        if (gIdx != 0 && waterloggedLayer[brIdx]) {
                            RawBlockPaletteEntry wlEntry = palette[gIdx];
                            wlEntry.props.push_back({"waterlogged", "true"});
                            gIdx = addPaletteEntry(std::move(wlEntry));
                        }
                        blockIdx[static_cast<size_t>((wy * 16 + lz) * 16 + lx)] = gIdx;
                    }
                }
            }
        }

        auto chunkPath = dstDir / "bedrock_chunks" /
            ("d" + std::to_string(ck.dim) + "_c_" + std::to_string(ck.cx) + "_" + std::to_string(ck.cz) + ".bchk");
        if (writeBedrockChunkFile(chunkPath, palette, blockIdx, biomes)) {
            ++convertedChunks;
        }
    }

    writeWorldJson(dstDir, bMeta.displayName, bMeta.seed, gameMode, bMeta.timeOfDay, bMeta.totalTicks,
                   playerPos, yaw, pitch, health, hunger, playerDim, bMeta.worldType, false, "bedrock", yOffset);
    writeInventoryJson(dstDir, mainSlots, armorSlots, offhandSlot, selectedHotbar);
    writeChestsJson(dstDir, importedChests);

    if (!tempUnzip.empty()) std::filesystem::remove_all(tempUnzip, ec);

    res.success = true;
    res.folderName = dstDir.filename().string();
    res.displayName = bMeta.displayName;
    res.seed = bMeta.seed;
    res.worldType = bMeta.worldType;
    res.yOffset = yOffset;
    res.itemsImported = itemsImported;
    res.chunksOrRegions = convertedChunks;
    res.chestsImported = static_cast<int>(importedChests.size());

    if (cb) {
        WorldImportProgress doneP;
        doneP.done = true;
        doneP.success = true;
        doneP.completed = totalChunks;
        doneP.total = totalChunks;
        doneP.phase = "Mundo Bedrock importado";
        doneP.detail = bMeta.displayName;
        cb(doneP);
    }
    return res;
}

bool ExternalWorldImporter::loadBedrockChunkFile(const std::filesystem::path& bchkPath, RawImportedChunk& out) {
    out = RawImportedChunk{};
    std::vector<uint8_t> bytes;
    if (!readFileBytes(bchkPath, bytes) || bytes.size() < 8) return false;
    if (bytes[0] != 'M' || bytes[1] != 'C' || bytes[2] != 'B' || bytes[3] != '1') return false;
    uint32_t expectedLen = readU32LE(bytes.data() + 4);
    std::vector<uint8_t> raw;
    if (!decompressZlibWithBits(bytes.data() + 8, bytes.size() - 8, MAX_WBITS, raw)) return false;
    if (expectedLen > 0 && raw.size() != expectedLen) return false;

    const uint8_t* p = raw.data();
    const uint8_t* end = raw.data() + raw.size();
    bool ok = true;
    if (p + 2 > end) return false;
    uint16_t palCnt = readU16LE(p);
    p += 2;
    out.palette.resize(palCnt);
    for (uint16_t i = 0; i < palCnt && ok; ++i) {
        out.palette[i].name = readStr(p, end, ok);
        if (!ok || p + 2 > end) return false;
        uint16_t pcnt = readU16LE(p);
        p += 2;
        out.palette[i].props.resize(pcnt);
        for (uint16_t j = 0; j < pcnt && ok; ++j) {
            out.palette[i].props[j].key = readStr(p, end, ok);
            out.palette[i].props[j].val = readStr(p, end, ok);
        }
    }
    if (!ok || p + 256 > end) return false;
    std::memcpy(out.biomes, p, 256);
    p += 256;

    out.blockPaletteIndices.resize(16 * 256 * 16, 0);
    size_t idx = 0;
    while (idx < out.blockPaletteIndices.size() && p + 4 <= end) {
        uint16_t run = readU16LE(p);
        uint16_t val = readU16LE(p + 2);
        p += 4;
        if (run == 0) break;
        for (uint16_t k = 0; k < run && idx < out.blockPaletteIndices.size(); ++k) {
            out.blockPaletteIndices[idx++] = val;
        }
    }
    out.found = (idx == out.blockPaletteIndices.size());
    return out.found;
}

bool ExternalWorldImporter::runSelfTest() {
    auto tmpRoot = PathUtils::getSavesDir() / "_ext_import_test_tmp";
    std::error_code ec;
    std::filesystem::remove_all(tmpRoot, ec);
    std::filesystem::create_directories(tmpRoot, ec);

    // Helpers to construct Big-Endian Java NBT bytes and Little-Endian Bedrock bytes cleanly
    auto putU16BE = [](std::vector<uint8_t>& b, uint16_t v) {
        b.push_back(static_cast<uint8_t>(v >> 8)); b.push_back(static_cast<uint8_t>(v & 0xFF));
    };
    auto putU32BE = [](std::vector<uint8_t>& b, uint32_t v) {
        b.push_back(static_cast<uint8_t>((v >> 24) & 0xFF)); b.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF)); b.push_back(static_cast<uint8_t>(v & 0xFF));
    };
    auto putU64BE = [](std::vector<uint8_t>& b, uint64_t v) {
        for (int s = 56; s >= 0; s -= 8) b.push_back(static_cast<uint8_t>((v >> s) & 0xFF));
    };
    auto putNbtStrBE = [&](std::vector<uint8_t>& b, const std::string& s) {
        putU16BE(b, static_cast<uint16_t>(s.size()));
        b.insert(b.end(), s.begin(), s.end());
    };
    auto gzipBytes = [](const std::vector<uint8_t>& src) -> std::vector<uint8_t> {
        z_stream zs{};
        deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 16 + MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
        std::vector<uint8_t> out(compressBound(static_cast<uLong>(src.size())) + 32);
        zs.next_in = const_cast<Bytef*>(src.data());
        zs.avail_in = static_cast<uInt>(src.size());
        zs.next_out = out.data();
        zs.avail_out = static_cast<uInt>(out.size());
        deflate(&zs, Z_FINISH);
        out.resize(zs.total_out);
        deflateEnd(&zs);
        return out;
    };

    // 1. Build synthetic Java Edition world (seed=987654321, Inventory + Anvil r.0.0.mca chunk(0,0))
    auto jSrc = tmpRoot / "java_src";
    std::filesystem::create_directories(jSrc / "region", ec);
    {
        std::vector<uint8_t> nbt;
        nbt.push_back(10); putNbtStrBE(nbt, "");
        nbt.push_back(10); putNbtStrBE(nbt, "Data");
        nbt.push_back(3); putNbtStrBE(nbt, "DataVersion"); putU32BE(nbt, 4082);
        nbt.push_back(8); putNbtStrBE(nbt, "LevelName"); putNbtStrBE(nbt, "JavaTestWorld");
        nbt.push_back(4); putNbtStrBE(nbt, "RandomSeed"); putU64BE(nbt, 987654321ULL);
        nbt.push_back(3); putNbtStrBE(nbt, "SpawnX"); putU32BE(nbt, 4);
        nbt.push_back(3); putNbtStrBE(nbt, "SpawnY"); putU32BE(nbt, 66);
        nbt.push_back(3); putNbtStrBE(nbt, "SpawnZ"); putU32BE(nbt, 4);
        nbt.push_back(10); putNbtStrBE(nbt, "Player");
        nbt.push_back(9); putNbtStrBE(nbt, "Inventory"); nbt.push_back(10); putU32BE(nbt, 2);
        // Item 0: hotbar diamond_pickaxe
        nbt.push_back(1); putNbtStrBE(nbt, "Slot"); nbt.push_back(0);
        nbt.push_back(3); putNbtStrBE(nbt, "count"); putU32BE(nbt, 1);
        nbt.push_back(8); putNbtStrBE(nbt, "id"); putNbtStrBE(nbt, "minecraft:diamond_pickaxe");
        nbt.push_back(0);
        // Item 1: helmet slot 103 diamond_helmet
        nbt.push_back(1); putNbtStrBE(nbt, "Slot"); nbt.push_back(103);
        nbt.push_back(3); putNbtStrBE(nbt, "count"); putU32BE(nbt, 1);
        nbt.push_back(8); putNbtStrBE(nbt, "id"); putNbtStrBE(nbt, "minecraft:diamond_helmet");
        nbt.push_back(0);
        nbt.push_back(0); // end Player
        nbt.push_back(0); // end Data
        nbt.push_back(0); // end Root
        auto gz = gzipBytes(nbt);
        writeFileBytes(jSrc / "level.dat", gz.data(), gz.size());

        // Synthetic Anvil chunk (0,0) with section Y=4 (y=64) palette ["minecraft:stone"] + chest entity
        std::vector<uint8_t> cnbt;
        cnbt.push_back(10); putNbtStrBE(cnbt, "");
        cnbt.push_back(3); putNbtStrBE(cnbt, "DataVersion"); putU32BE(cnbt, 4082);
        cnbt.push_back(9); putNbtStrBE(cnbt, "sections"); cnbt.push_back(10); putU32BE(cnbt, 1);
        cnbt.push_back(1); putNbtStrBE(cnbt, "Y"); cnbt.push_back(4);
        cnbt.push_back(10); putNbtStrBE(cnbt, "block_states");
        cnbt.push_back(9); putNbtStrBE(cnbt, "palette"); cnbt.push_back(10); putU32BE(cnbt, 1);
        cnbt.push_back(8); putNbtStrBE(cnbt, "Name"); putNbtStrBE(cnbt, "minecraft:diamond_block");
        cnbt.push_back(0); // end pal[0]
        cnbt.push_back(0); // end block_states
        cnbt.push_back(0); // end section
        cnbt.push_back(9); putNbtStrBE(cnbt, "block_entities"); cnbt.push_back(10); putU32BE(cnbt, 1);
        cnbt.push_back(8); putNbtStrBE(cnbt, "id"); putNbtStrBE(cnbt, "minecraft:chest");
        cnbt.push_back(3); putNbtStrBE(cnbt, "x"); putU32BE(cnbt, 2);
        cnbt.push_back(3); putNbtStrBE(cnbt, "y"); putU32BE(cnbt, 64);
        cnbt.push_back(3); putNbtStrBE(cnbt, "z"); putU32BE(cnbt, 2);
        cnbt.push_back(9); putNbtStrBE(cnbt, "Items"); cnbt.push_back(10); putU32BE(cnbt, 1);
        cnbt.push_back(1); putNbtStrBE(cnbt, "Slot"); cnbt.push_back(0);
        cnbt.push_back(3); putNbtStrBE(cnbt, "count"); putU32BE(cnbt, 5);
        cnbt.push_back(8); putNbtStrBE(cnbt, "id"); putNbtStrBE(cnbt, "minecraft:emerald");
        cnbt.push_back(0); // end Item
        cnbt.push_back(0); // end chest BE
        cnbt.push_back(0); // end chunk

        std::vector<uint8_t> compChunk;
        compressZlib(cnbt.data(), cnbt.size(), compChunk);
        std::vector<uint8_t> mca(12288, 0);
        mca[0] = 0; mca[1] = 0; mca[2] = 2; mca[3] = 1; // offset 2 sectors, len 1 sector
        uint32_t pktLen = static_cast<uint32_t>(compChunk.size() + 1);
        mca[8192] = static_cast<uint8_t>((pktLen >> 24) & 0xFF);
        mca[8193] = static_cast<uint8_t>((pktLen >> 16) & 0xFF);
        mca[8194] = static_cast<uint8_t>((pktLen >> 8) & 0xFF);
        mca[8195] = static_cast<uint8_t>(pktLen & 0xFF);
        mca[8196] = 2; // zlib
        std::memcpy(mca.data() + 8197, compChunk.data(), compChunk.size());
        writeFileBytes(jSrc / "region" / "r.0.0.mca", mca.data(), mca.size());
    }

    auto jRes = importJavaWorld(jSrc, tmpRoot / "saves");
    RawImportedChunk jChunk;
    bool jChunkOk = jRes.success &&
                    loadJavaAnvilChunk(tmpRoot / "saves" / jRes.folderName, 0, 0, 0, jRes.yOffset, jRes.seed, jChunk) &&
                    jChunk.found && !jChunk.chests.empty() && jChunk.chests[0].items[0].itemId == "emerald" &&
                    jRes.seed == 987654321ULL && jRes.itemsImported == 2;

    // 2. Build synthetic Bedrock world (LE level.dat + WAL .log with ~local_player + subchunk v9 + chest)
    auto bSrc = tmpRoot / "bedrock_src";
    std::filesystem::create_directories(bSrc / "db", ec);
    {
        writeFileBytes(bSrc / "levelname.txt", reinterpret_cast<const uint8_t*>("BedrockTestWorld"), 16);
        auto putU16LE = [](std::vector<uint8_t>& b, uint16_t v) {
            b.push_back(static_cast<uint8_t>(v & 0xFF)); b.push_back(static_cast<uint8_t>(v >> 8));
        };
        auto putU32LE = [](std::vector<uint8_t>& b, uint32_t v) {
            b.push_back(static_cast<uint8_t>(v & 0xFF)); b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
            b.push_back(static_cast<uint8_t>((v >> 16) & 0xFF)); b.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
        };
        auto putU64LE = [&](std::vector<uint8_t>& b, uint64_t v) {
            for (int s = 0; s < 64; s += 8) b.push_back(static_cast<uint8_t>((v >> s) & 0xFF));
        };
        auto putNbtStrLE = [&](std::vector<uint8_t>& b, const std::string& s) {
            putU16LE(b, static_cast<uint16_t>(s.size()));
            b.insert(b.end(), s.begin(), s.end());
        };
        auto putVar32 = [](std::vector<uint8_t>& b, uint32_t v) {
            while (v >= 0x80) { b.push_back(static_cast<uint8_t>((v & 0x7F) | 0x80)); v >>= 7; }
            b.push_back(static_cast<uint8_t>(v));
        };

        std::vector<uint8_t> bnbt;
        bnbt.push_back(10); putNbtStrLE(bnbt, "");
        bnbt.push_back(4); putNbtStrLE(bnbt, "RandomSeed"); putU64LE(bnbt, 1122334455ULL);
        bnbt.push_back(3); putNbtStrLE(bnbt, "GameType"); putU32LE(bnbt, 0);
        bnbt.push_back(3); putNbtStrLE(bnbt, "Generator"); putU32LE(bnbt, 1);
        bnbt.push_back(3); putNbtStrLE(bnbt, "SpawnX"); putU32LE(bnbt, 8);
        bnbt.push_back(3); putNbtStrLE(bnbt, "SpawnY"); putU32LE(bnbt, 70);
        bnbt.push_back(3); putNbtStrLE(bnbt, "SpawnZ"); putU32LE(bnbt, 8);
        bnbt.push_back(0);
        std::vector<uint8_t> bdat;
        putU32LE(bdat, 10);
        putU32LE(bdat, static_cast<uint32_t>(bnbt.size()));
        bdat.insert(bdat.end(), bnbt.begin(), bnbt.end());
        writeFileBytes(bSrc / "level.dat", bdat.data(), bdat.size());

        // Write ~local_player + SubChunk v9 (chunk 0,0 subY 4, single palette gold_block) in 000001.log WAL
        std::vector<uint8_t> lpNbt;
        lpNbt.push_back(10); putNbtStrLE(lpNbt, "");
        lpNbt.push_back(9); putNbtStrLE(lpNbt, "Inventory"); lpNbt.push_back(10); putU32LE(lpNbt, 1);
        lpNbt.push_back(1); putNbtStrLE(lpNbt, "Slot"); lpNbt.push_back(0);
        lpNbt.push_back(1); putNbtStrLE(lpNbt, "Count"); lpNbt.push_back(7);
        lpNbt.push_back(8); putNbtStrLE(lpNbt, "Name"); putNbtStrLE(lpNbt, "minecraft:netherite_sword");
        lpNbt.push_back(0);
        lpNbt.push_back(0);

        std::vector<uint8_t> blkNbt;
        blkNbt.push_back(10); putNbtStrLE(blkNbt, "");
        blkNbt.push_back(8); putNbtStrLE(blkNbt, "name"); putNbtStrLE(blkNbt, "minecraft:gold_block");
        blkNbt.push_back(0);
        std::vector<uint8_t> subVal = {9, 1, 4, 0}; // ver=9, storages=1, subY=4, flags=0 (bpb=0 uniform)
        subVal.insert(subVal.end(), blkNbt.begin(), blkNbt.end());

        std::string scKey(10, '\0');
        scKey[8] = 0x2F; scKey[9] = 4;

        std::vector<uint8_t> batch;
        putU64LE(batch, 1);
        putU32LE(batch, 2);
        batch.push_back(1); putVar32(batch, 13);
        const char* lpk = "~local_player";
        batch.insert(batch.end(), lpk, lpk + 13);
        putVar32(batch, static_cast<uint32_t>(lpNbt.size()));
        batch.insert(batch.end(), lpNbt.begin(), lpNbt.end());
        batch.push_back(1); putVar32(batch, 10);
        batch.insert(batch.end(), scKey.begin(), scKey.end());
        putVar32(batch, static_cast<uint32_t>(subVal.size()));
        batch.insert(batch.end(), subVal.begin(), subVal.end());

        std::vector<uint8_t> wal;
        putU32LE(wal, 0); // CRC placeholder (not checked in importer)
        putU16LE(wal, static_cast<uint16_t>(batch.size()));
        wal.push_back(1); // Full record
        wal.insert(wal.end(), batch.begin(), batch.end());
        writeFileBytes(bSrc / "db" / "000001.log", wal.data(), wal.size());
    }

    auto bRes = importBedrockWorld(bSrc, tmpRoot / "saves");
    RawImportedChunk bChunk;
    bool bChunkOk = bRes.success &&
                    bRes.seed == 1122334455ULL && bRes.itemsImported == 1 && bRes.chunksOrRegions == 1 &&
                    loadBedrockChunkFile(tmpRoot / "saves" / bRes.folderName / "bedrock_chunks" / "d0_c_0_0.bchk", bChunk) &&
                    bChunk.found && bChunk.palette.size() >= 2 && bChunk.palette[1].name == "gold_block";

    std::filesystem::remove_all(tmpRoot, ec);
    return jChunkOk && bChunkOk;
}

} // namespace mc
