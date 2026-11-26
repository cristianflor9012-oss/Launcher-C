#include "launcher/AssetExtractor.hpp"
#include "core/Logger.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <nlohmann/json.hpp>
#include <zlib.h>

namespace mc {

namespace {

uint16_t readLE16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t readLE32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

bool isSafeRelativePath(const std::string& rel) {
    if (rel.empty() || rel.front() == '/' || rel.front() == '\\') return false;
    if (rel.find("..") != std::string::npos) return false;
    if (rel.find(':') != std::string::npos) return false;
    return true;
}

struct ZipEntry {
    std::string name;
    uint16_t method = 0;
    uint32_t compSize = 0;
    uint32_t uncompSize = 0;
    uint32_t localHeaderOffset = 0;
};

bool parseZipCentralDirectory(std::ifstream& in, uint64_t fileSize, std::vector<ZipEntry>& outEntries, std::string& outErr) {
    const uint64_t searchStart = (fileSize > 65557ULL) ? (fileSize - 65557ULL) : 0ULL;
    const size_t searchLen = static_cast<size_t>(fileSize - searchStart);
    std::vector<uint8_t> tail(searchLen);
    in.seekg(static_cast<std::streamoff>(searchStart), std::ios::beg);
    in.read(reinterpret_cast<char*>(tail.data()), static_cast<std::streamsize>(searchLen));
    if (!in) {
        outErr = "No se pudo leer el indice ZIP del archivo .jar";
        return false;
    }

    int64_t eocdOffset = -1;
    for (int64_t i = static_cast<int64_t>(searchLen) - 22; i >= 0; --i) {
        if (tail[static_cast<size_t>(i)] == 0x50 &&
            tail[static_cast<size_t>(i + 1)] == 0x4B &&
            tail[static_cast<size_t>(i + 2)] == 0x05 &&
            tail[static_cast<size_t>(i + 3)] == 0x06) {
            uint16_t commentLen = readLE16(&tail[static_cast<size_t>(i + 20)]);
            if (static_cast<uint64_t>(i) + 22 + commentLen == searchLen) {
                eocdOffset = i;
                break;
            }
        }
    }
    if (eocdOffset < 0) {
        outErr = "Archivo .jar invalido (falta firma EOCD ZIP)";
        return false;
    }

    const uint8_t* eocd = tail.data() + eocdOffset;
    const uint16_t totalEntries = readLE16(eocd + 10);
    const uint32_t cdSize = readLE32(eocd + 12);
    const uint32_t cdOffset = readLE32(eocd + 16);
    if (static_cast<uint64_t>(cdOffset) + cdSize > fileSize) {
        outErr = "Directorio central ZIP corrupto";
        return false;
    }

    std::vector<uint8_t> cd(cdSize);
    in.seekg(static_cast<std::streamoff>(cdOffset), std::ios::beg);
    in.read(reinterpret_cast<char*>(cd.data()), static_cast<std::streamsize>(cdSize));
    if (!in) {
        outErr = "No se pudo leer el directorio central ZIP";
        return false;
    }

    outEntries.clear();
    outEntries.reserve(totalEntries);
    size_t pos = 0;
    while (pos + 46 <= cd.size()) {
        if (cd[pos] != 0x50 || cd[pos + 1] != 0x4B || cd[pos + 2] != 0x01 || cd[pos + 3] != 0x02) {
            break;
        }
        uint16_t method = readLE16(cd.data() + pos + 10);
        uint32_t compSize = readLE32(cd.data() + pos + 20);
        uint32_t uncompSize = readLE32(cd.data() + pos + 24);
        uint16_t nameLen = readLE16(cd.data() + pos + 28);
        uint16_t extraLen = readLE16(cd.data() + pos + 30);
        uint16_t commLen = readLE16(cd.data() + pos + 32);
        uint32_t localOff = readLE32(cd.data() + pos + 42);

        if (pos + 46 + nameLen > cd.size()) break;
        std::string name(reinterpret_cast<const char*>(cd.data() + pos + 46), nameLen);
        pos += 46 + nameLen + extraLen + commLen;

        if (name.empty() || name.back() == '/') continue;
        if (!isSafeRelativePath(name)) continue;

        bool want = (name.rfind("assets/", 0) == 0 || name.rfind("data/", 0) == 0 ||
                     name == "pack.mcmeta" || name == "version.json");
        if (!want) continue;

        ZipEntry e;
        e.name = std::move(name);
        e.method = method;
        e.compSize = compSize;
        e.uncompSize = uncompSize;
        e.localHeaderOffset = localOff;
        outEntries.push_back(std::move(e));
    }
    return true;
}

bool inflateEntryToFile(std::ifstream& in, const ZipEntry& e, const std::filesystem::path& targetPath, std::string& outErr) {
    std::error_code ec;
    if (std::filesystem::is_regular_file(targetPath, ec) &&
        std::filesystem::file_size(targetPath, ec) == e.uncompSize) {
        return true; // Cached cleanly
    }

    uint8_t lh[30]{};
    in.seekg(static_cast<std::streamoff>(e.localHeaderOffset), std::ios::beg);
    in.read(reinterpret_cast<char*>(lh), 30);
    if (!in || lh[0] != 0x50 || lh[1] != 0x4B || lh[2] != 0x03 || lh[3] != 0x04) {
        outErr = "Cabecera local ZIP invalida en " + e.name;
        return false;
    }

    const uint16_t nameLen = readLE16(lh + 26);
    const uint16_t extraLen = readLE16(lh + 28);
    in.seekg(static_cast<std::streamoff>(e.localHeaderOffset + 30 + nameLen + extraLen), std::ios::beg);

    std::vector<uint8_t> comp(e.compSize);
    if (e.compSize > 0) {
        in.read(reinterpret_cast<char*>(comp.data()), static_cast<std::streamsize>(e.compSize));
        if (!in) {
            outErr = "Error leyendo entrada comprimida: " + e.name;
            return false;
        }
    }

    std::vector<uint8_t> raw;
    if (e.method == 0) {
        raw = std::move(comp);
    } else if (e.method == 8) {
        raw.resize(e.uncompSize);
        if (e.uncompSize > 0) {
            z_stream zs{};
            zs.next_in = comp.data();
            zs.avail_in = static_cast<uInt>(comp.size());
            zs.next_out = raw.data();
            zs.avail_out = static_cast<uInt>(raw.size());
            if (inflateInit2(&zs, -MAX_WBITS) != Z_OK) {
                outErr = "Fallo inflateInit2 en " + e.name;
                return false;
            }
            int rc = inflate(&zs, Z_FINISH);
            inflateEnd(&zs);
            if (rc != Z_STREAM_END) {
                outErr = "Descompresion zlib incompleta en " + e.name;
                return false;
            }
        }
    } else {
        // Skip unsupported compression method gracefully
        return true;
    }

    std::filesystem::create_directories(targetPath.parent_path(), ec);
    std::ofstream out(targetPath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        outErr = "No se pudo escribir: " + targetPath.string();
        return false;
    }
    if (!raw.empty()) {
        out.write(reinterpret_cast<const char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
    }
    return static_cast<bool>(out);
}

} // namespace

std::vector<std::string> AssetExtractor::listMinecraftVersions(const std::filesystem::path& mcDir) {
    namespace fs = std::filesystem;
    std::vector<std::string> found;
    std::error_code ec;
    fs::path versDir = mcDir / "versions";
    if (!fs::is_directory(versDir, ec)) return found;

    static const std::vector<std::string> preferred = {
        "26.4-snapshot-7", "26.3", "26.2", "26.1.1", "1.21.4", "1.21.1", "1.20.1"
    };
    for (const auto& p : preferred) {
        if (fs::is_regular_file(versDir / p / (p + ".jar"), ec) &&
            fs::is_regular_file(versDir / p / (p + ".json"), ec)) {
            found.push_back(p);
        }
    }

    std::vector<std::string> others;
    for (const auto& entry : fs::directory_iterator(versDir, ec)) {
        if (!entry.is_directory(ec)) continue;
        std::string name = entry.path().filename().string();
        if (std::find(found.begin(), found.end(), name) != found.end()) continue;
        if (fs::is_regular_file(entry.path() / (name + ".jar"), ec) &&
            fs::is_regular_file(entry.path() / (name + ".json"), ec)) {
            others.push_back(name);
        }
    }
    std::sort(others.rbegin(), others.rend());
    found.insert(found.end(), others.begin(), others.end());
    return found;
}

ResourceSummary AssetExtractor::inspectResources(const std::filesystem::path& resDir) {
    namespace fs = std::filesystem;
    ResourceSummary s;
    std::error_code ec;
    fs::path assetsMc = resDir / "assets" / "minecraft";
    fs::path dataMc = resDir / "data" / "minecraft";
    if (!fs::is_directory(assetsMc / "textures", ec) || !fs::is_directory(dataMc / "recipe", ec)) {
        return s;
    }
    s.valid = true;

    fs::path manPath = resDir / "extraction_manifest.json";
    if (fs::is_regular_file(manPath, ec)) {
        try {
            std::ifstream in(manPath);
            nlohmann::json j;
            in >> j;
            s.sourceVersion = j.value("source_version", "");
            if (j.contains("summary") && j["summary"].is_object()) {
                s.textureFiles = j["summary"].value("textures_png", 0);
                s.soundFiles = j["summary"].value("sounds_ogg", 0);
                s.recipeFiles = j["summary"].value("recipes_json", 0);
                return s;
            }
        } catch (...) {
        }
    }

    auto countPng = [&](const fs::path& dir, const char* ext) {
        int c = 0;
        for (const auto& e : fs::recursive_directory_iterator(dir, ec)) {
            if (e.is_regular_file(ec) && e.path().extension() == ext) ++c;
        }
        return c;
    };
    s.textureFiles = countPng(assetsMc / "textures", ".png");
    s.soundFiles = fs::is_directory(assetsMc / "sounds", ec) ? countPng(assetsMc / "sounds", ".ogg") : 0;
    s.recipeFiles = countPng(dataMc / "recipe", ".json");
    return s;
}

bool AssetExtractor::extractFromMinecraftDir(const std::filesystem::path& mcDir,
                                             const std::string& requestedVersion,
                                             const std::filesystem::path& outResourcesDir,
                                             const ProgressCallback& cb,
                                             std::atomic<bool>* cancelFlag) {
    namespace fs = std::filesystem;
    std::error_code ec;

    auto emit = [&](const ExtractionProgress& p) {
        if (cb) cb(p);
    };

    ExtractionProgress prog;
    prog.running = true;
    prog.phase = "Buscando version de Minecraft...";
    emit(prog);

    auto versions = listMinecraftVersions(mcDir);
    if (versions.empty()) {
        prog.running = false;
        prog.done = true;
        prog.error = "No se encontro una instalacion valida (.jar + .json) en " + (mcDir / "versions").string();
        emit(prog);
        return false;
    }

    std::string chosenVer = versions.front();
    if (!requestedVersion.empty() &&
        std::find(versions.begin(), versions.end(), requestedVersion) != versions.end()) {
        chosenVer = requestedVersion;
    }

    fs::path jarPath = mcDir / "versions" / chosenVer / (chosenVer + ".jar");
    fs::path jsonPath = mcDir / "versions" / chosenVer / (chosenVer + ".json");
    fs::create_directories(outResourcesDir, ec);

    prog.phase = "Leyendo JAR (" + chosenVer + ")...";
    emit(prog);

    std::ifstream jarIn(jarPath, std::ios::binary);
    if (!jarIn.is_open()) {
        prog.running = false;
        prog.done = true;
        prog.error = "No se pudo abrir " + jarPath.string();
        emit(prog);
        return false;
    }
    uint64_t jarSize = fs::file_size(jarPath, ec);
    std::vector<ZipEntry> entries;
    std::string err;
    if (!parseZipCentralDirectory(jarIn, jarSize, entries, err)) {
        prog.running = false;
        prog.done = true;
        prog.error = err;
        emit(prog);
        return false;
    }

    // Read Asset Index if present (for audio/lang/icons)
    struct ObjTask {
        fs::path src;
        fs::path dst;
        uint64_t size = 0;
    };
    std::vector<ObjTask> objTasks;
    std::string indexId;
    try {
        std::ifstream vin(jsonPath);
        nlohmann::json vj;
        vin >> vj;
        if (vj.contains("assetIndex") && vj["assetIndex"].is_object()) {
            indexId = vj["assetIndex"].value("id", "");
        }
        if (!indexId.empty()) {
            fs::path idxFile = mcDir / "assets" / "indexes" / (indexId + ".json");
            if (fs::is_regular_file(idxFile, ec)) {
                std::ifstream idxIn(idxFile);
                nlohmann::json idxJ;
                idxIn >> idxJ;
                if (idxJ.contains("objects") && idxJ["objects"].is_object()) {
                    fs::path objectsDir = mcDir / "assets" / "objects";
                    for (auto it = idxJ["objects"].begin(); it != idxJ["objects"].end(); ++it) {
                        std::string rel = it.key();
                        if (!isSafeRelativePath(rel)) continue;
                        std::string hash = it.value().value("hash", "");
                        uint64_t sz = it.value().value("size", 0ULL);
                        if (hash.size() < 2) continue;
                        fs::path src = objectsDir / hash.substr(0, 2) / hash;
                        fs::path dst = (rel == "pack.mcmeta") ? (outResourcesDir / rel) : (outResourcesDir / "assets" / rel);
                        objTasks.push_back({std::move(src), std::move(dst), sz});
                    }
                }
            }
        }
    } catch (...) {
    }

    prog.totalItems = static_cast<int>(entries.size() + objTasks.size());
    prog.phase = "Extrayendo texturas, modelos y recetas...";
    emit(prog);

    for (size_t i = 0; i < entries.size(); ++i) {
        if (cancelFlag && cancelFlag->load()) {
            prog.running = false;
            prog.done = true;
            prog.error = "Extraccion cancelada";
            emit(prog);
            return false;
        }
        const auto& e = entries[i];
        fs::path target = outResourcesDir / fs::path(e.name);
        if (!inflateEntryToFile(jarIn, e, target, err)) {
            prog.running = false;
            prog.done = true;
            prog.error = err;
            emit(prog);
            return false;
        }
        prog.completedItems = static_cast<int>(i + 1);
        prog.bytesWritten += e.uncompSize;
        if ((i & 63) == 0 || i + 1 == entries.size()) {
            prog.detail = e.name;
            emit(prog);
        }
    }

    prog.phase = "Copiando sonidos, musica e idiomas...";
    for (size_t i = 0; i < objTasks.size(); ++i) {
        if (cancelFlag && cancelFlag->load()) {
            prog.running = false;
            prog.done = true;
            prog.error = "Extraccion cancelada";
            emit(prog);
            return false;
        }
        const auto& t = objTasks[i];
        if (fs::is_regular_file(t.src, ec)) {
            bool cached = fs::is_regular_file(t.dst, ec) && fs::file_size(t.dst, ec) == t.size;
            if (!cached) {
                fs::create_directories(t.dst.parent_path(), ec);
                fs::copy_file(t.src, t.dst, fs::copy_options::overwrite_existing, ec);
            }
            prog.bytesWritten += t.size;
        }
        prog.completedItems = static_cast<int>(entries.size() + i + 1);
        if ((i & 63) == 0 || i + 1 == objTasks.size()) {
            prog.detail = t.dst.filename().string();
            emit(prog);
        }
    }

    try {
        nlohmann::json man = {
            {"source_version", chosenVer},
            {"asset_index", indexId},
            {"extracted_by", "C Launcher"}
        };
        std::ofstream mf(outResourcesDir / "extraction_manifest.json");
        mf << man.dump(2);
    } catch (...) {
    }

    prog.running = false;
    prog.done = true;
    prog.success = true;
    prog.phase = "Recursos listos (" + chosenVer + ")";
    prog.detail = "";
    emit(prog);
    return true;
}

bool AssetExtractor::importResourcesFolder(const std::filesystem::path& srcResourcesDir,
                                           const std::filesystem::path& dstResourcesDir,
                                           const ProgressCallback& cb,
                                           std::atomic<bool>* cancelFlag) {
    namespace fs = std::filesystem;
    std::error_code ec;
    ExtractionProgress prog;
    prog.running = true;

    fs::path resolvedSrc = srcResourcesDir;
    if (!fs::is_directory(resolvedSrc / "assets" / "minecraft", ec) &&
        fs::is_directory(resolvedSrc / "resources" / "assets" / "minecraft", ec)) {
        resolvedSrc /= "resources";
    }
    if (!fs::is_directory(resolvedSrc / "assets" / "minecraft", ec) ||
        !fs::is_directory(resolvedSrc / "data" / "minecraft", ec)) {
        prog.running = false;
        prog.done = true;
        prog.error = "La carpeta seleccionada no contiene assets/minecraft y data/minecraft";
        if (cb) cb(prog);
        return false;
    }

    fs::path canonSrc = fs::weakly_canonical(resolvedSrc, ec);
    fs::path canonDst = fs::weakly_canonical(dstResourcesDir, ec);
    if (!canonSrc.empty() && !canonDst.empty() && canonSrc == canonDst) {
        prog.running = false;
        prog.done = true;
        prog.success = true;
        prog.phase = "Recursos listos";
        if (cb) cb(prog);
        return true;
    }

    std::vector<fs::path> files;
    for (const auto& entry : fs::recursive_directory_iterator(resolvedSrc, ec)) {
        if (entry.is_regular_file(ec)) files.push_back(entry.path());
    }
    prog.totalItems = static_cast<int>(files.size());
    prog.phase = "Importando carpeta resources...";
    if (cb) cb(prog);

    for (size_t i = 0; i < files.size(); ++i) {
        if (cancelFlag && cancelFlag->load()) {
            prog.running = false;
            prog.done = true;
            prog.error = "Importacion cancelada";
            if (cb) cb(prog);
            return false;
        }
        fs::path rel = fs::relative(files[i], resolvedSrc, ec);
        fs::path target = dstResourcesDir / rel;
        uint64_t sz = fs::file_size(files[i], ec);
        bool cached = fs::is_regular_file(target, ec) && fs::file_size(target, ec) == sz;
        if (!cached) {
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(files[i], target, fs::copy_options::overwrite_existing, ec);
        }
        prog.completedItems = static_cast<int>(i + 1);
        prog.bytesWritten += sz;
        if ((i & 63) == 0 || i + 1 == files.size()) {
            prog.detail = rel.string();
            if (cb) cb(prog);
        }
    }

    prog.running = false;
    prog.done = true;
    prog.success = true;
    prog.phase = "Recursos importados correctamente";
    prog.detail = "";
    if (cb) cb(prog);
    return true;
}

bool AssetExtractor::runSelfTest() {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path tmpRoot = fs::temp_directory_path(ec) / "c_launcher_extractor_test";
    fs::remove_all(tmpRoot, ec);

    // Build a valid minimal uncompressed + deflated ZIP (.jar) fixture + indexed asset
    const std::string ver = "test-1.0";
    fs::path vdir = tmpRoot / "mc" / "versions" / ver;
    fs::path idxDir = tmpRoot / "mc" / "assets" / "indexes";
    fs::path objDir = tmpRoot / "mc" / "assets" / "objects" / "ab";
    fs::create_directories(vdir, ec);
    fs::create_directories(idxDir, ec);
    fs::create_directories(objDir, ec);

    const std::string payload = "C_LAUNCHER_OK";
    {
        std::ofstream f(objDir / "abcdef1234", std::ios::binary);
        f << "SND";
    }
    {
        std::ofstream f(idxDir / "99.json");
        f << R"({"objects":{"minecraft/lang/es_es.json":{"hash":"abcdef1234","size":3}}})";
    }
    {
        std::ofstream f(vdir / (ver + ".json"));
        f << R"({"assetIndex":{"id":"99"}})";
    }

    // Create minimal Stored ZIP with assets/minecraft/textures/block/stone.png and data/minecraft/recipe/test.json
    auto writeZip = [&](const fs::path& zipPath) {
        struct Rec { std::string name; std::string data; uint32_t offset = 0; };
        std::vector<Rec> recs = {
            {"assets/minecraft/textures/block/stone.png", payload},
            {"data/minecraft/recipe/test.json", R"({"type":"minecraft:crafting_shaped"})"}
        };
        std::vector<uint8_t> buf;
        auto push16 = [&](uint16_t v) { buf.push_back(v & 0xff); buf.push_back((v >> 8) & 0xff); };
        auto push32 = [&](uint32_t v) {
            buf.push_back(v & 0xff); buf.push_back((v >> 8) & 0xff);
            buf.push_back((v >> 16) & 0xff); buf.push_back((v >> 24) & 0xff);
        };
        for (auto& r : recs) {
            r.offset = static_cast<uint32_t>(buf.size());
            push32(0x04034B50u);
            push16(20); push16(0); push16(0); push16(0); push16(0);
            push32(0); // CRC unused by our extractor
            push32(static_cast<uint32_t>(r.data.size()));
            push32(static_cast<uint32_t>(r.data.size()));
            push16(static_cast<uint16_t>(r.name.size()));
            push16(0);
            buf.insert(buf.end(), r.name.begin(), r.name.end());
            buf.insert(buf.end(), r.data.begin(), r.data.end());
        }
        uint32_t cdStart = static_cast<uint32_t>(buf.size());
        for (const auto& r : recs) {
            push32(0x02014B50u);
            push16(20); push16(20); push16(0); push16(0); push16(0); push16(0);
            push32(0);
            push32(static_cast<uint32_t>(r.data.size()));
            push32(static_cast<uint32_t>(r.data.size()));
            push16(static_cast<uint16_t>(r.name.size()));
            push16(0); push16(0); push16(0); push16(0);
            push32(0);
            push32(r.offset);
            buf.insert(buf.end(), r.name.begin(), r.name.end());
        }
        uint32_t cdSize = static_cast<uint32_t>(buf.size()) - cdStart;
        push32(0x06054B50u);
        push16(0); push16(0);
        push16(static_cast<uint16_t>(recs.size()));
        push16(static_cast<uint16_t>(recs.size()));
        push32(cdSize);
        push32(cdStart);
        push16(0);
        std::ofstream out(zipPath, std::ios::binary);
        out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    };
    writeZip(vdir / (ver + ".jar"));

    fs::path outRes = tmpRoot / "out_resources";
    bool ok = extractFromMinecraftDir(tmpRoot / "mc", ver, outRes, nullptr, nullptr);
    bool filesOk = false;
    if (ok) {
        std::ifstream f1(outRes / "assets" / "minecraft" / "textures" / "block" / "stone.png", std::ios::binary);
        std::string got1((std::istreambuf_iterator<char>(f1)), std::istreambuf_iterator<char>());
        std::ifstream f2(outRes / "assets" / "minecraft" / "lang" / "es_es.json", std::ios::binary);
        std::string got2((std::istreambuf_iterator<char>(f2)), std::istreambuf_iterator<char>());
        ResourceSummary sum = inspectResources(outRes);
        filesOk = (got1 == payload) && (got2 == "SND") && sum.valid && sum.sourceVersion == ver;
    }
    fs::remove_all(tmpRoot, ec);
    return ok && filesOk;
}

} // namespace mc
