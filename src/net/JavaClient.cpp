#include "net/JavaClient.hpp"
#include "core/Logger.hpp"
#include "entity/Player.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstring>
#include <fstream>
#include <nlohmann/json.hpp>
#ifndef _WIN32
#include <arpa/nameser.h>
#include <netinet/tcp.h>
#include <resolv.h>
#endif
#include <zlib.h>

namespace mc {

namespace {

// Self-contained RFC 1321 MD5 for Java OfflinePlayer UUIDv3 generation
struct Md5Ctx {
    uint32_t s[4]{0x67452301u, 0xefcdab89u, 0x98badcfeu, 0x10325476u};
    uint64_t bits = 0;
    uint8_t buf[64]{};
    size_t pos = 0;

    static void step(uint32_t st[4], const uint8_t block[64]) {
        static const uint32_t k[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
            0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
            0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
            0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
            0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
            0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
            0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
        };
        static const uint32_t r[64] = {
            7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
            5, 9,14,20,5, 9,14,20,5, 9,14,20,5, 9,14,20,
            4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
            6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21
        };
        uint32_t w[16];
        for (int i = 0; i < 16; ++i) {
            w[i] = static_cast<uint32_t>(block[i * 4]) |
                   (static_cast<uint32_t>(block[i * 4 + 1]) << 8) |
                   (static_cast<uint32_t>(block[i * 4 + 2]) << 16) |
                   (static_cast<uint32_t>(block[i * 4 + 3]) << 24);
        }
        uint32_t a = st[0], b = st[1], c = st[2], d = st[3];
        for (int i = 0; i < 64; ++i) {
            uint32_t f, g;
            if (i < 16) { f = (b & c) | ((~b) & d); g = i; }
            else if (i < 32) { f = (d & b) | ((~d) & c); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) % 16; }
            else { f = c ^ (b | (~d)); g = (7 * i) % 16; }
            uint32_t tmp = d;
            d = c;
            c = b;
            uint32_t sum = a + f + k[i] + w[g];
            b = b + ((sum << r[i]) | (sum >> (32 - r[i])));
            a = tmp;
        }
        st[0] += a; st[1] += b; st[2] += c; st[3] += d;
    }

    void update(const uint8_t* data, size_t len) {
        bits += len * 8;
        for (size_t i = 0; i < len; ++i) {
            buf[pos++] = data[i];
            if (pos == 64) { step(s, buf); pos = 0; }
        }
    }

    void finish(uint8_t out[16]) {
        buf[pos++] = 0x80;
        if (pos > 56) {
            while (pos < 64) buf[pos++] = 0;
            step(s, buf);
            pos = 0;
        }
        while (pos < 56) buf[pos++] = 0;
        for (int i = 0; i < 8; ++i) buf[56 + i] = static_cast<uint8_t>((bits >> (i * 8)) & 0xff);
        step(s, buf);
        for (int i = 0; i < 4; ++i) {
            out[i * 4 + 0] = static_cast<uint8_t>(s[i] & 0xff);
            out[i * 4 + 1] = static_cast<uint8_t>((s[i] >> 8) & 0xff);
            out[i * 4 + 2] = static_cast<uint8_t>((s[i] >> 16) & 0xff);
            out[i * 4 + 3] = static_cast<uint8_t>((s[i] >> 24) & 0xff);
        }
    }
};

struct BufWriter {
    std::vector<uint8_t> d;
    void u8(uint8_t v) { d.push_back(v); }
    void bl(bool b) { d.push_back(b ? 1 : 0); }
    void u16(uint16_t v) { d.push_back((v >> 8) & 0xff); d.push_back(v & 0xff); }
    void s16(int16_t v) { u16(static_cast<uint16_t>(v)); }
    void s32(int32_t v) {
        for (int s = 24; s >= 0; s -= 8) d.push_back(static_cast<uint8_t>((v >> s) & 0xff));
    }
    void s64(int64_t v) {
        for (int s = 56; s >= 0; s -= 8) d.push_back(static_cast<uint8_t>((v >> s) & 0xff));
    }
    void f32(float v) {
        uint32_t u = 0;
        std::memcpy(&u, &v, 4);
        s32(static_cast<int32_t>(u));
    }
    void f64(double v) {
        uint64_t u = 0;
        std::memcpy(&u, &v, 8);
        s64(static_cast<int64_t>(u));
    }
    void varInt(int32_t v) {
        uint32_t uv = static_cast<uint32_t>(v);
        do {
            uint8_t b = static_cast<uint8_t>(uv & 0x7fu);
            uv >>= 7;
            if (uv != 0) b |= 0x80u;
            d.push_back(b);
        } while (uv != 0);
    }
    void str(const std::string& s) {
        varInt(static_cast<int32_t>(s.size()));
        d.insert(d.end(), s.begin(), s.end());
    }
    void bytes(const uint8_t* p, size_t n) {
        d.insert(d.end(), p, p + n);
    }
    void blockPos(int x, int y, int z) {
        uint64_t packed = ((static_cast<uint64_t>(x) & 0x3FFFFFFULL) << 38) |
                          ((static_cast<uint64_t>(z) & 0x3FFFFFFULL) << 12) |
                          (static_cast<uint64_t>(y) & 0xFFFULL);
        s64(static_cast<int64_t>(packed));
    }
};

struct BufReader {
    const uint8_t* p = nullptr;
    size_t len = 0;
    size_t off = 0;
    bool err = false;

    size_t rem() const { return (off <= len) ? (len - off) : 0; }
    uint8_t u8() {
        if (off >= len) { err = true; return 0; }
        return p[off++];
    }
    int8_t s8() { return static_cast<int8_t>(u8()); }
    bool bl() { return u8() != 0; }
    int16_t s16() {
        if (off + 2 > len) { err = true; return 0; }
        int16_t v = static_cast<int16_t>((static_cast<uint16_t>(p[off]) << 8) | p[off + 1]);
        off += 2;
        return v;
    }
    uint16_t u16() { return static_cast<uint16_t>(s16()); }
    int32_t s32() {
        if (off + 4 > len) { err = true; return 0; }
        uint32_t v = (static_cast<uint32_t>(p[off]) << 24) | (static_cast<uint32_t>(p[off + 1]) << 16) |
                     (static_cast<uint32_t>(p[off + 2]) << 8) | static_cast<uint32_t>(p[off + 3]);
        off += 4;
        return static_cast<int32_t>(v);
    }
    int64_t s64() {
        if (off + 8 > len) { err = true; return 0; }
        uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v = (v << 8) | p[off + i];
        off += 8;
        return static_cast<int64_t>(v);
    }
    float f32() {
        int32_t bits = s32();
        float f = 0.0f;
        std::memcpy(&f, &bits, 4);
        return f;
    }
    double f64() {
        int64_t bits = s64();
        double v = 0.0;
        std::memcpy(&v, &bits, 8);
        return v;
    }
    int32_t varInt() {
        int32_t val = 0;
        if (!JavaClient::decodeVarInt(p, len, off, val)) err = true;
        return val;
    }
    int64_t varLong() {
        uint64_t val = 0;
        int shift = 0;
        while (off < len) {
            uint8_t b = p[off++];
            val |= static_cast<uint64_t>(b & 0x7fu) << shift;
            if ((b & 0x80u) == 0) return static_cast<int64_t>(val);
            shift += 7;
            if (shift >= 70) { err = true; return 0; }
        }
        err = true;
        return 0;
    }
    std::string str(size_t maxAllowed = 32767) {
        int32_t l = varInt();
        if (err || l < 0 || static_cast<size_t>(l) > maxAllowed * 4 || off + static_cast<size_t>(l) > len) {
            err = true;
            return "";
        }
        std::string out(reinterpret_cast<const char*>(p + off), static_cast<size_t>(l));
        off += static_cast<size_t>(l);
        return out;
    }
    void skip(size_t n) {
        if (off + n > len) { err = true; off = len; return; }
        off += n;
    }
    glm::ivec3 blockPos() {
        uint64_t val = static_cast<uint64_t>(s64());
        int32_t x = static_cast<int32_t>(static_cast<int64_t>(val) >> 38);
        int32_t y = static_cast<int32_t>(static_cast<int64_t>(val << 52) >> 52);
        int32_t z = static_cast<int32_t>(static_cast<int64_t>(val << 26) >> 38);
        return {x, y, z};
    }
    void chunkPos(int& cx, int& cz) {
        uint64_t v = static_cast<uint64_t>(s64());
        cx = static_cast<int32_t>(v & 0xffffffffULL);
        cz = static_cast<int32_t>(v >> 32);
    }

    std::string readAnonNbtText(int depth = 0, int* outMinY = nullptr, int* outHeight = nullptr) {
        if (err || depth > 16 || off >= len) return "";
        uint8_t tag = u8();
        if (tag == 0) return "";
        return readNbtPayloadText(tag, depth + 1, outMinY, outHeight);
    }

    std::string readNbtPayloadText(uint8_t tag, int depth, int* outMinY = nullptr, int* outHeight = nullptr,
                                   const std::string& parentKey = "") {
        if (err || depth > 24) return "";
        std::string acc;
        switch (tag) {
            case 0: break;
            case 1: skip(1); break;
            case 2: skip(2); break;
            case 3: {
                int32_t v = s32();
                if (outMinY && parentKey == "min_y") *outMinY = v;
                if (outHeight && parentKey == "height") *outHeight = v;
                break;
            }
            case 4: skip(8); break;
            case 5: skip(4); break;
            case 6: skip(8); break;
            case 7: { int32_t n = s32(); if (n > 0) skip(static_cast<size_t>(n)); break; }
            case 8: {
                uint16_t l = u16();
                if (!err && off + l <= len) {
                    acc.assign(reinterpret_cast<const char*>(p + off), l);
                    off += l;
                } else err = true;
                break;
            }
            case 9: {
                uint8_t elemTag = u8();
                int32_t cnt = s32();
                if (cnt < 0 || cnt > 65536) { err = true; break; }
                for (int i = 0; i < cnt && !err; ++i) {
                    acc += readNbtPayloadText(elemTag, depth + 1);
                }
                break;
            }
            case 10: {
                while (!err && off < len) {
                    uint8_t childTag = u8();
                    if (childTag == 0) break;
                    uint16_t klen = u16();
                    std::string key;
                    if (!err && off + klen <= len) {
                        key.assign(reinterpret_cast<const char*>(p + off), klen);
                        off += klen;
                    } else { err = true; break; }
                    std::string sub = readNbtPayloadText(childTag, depth + 1, outMinY, outHeight, key);
                    if ((key == "text" || key == "translate" || key == "extra" || key.empty()) && !sub.empty()) {
                        acc += sub;
                    }
                }
                break;
            }
            case 11: { int32_t n = s32(); if (n > 0) skip(static_cast<size_t>(n) * 4); break; }
            case 12: { int32_t n = s32(); if (n > 0) skip(static_cast<size_t>(n) * 8); break; }
            default: err = true; break;
        }
        return acc;
    }
};

std::string stripColorCodes(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (static_cast<unsigned char>(s[i]) == 0xc2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0xa7) {
            i += 2; // skip §x formatting inside plain labels if needed
            continue;
        }
        out.push_back(s[i]);
    }
    return out;
}

std::string extractJsonChatText(const nlohmann::json& j) {
    if (j.is_string()) return j.get<std::string>();
    if (!j.is_object()) return "";
    std::string out = j.value("text", "");
    if (out.empty() && j.contains("translate") && j["translate"].is_string()) {
        out = j["translate"].get<std::string>();
    }
    if (j.contains("extra") && j["extra"].is_array()) {
        for (const auto& e : j["extra"]) out += extractJsonChatText(e);
    }
    return out;
}

void resolveSrvRecord(const std::string& host, uint16_t& port, std::string& outHost) {
    outHost = host;
#ifndef _WIN32
    if (port != 25565 || host == "localhost" || host == "127.0.0.1") return;
    struct in_addr ipv4{};
    if (inet_pton(AF_INET, host.c_str(), &ipv4) == 1) return;

    std::string query = "_minecraft._tcp." + host;
    uint8_t ans[2048]{};
    int ansLen = res_query(query.c_str(), ns_c_in, ns_t_srv, ans, sizeof(ans));
    if (ansLen <= 0) return;

    ns_msg handle{};
    if (ns_initparse(ans, ansLen, &handle) < 0) return;
    int count = ns_msg_count(handle, ns_s_an);
    for (int i = 0; i < count; ++i) {
        ns_rr rr{};
        if (ns_parserr(&handle, ns_s_an, i, &rr) == 0 && ns_rr_type(rr) == ns_t_srv && ns_rr_rdlen(rr) > 6) {
            const uint8_t* rdata = ns_rr_rdata(rr);
            uint16_t srvPort = static_cast<uint16_t>((rdata[4] << 8) | rdata[5]);
            char target[NS_MAXDNAME]{};
            int exLen = dn_expand(ans, ans + ansLen, rdata + 6, target, sizeof(target));
            if (exLen > 0 && target[0] != '\0') {
                outHost = target;
                if (srvPort > 0) port = srvPort;
                return;
            }
        }
    }
#else
    (void)port;
#endif
}

SocketHandle connectBlockingWithTimeout(const std::string& hostIn, uint16_t portIn, int timeoutMs, bool keepNonBlocking,
                                        std::string* usedHost = nullptr, uint16_t* usedPort = nullptr) {
    initNetPlatform();
    std::string host = hostIn;
    uint16_t port = portIn;
    resolveSrvRecord(hostIn, port, host);
    if (usedHost) *usedHost = host;
    if (usedPort) *usedPort = port;

    struct addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo* res = nullptr;
    std::string portStr = std::to_string(port);
    if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res) {
        return kInvalidSocket;
    }

    SocketHandle fd = kInvalidSocket;
    for (struct addrinfo* p = res; p; p = p->ai_next) {
        fd = ::socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd == kInvalidSocket) continue;
        int nodelay = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
#ifdef SO_NOSIGPIPE
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, reinterpret_cast<const char*>(&nodelay), sizeof(nodelay));
#endif
        netSetNonBlocking(fd);

        int rc = ::connect(fd, p->ai_addr, static_cast<int>(p->ai_addrlen));
        if (rc == 0) break;
        if (netInProgress()) {
            if (keepNonBlocking) break;
            SocketPollFd pfd{fd, POLLOUT, 0};
            int pr = netPoll(&pfd, 1, timeoutMs);
            if (pr > 0) {
                int soErr = 0;
                socklen_t sl = sizeof(soErr);
                getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &sl);
                if (soErr == 0) break;
            }
        }
        netCloseSocket(fd);
    }
    freeaddrinfo(res);
    return fd;
}

bool sendAllTimeout(SocketHandle fd, const uint8_t* data, size_t len, int timeoutMs) {
    size_t sent = 0;
    while (sent < len) {
        auto w = ::send(fd, reinterpret_cast<const char*>(data + sent), static_cast<int>(len - sent), 0);
        if (w > 0) {
            sent += static_cast<size_t>(w);
            continue;
        }
        if (w < 0 && netWouldBlock()) {
            SocketPollFd pfd{fd, POLLOUT, 0};
            if (netPoll(&pfd, 1, timeoutMs) <= 0) return false;
            continue;
        }
        return false;
    }
    return true;
}

bool recvExactTimeout(SocketHandle fd, std::vector<uint8_t>& buf, size_t want, int timeoutMs) {
    auto start = std::chrono::steady_clock::now();
    while (buf.size() < want) {
        uint8_t tmp[4096];
        auto n = ::recv(fd, reinterpret_cast<char*>(tmp), static_cast<int>(sizeof(tmp)), 0);
        if (n > 0) {
            buf.insert(buf.end(), tmp, tmp + n);
            continue;
        }
        if (n == 0) return false;
        if (netWouldBlock()) {
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - start).count();
            int rem = timeoutMs - static_cast<int>(elapsed);
            if (rem <= 0) return false;
            SocketPollFd pfd{fd, POLLIN, 0};
            if (netPoll(&pfd, 1, rem) <= 0) return false;
            continue;
        }
        return false;
    }
    return true;
}

bool decompressZlib(const uint8_t* src, size_t srcLen, size_t expectedLen, std::vector<uint8_t>& out) {
    if (expectedLen == 0 || expectedLen > 16 * 1024 * 1024) return false;
    out.resize(expectedLen);
    uLongf destLen = static_cast<uLongf>(expectedLen);
    int rc = uncompress(out.data(), &destLen, src, static_cast<uLong>(srcLen));
    if (rc != Z_OK) return false;
    out.resize(destLen);
    return true;
}

std::vector<uint8_t> compressZlib(const uint8_t* src, size_t srcLen) {
    uLongf bound = compressBound(static_cast<uLong>(srcLen));
    std::vector<uint8_t> dst(bound);
    if (compress2(dst.data(), &bound, src, static_cast<uLong>(srcLen), 6) != Z_OK) return {};
    dst.resize(bound);
    return dst;
}

// Parse Mojang 1.20.5+ DataComponentPatch slot safely
RemoteMenuSlot parseSlotItem(BufReader& br, const JavaClient* client, ProtoFamily fam) {
    RemoteMenuSlot out;
    int32_t count = br.varInt();
    if (br.err || count <= 0) return out;
    out.count = count;
    int32_t itemId = br.varInt();
    out.itemId = client->mapGlobalItem(fam, itemId);

    int32_t added = br.varInt();
    int32_t removed = br.varInt();
    if (br.err || added < 0 || added > 128 || removed < 0 || removed > 128) {
        br.err = true;
        return out;
    }

    for (int i = 0; i < added && !br.err; ++i) {
        int32_t ctype = br.varInt();
        switch (ctype) {
            case 0: // custom_data
                br.readAnonNbtText();
                break;
            case 1: case 2: case 3: case 9: case 17: case 36: case 38: case 51: // varint
                br.varInt();
                break;
            case 4: case 19: // bool (unbreakable / glint)
                br.bl();
                break;
            case 5: case 6: { // custom_name / item_name
                std::string nm = stripColorCodes(br.readAnonNbtText());
                if (!nm.empty() && out.customName.empty()) out.customName = nm;
                break;
            }
            case 7: case 31: case 65: // string
                br.str();
                break;
            case 8: { // lore
                int32_t lcnt = br.varInt();
                for (int k = 0; k < lcnt && !br.err; ++k) br.readAnonNbtText();
                break;
            }
            case 10: case 33: { // enchantments / stored_enchantments
                int32_t ecnt = br.varInt();
                for (int k = 0; k < ecnt && !br.err; ++k) { br.varInt(); br.varInt(); }
                br.bl();
                break;
            }
            case 14: { // custom_model_data (1.21.4 arrays vs 1.21.1 varint)
                if (fam == ProtoFamily::V1_21_1) {
                    br.varInt();
                } else {
                    int32_t nf = br.varInt(); for (int k = 0; k < nf && !br.err; ++k) br.f32();
                    int32_t nb = br.varInt(); for (int k = 0; k < nb && !br.err; ++k) br.bl();
                    int32_t ns = br.varInt(); for (int k = 0; k < ns && !br.err; ++k) br.str();
                    int32_t nc = br.varInt(); for (int k = 0; k < nc && !br.err; ++k) br.s32();
                }
                break;
            }
            case 15: case 16: case 18: case 20: case 30: // zero-payload flags
                break;
            case 34: // dyed_color
                br.s32(); br.bl();
                break;
            case 35: // map_color
                br.s32();
                break;
            case 57: { // profile
                if (br.bl()) br.str(64);
                if (br.bl()) br.skip(16);
                int32_t pc = br.varInt();
                for (int k = 0; k < pc && !br.err; ++k) {
                    br.str(256); br.str(32767);
                    if (br.bl()) br.str(32767);
                }
                break;
            }
            case 60: // base_color
                br.varInt();
                break;
            case 63: { // block_state
                int32_t pc = br.varInt();
                for (int k = 0; k < pc && !br.err; ++k) { br.str(); br.str(); }
                break;
            }
            default:
                // Exotic component with variable layout; stop reading further components in this packet cleanly
                br.err = true;
                break;
        }
    }
    for (int i = 0; i < removed && !br.err; ++i) {
        br.varInt();
    }
    return out;
}

} // namespace

std::vector<uint8_t> JavaClient::encodeVarInt(int32_t v) {
    BufWriter w;
    w.varInt(v);
    return w.d;
}

bool JavaClient::decodeVarInt(const uint8_t* data, size_t len, size_t& offset, int32_t& out) {
    uint32_t val = 0;
    int shift = 0;
    while (offset < len) {
        uint8_t b = data[offset++];
        val |= static_cast<uint32_t>(b & 0x7fu) << shift;
        if ((b & 0x80u) == 0) {
            out = static_cast<int32_t>(val);
            return true;
        }
        shift += 7;
        if (shift >= 35) return false;
    }
    return false;
}

void JavaClient::computeOfflineUUID(const std::string& username, uint8_t out16[16]) {
    std::string src = "OfflinePlayer:" + username;
    Md5Ctx ctx;
    ctx.update(reinterpret_cast<const uint8_t*>(src.data()), src.size());
    ctx.finish(out16);
    out16[6] = (out16[6] & 0x0fu) | 0x30u; // version 3
    out16[8] = (out16[8] & 0x3fu) | 0x80u; // IETF variant
}

bool JavaClient::parseHostPort(const std::string& addr, std::string& outHost, uint16_t& outPort) {
    std::string s = addr;
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    if (s.empty()) return false;

    outPort = 25565;
    auto colon = s.rfind(':');
    if (colon != std::string::npos) {
        std::string hostPart = s.substr(0, colon);
        std::string portPart = s.substr(colon + 1);
        if (!portPart.empty()) {
            try {
                int p = std::stoi(portPart);
                if (p > 0 && p <= 65535) outPort = static_cast<uint16_t>(p);
            } catch (...) {
                return false;
            }
        }
        outHost = hostPart;
    } else {
        outHost = s;
    }
    return !outHost.empty();
}

void JavaClient::loadBlockTable(const std::filesystem::path& path, std::vector<StateMapping>& out, bool wrappedProtocolJson) {
    out.clear();
    if (!std::filesystem::is_regular_file(path) || !blocks_) return;
    try {
        std::ifstream in(path);
        nlohmann::json j;
        in >> j;

        const nlohmann::json* arr = nullptr;
        if (wrappedProtocolJson) {
            if (j.contains("block_ranges") && j["block_ranges"].is_array()) arr = &j["block_ranges"];
            if (j.contains("entity_types") && j["entity_types"].is_object()) {
                int maxId = 0;
                for (auto it = j["entity_types"].begin(); it != j["entity_types"].end(); ++it) {
                    maxId = std::max(maxId, std::stoi(it.key()));
                }
                entityTypes26_4_.assign(static_cast<size_t>(maxId + 1), "pig");
                for (auto it = j["entity_types"].begin(); it != j["entity_types"].end(); ++it) {
                    int eid = std::stoi(it.key());
                    if (eid >= 0 && eid < static_cast<int>(entityTypes26_4_.size())) {
                        entityTypes26_4_[eid] = it.value().get<std::string>();
                    }
                }
            }
        } else if (j.is_array()) {
            arr = &j;
        }
        if (!arr || arr->empty()) return;

        int maxState = 0;
        for (const auto& entry : *arr) {
            if (entry.is_array() && entry.size() >= 4) {
                maxState = std::max(maxState, entry[1].get<int>());
            }
        }
        out.assign(static_cast<size_t>(maxState + 1), StateMapping{Blocks::Air, 0});

        for (const auto& entry : *arr) {
            if (!entry.is_array() || entry.size() < 4) continue;
            int lo = entry[0].get<int>();
            int hi = entry[1].get<int>();
            int defId = entry[2].get<int>();
            std::string bname = entry[3].get<std::string>();
            BlockID localId = blocks_->findBlockByName(bname);
            if (localId == Blocks::Air && bname != "air" && bname != "cave_air" && bname != "void_air") {
                localId = Blocks::Stone;
            }
            for (int sid = lo; sid <= hi && sid < static_cast<int>(out.size()); ++sid) {
                uint8_t meta = 0;
                if (localId == Blocks::Water || localId == Blocks::Lava) {
                    int lvl = sid - lo;
                    meta = static_cast<uint8_t>(std::clamp(lvl, 0, 15));
                } else if (sid != defId) {
                    const auto& bd = blocks_->get(localId);
                    if (bd.placement == PlacementType::Slab) {
                        int d = sid - lo;
                        meta = static_cast<uint8_t>((d / 2) % 3);
                    }
                }
                out[static_cast<size_t>(sid)] = {localId, meta};
            }
        }
    } catch (...) {
    }
}

void JavaClient::loadItemTable(const std::filesystem::path& path, std::vector<std::string>& out) {
    out.clear();
    if (!std::filesystem::is_regular_file(path)) return;
    try {
        std::ifstream in(path);
        nlohmann::json j;
        in >> j;
        if (j.is_array()) {
            for (const auto& el : j) {
                if (el.is_string()) out.push_back(el.get<std::string>());
            }
        }
    } catch (...) {
    }
}

void JavaClient::init(const std::filesystem::path& mcDataDir, const BlockRegistry& blocks) {
    std::signal(SIGPIPE, SIG_IGN);
    blocks_ = &blocks;
    loadBlockTable(mcDataDir / "protocol_26_4.json", stateMap26_4_, true);
    loadBlockTable(mcDataDir / "blocks_769.json", stateMap769_, false);
    loadBlockTable(mcDataDir / "blocks_767.json", stateMap767_, false);
    loadItemTable(mcDataDir / "items_26_4.json", items26_4_);
    loadItemTable(mcDataDir / "items_769.json", items769_);
    loadItemTable(mcDataDir / "items_767.json", items767_);
    Logger::info("JavaClient initialized: states26_4=" + std::to_string(stateMap26_4_.size()) +
                 ", states769=" + std::to_string(stateMap769_.size()) +
                 ", states767=" + std::to_string(stateMap767_.size()));
}

void JavaClient::shutdown() {
    disconnect();
}

std::pair<BlockID, uint8_t> JavaClient::mapGlobalState(ProtoFamily fam, int globalId) const {
    const auto& vec = (fam == ProtoFamily::V1_21_1) ? stateMap767_
                    : (fam == ProtoFamily::V1_21_4 ? stateMap769_ : stateMap26_4_);
    if (globalId < 0 || globalId >= static_cast<int>(vec.size())) return {Blocks::Air, 0};
    return {vec[globalId].block, vec[globalId].meta};
}

int JavaClient::mapLocalBlockToGlobal(ProtoFamily fam, BlockID bid) const {
    const auto& vec = (fam == ProtoFamily::V1_21_1) ? stateMap767_
                    : (fam == ProtoFamily::V1_21_4 ? stateMap769_ : stateMap26_4_);
    for (int i = 0; i < static_cast<int>(vec.size()); ++i) {
        if (vec[i].block == bid && vec[i].meta == 0) return i;
    }
    return 0;
}

std::string JavaClient::mapGlobalItem(ProtoFamily fam, int itemId) const {
    const auto& vec = (fam == ProtoFamily::V1_21_1) ? items767_
                    : (fam == ProtoFamily::V1_21_4 ? items769_ : items26_4_);
    if (itemId >= 0 && itemId < static_cast<int>(vec.size())) return vec[itemId];
    return "stone";
}

void JavaClient::selectProtocolFamily(int protoVer) {
    protocolVersion_ = protoVer;
    if (protoVer <= 768) {
        family_ = ProtoFamily::V1_21_1;
        ids_ = {
            0x1d, 0x26, 0x35, 0x2b, 0x47, 0x40, 0x27, 0x0d, 0x0c, 0x21, 0x09, 0x49,
            0x6c, 0x39, 0x1e, 0x5d, 0x64, 0x69, 0x01, 0x2e, 0x2f, 0x30, 0x48, 0x70, -1, 0x42,
            0x22, 0x38, 0x5a, 0x46, 0x53, 0x33, 0x13, 0x15, 0x12,
            0x00, 0x06, 0x04, 0x08, 0x0c, 0x18, 0x1b, 0x24, 0x27, 0x38, 0x39, 0x2f, 0x0e, 0x0f, 0x2b, 0x09
        };
    } else if (protoVer <= 770) {
        family_ = ProtoFamily::V1_21_4;
        ids_ = {
            0x1d, 0x27, 0x37, 0x2c, 0x4c, 0x42, 0x28, 0x0d, 0x0c, 0x22, 0x09, 0x4e,
            0x73, 0x3b, 0x1e, 0x62, 0x6b, 0x70, 0x01, 0x2f, 0x30, 0x32, 0x4d, 0x77, 0x20, 0x47,
            0x23, 0x3a, 0x5f, 0x4b, 0x63, 0x35, 0x13, 0x15, 0x12,
            0x00, 0x07, 0x05, 0x09, 0x0e, 0x1a, 0x1d, 0x27, 0x2b, 0x3c, 0x3d, 0x33, 0x10, 0x11, 0x2f, 0x0a
        };
    } else {
        family_ = ProtoFamily::V26_4;
        ids_ = {
            32, 45, 62, 50, 84, 73, 46, 12, 11, 38, 8, 86,
            124, 66, 33, 106, 115, 120, 1, 54, 55, 57, 85, 128, -1, 78,
            39, 65, 103, 82, 107, 60, 18, 20, 17,
            0, 9, 7, 11, 16, 28, 31, 41, 45, 66, 67, 54, 18, 19, 50, 12
        };
    }
}

void JavaClient::pingServer(ServerEntry& entry, int timeoutMs) {
    entry.pinged = true;
    entry.online = false;
    entry.latencyMs = -1;

    std::string host;
    uint16_t port = 25565;
    if (!parseHostPort(entry.address, host, port)) {
        entry.motd = "Direccion invalida";
        return;
    }

    std::string usedHost;
    uint16_t usedPort = port;
    SocketHandle fd = connectBlockingWithTimeout(host, port, timeoutMs, false, &usedHost, &usedPort);
    if (fd == kInvalidSocket) {
        entry.motd = "Sin conexion";
        return;
    }

    // Handshake nextState = 1 (Status)
    BufWriter hs;
    hs.varInt(0);
    hs.varInt(entry.preferredProtocol > 0 ? entry.preferredProtocol : 769);
    hs.str(usedHost);
    hs.u16(usedPort);
    hs.varInt(1);
    BufWriter hsFrame;
    hsFrame.varInt(static_cast<int32_t>(hs.d.size()));
    hsFrame.bytes(hs.d.data(), hs.d.size());

    // Status Request (0x00)
    hsFrame.u8(1);
    hsFrame.u8(0);

    if (!sendAllTimeout(fd, hsFrame.d.data(), hsFrame.d.size(), timeoutMs)) {
        netCloseSocket(fd);
        entry.motd = "Error al enviar handshake";
        return;
    }

    std::vector<uint8_t> rx;
    auto readFrame = [&](std::vector<uint8_t>& outBody) -> bool {
        while (true) {
            size_t off = 0;
            int32_t flen = 0;
            if (decodeVarInt(rx.data(), rx.size(), off, flen) && flen >= 0 &&
                rx.size() >= off + static_cast<size_t>(flen)) {
                outBody.assign(rx.begin() + off, rx.begin() + off + flen);
                rx.erase(rx.begin(), rx.begin() + off + flen);
                return true;
            }
            if (!recvExactTimeout(fd, rx, rx.size() + 1, timeoutMs)) return false;
        }
    };

    std::vector<uint8_t> body;
    if (!readFrame(body)) {
        netCloseSocket(fd);
        entry.motd = "Tiempo agotado (SLPing)";
        return;
    }

    BufReader br{body.data(), body.size(), 0, false};
    int32_t pid = br.varInt();
    if (pid == 0 && !br.err) {
        std::string jsonStr = br.str(262144);
        try {
            auto j = nlohmann::json::parse(jsonStr);
            if (j.contains("version") && j["version"].is_object()) {
                entry.versionName = j["version"].value("name", "");
                entry.protocolVersion = j["version"].value("protocol", 0);
            }
            if (j.contains("players") && j["players"].is_object()) {
                entry.playersOnline = j["players"].value("online", 0);
                entry.playersMax = j["players"].value("max", 0);
            }
            if (j.contains("description")) {
                entry.motd = extractJsonChatText(j["description"]);
            }
            entry.online = true;
        } catch (...) {
            entry.motd = "Respuesta JSON invalida";
        }
    }

    auto t0 = std::chrono::steady_clock::now();
    BufWriter pingW;
    pingW.varInt(9);
    pingW.u8(1);
    pingW.s64(123456789LL);
    if (sendAllTimeout(fd, pingW.d.data(), pingW.d.size(), timeoutMs) && readFrame(body)) {
        auto t1 = std::chrono::steady_clock::now();
        entry.latencyMs = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count());
    } else if (entry.online) {
        entry.latencyMs = 1;
    }

    netCloseSocket(fd);
}

bool JavaClient::connect(const std::string& address, const std::string& username, int explicitProtocol) {
    disconnect();

    if (!parseHostPort(address, host_, port_)) {
        lastError_ = "Direccion invalida: " + address;
        return false;
    }
    username_ = username.empty() ? "JugadorXtra" : username.substr(0, 16);

    int chosenProto = explicitProtocol;
    if (chosenProto <= 0) {
        ServerEntry probe;
        probe.address = address;
        pingServer(probe, 1000);
        chosenProto = (probe.online && probe.protocolVersion > 0) ? probe.protocolVersion : 769;
    }
    selectProtocolFamily(chosenProto);

    std::string usedHost;
    uint16_t usedPort = port_;
    sockFd_ = connectBlockingWithTimeout(host_, port_, 3500, true, &usedHost, &usedPort);
    if (sockFd_ == kInvalidSocket) {
        lastError_ = "No se pudo conectar a " + address;
        return false;
    }
    host_ = usedHost;
    port_ = usedPort;

    state_ = State::Connecting;
    connectElapsed_ = 0.0f;
    compressionThreshold_ = -1;
    rxBuf_.clear();
    txBuf_.clear();
    pendingChat.clear();
    pendingChunks.clear();
    pendingUnloads.clear();
    pendingBlockUpdates.clear();
    pendingPlayerInvSlots.clear();
    playerContainerCache_.assign(46, RemoteMenuSlot{});
    dimTypes_.clear();
    entities_.clear();
    hasPendingTeleport = false;
    hasPendingDimension = false;
    hasPendingGameMode = false;
    hasPendingAbilities = false;
    hasPendingVelocity = false;
    hasPendingHealth = false;
    hasPendingTime = false;
    hasPendingHeldSlot = false;
    hasPendingPlayerInvSync = false;
    hasPendingMenuOpen = false;
    hasPendingMenuClose = false;
    remoteMenu = RemoteContainerState{};
    chunkMinY_ = -64;
    chunkHeight_ = 384;
    statusText_ = "Conectando TCP a " + host_ + ":" + std::to_string(port_) + "...";
    lastError_.clear();
    return true;
}

void JavaClient::disconnect(const std::string& reason) {
    netCloseSocket(sockFd_);
    state_ = State::Disconnected;
    compressionThreshold_ = -1;
    rxBuf_.clear();
    txBuf_.clear();
    entities_.clear();
    if (!reason.empty()) lastError_ = reason;
    statusText_ = reason;
}

void JavaClient::sendRawFrame(const std::vector<uint8_t>& body) {
    if (sockFd_ == kInvalidSocket) return;
    std::vector<uint8_t> framed;
    if (compressionThreshold_ >= 0) {
        if (static_cast<int>(body.size()) >= compressionThreshold_) {
            auto comp = compressZlib(body.data(), body.size());
            auto uncVar = encodeVarInt(static_cast<int32_t>(body.size()));
            framed.insert(framed.end(), uncVar.begin(), uncVar.end());
            framed.insert(framed.end(), comp.begin(), comp.end());
        } else {
            framed.push_back(0);
            framed.insert(framed.end(), body.begin(), body.end());
        }
    } else {
        framed = body;
    }
    auto lenVar = encodeVarInt(static_cast<int32_t>(framed.size()));
    txBuf_.insert(txBuf_.end(), lenVar.begin(), lenVar.end());
    txBuf_.insert(txBuf_.end(), framed.begin(), framed.end());
}

void JavaClient::sendPacket(int packetId, const std::vector<uint8_t>& payload) {
    auto pidVar = encodeVarInt(packetId);
    std::vector<uint8_t> body;
    body.reserve(pidVar.size() + payload.size());
    body.insert(body.end(), pidVar.begin(), pidVar.end());
    body.insert(body.end(), payload.begin(), payload.end());
    sendRawFrame(body);
}

void JavaClient::flushTx() {
    while (sockFd_ != kInvalidSocket && !txBuf_.empty()) {
        auto w = ::send(sockFd_, reinterpret_cast<const char*>(txBuf_.data()), static_cast<int>(txBuf_.size()), 0);
        if (w > 0) {
            txBuf_.erase(txBuf_.begin(), txBuf_.begin() + w);
        } else {
            break;
        }
    }
}

void JavaClient::tick(float dt, World& world, Player& player) {
    (void)world;
    if (sockFd_ == kInvalidSocket || state_ == State::Disconnected) return;

    if (state_ == State::Connecting) {
        connectElapsed_ += dt;
        SocketPollFd pfd{sockFd_, POLLOUT, 0};
        int pr = netPoll(&pfd, 1, 0);
        if (pr > 0) {
            int soErr = 0;
            socklen_t sl = sizeof(soErr);
            getsockopt(sockFd_, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &sl);
            if (soErr != 0) {
                disconnect("Error de socket (" + netErrorString(soErr) + ")");
                return;
            }
            BufWriter hs;
            hs.varInt(protocolVersion_);
            hs.str(host_);
            hs.u16(port_);
            hs.varInt(2);
            sendPacket(0x00, hs.d);

            uint8_t uuid[16];
            computeOfflineUUID(username_, uuid);
            BufWriter ls;
            ls.str(username_);
            ls.bytes(uuid, 16);
            sendPacket(0x00, ls.d);

            state_ = State::Login;
            statusText_ = "Autenticando como " + username_ + "...";
            flushTx();
        } else if (connectElapsed_ > 6.0f) {
            disconnect("Tiempo de espera agotado al conectar");
            return;
        }
        return;
    }

    uint8_t chunk[32768];
    while (sockFd_ != kInvalidSocket) {
        auto n = ::recv(sockFd_, reinterpret_cast<char*>(chunk), static_cast<int>(sizeof(chunk)), 0);
        if (n > 0) {
            rxBuf_.insert(rxBuf_.end(), chunk, chunk + n);
        } else if (n == 0) {
            disconnect("El servidor cerro la conexion");
            return;
        } else {
            if (!netWouldBlock()) {
                disconnect("Conexion perdida");
                return;
            }
            break;
        }
    }

    processRxPackets();

    if (state_ == State::Play) {
        moveSendAccum_ += dt;
        if (moveSendAccum_ >= 0.05f) {
            moveSendAccum_ = 0.0f;
            sendMovePosRot(player.pos.x, player.pos.y, player.pos.z, player.yaw, player.pitch, player.onGround);
        }
    }

    flushTx();
}

void JavaClient::processRxPackets() {
    std::vector<uint8_t> decomp;
    while (sockFd_ >= 0) {
        size_t off = 0;
        int32_t pktLen = 0;
        if (!decodeVarInt(rxBuf_.data(), rxBuf_.size(), off, pktLen)) break;
        if (pktLen < 0 || off + static_cast<size_t>(pktLen) > rxBuf_.size()) break;

        const uint8_t* bodyPtr = rxBuf_.data() + off;
        size_t bodyLen = static_cast<size_t>(pktLen);

        if (compressionThreshold_ >= 0) {
            size_t subOff = 0;
            int32_t uncompLen = 0;
            if (!decodeVarInt(bodyPtr, bodyLen, subOff, uncompLen)) {
                disconnect("Error de framing VarInt en compresion");
                return;
            }
            if (uncompLen > 0) {
                if (!decompressZlib(bodyPtr + subOff, bodyLen - subOff, static_cast<size_t>(uncompLen), decomp)) {
                    disconnect("Error zlib al descomprimir paquete");
                    return;
                }
                bodyPtr = decomp.data();
                bodyLen = decomp.size();
            } else {
                bodyPtr += subOff;
                bodyLen -= subOff;
            }
        }

        size_t pidOff = 0;
        int32_t pid = 0;
        if (decodeVarInt(bodyPtr, bodyLen, pidOff, pid)) {
            const uint8_t* pay = bodyPtr + pidOff;
            size_t payLen = bodyLen - pidOff;
            if (state_ == State::Login) handleLoginPacket(pid, pay, payLen);
            else if (state_ == State::Configuration) handleConfigPacket(pid, pay, payLen);
            else if (state_ == State::Play) handlePlayPacket(pid, pay, payLen);
        }

        rxBuf_.erase(rxBuf_.begin(), rxBuf_.begin() + off + static_cast<size_t>(pktLen));
    }
}

void JavaClient::handleLoginPacket(int pid, const uint8_t* data, size_t len) {
    BufReader br{data, len, 0, false};
    if (pid == 0x00) {
        std::string jsonStr = br.str(65536);
        std::string reason = jsonStr;
        try { reason = extractJsonChatText(nlohmann::json::parse(jsonStr)); } catch (...) {}
        disconnect("Desconectado: " + reason);
    } else if (pid == 0x01) {
        disconnect("El servidor tiene online-mode=true (requiere cuenta Mojang). Usa online-mode=false o servidor no-premium/LAN.");
    } else if (pid == 0x03) {
        compressionThreshold_ = br.varInt();
    } else if (pid == 0x04) {
        // Login CustomQuery (mods/Fabric/Forge/Velocity forwarding): reply understood=false so server proceeds cleanly
        int32_t queryId = br.varInt();
        if (!br.err) {
            BufWriter resp;
            resp.varInt(queryId);
            resp.bl(false);
            sendPacket(0x02, resp.d);
        }
    } else if (pid == 0x02) {
        sendPacket(0x03, {});
        state_ = State::Configuration;
        statusText_ = "Configurando mundo con servidor...";

        BufWriter ci;
        ci.str("es_es");
        ci.u8(8); // view distance
        ci.varInt(0); // chat mode: enabled
        ci.bl(true);
        ci.u8(0x7f);
        ci.varInt(1); // main hand: right
        ci.bl(false);
        ci.bl(true);
        ci.varInt(0);
        sendPacket(0x00, ci.d);

        // Send Client Brand CustomPayload (0x02) so custom/modded servers know client brand cleanly
        BufWriter brd;
        brd.str("minecraft:brand");
        brd.str(clientBrand);
        sendPacket(0x02, brd.d);
    }
}

void JavaClient::handleConfigPacket(int pid, const uint8_t* data, size_t len) {
    BufReader br{data, len, 0, false};
    int knownPacksPid = (family_ == ProtoFamily::V26_4) ? 0x0F : 0x0E;

    if (pid == 0x02) {
        std::string reason = br.readAnonNbtText();
        disconnect("Desconectado (Config): " + (reason.empty() ? "sin razon" : reason));
    } else if (pid == 0x04) {
        int64_t ka = br.s64();
        BufWriter w; w.s64(ka);
        sendPacket(0x04, w.d);
    } else if (pid == 0x05) {
        int32_t pingId = br.s32();
        BufWriter w; w.s32(pingId);
        sendPacket(0x05, w.d);
    } else if (pid == 0x07) {
        // RegistryData: extract dimension_type min_y & height!
        std::string regKey = br.str(256);
        if (!br.err && regKey.find("dimension_type") != std::string::npos) {
            int32_t cnt = br.varInt();
            if (!br.err && cnt >= 0 && cnt <= 256) {
                dimTypes_.clear();
                for (int i = 0; i < cnt && !br.err; ++i) {
                    DimTypeBounds dtb;
                    dtb.name = br.str(256);
                    if (dtb.name.find("nether") != std::string::npos || dtb.name.find("end") != std::string::npos) {
                        dtb.minY = 0; dtb.height = 256;
                    }
                    bool hasData = br.bl();
                    if (hasData) {
                        int minY = dtb.minY, h = dtb.height;
                        br.readAnonNbtText(0, &minY, &h);
                        dtb.minY = minY;
                        dtb.height = h;
                    }
                    dimTypes_.push_back(std::move(dtb));
                }
            }
        }
    } else if (pid == 0x09) {
        // ResourcePackPush -> accept & report successfully loaded cleanly!
        if (len >= 16) {
            BufWriter rp;
            rp.bytes(data, 16); // UUID
            rp.varInt(3); // ACCEPTED / SUCCESSFULLY_LOADED
            sendPacket(0x06, rp.d);
        }
    } else if (pid == knownPacksPid) {
        int32_t count = br.varInt();
        BufWriter out;
        if (!br.err && count >= 0 && count <= 64) {
            out.varInt(count);
            for (int i = 0; i < count && !br.err; ++i) {
                std::string ns = br.str(256);
                std::string id = br.str(256);
                std::string ver = br.str(256);
                out.str(ns); out.str(id); out.str(ver);
            }
            sendPacket(0x07, out.d);
        } else {
            out.varInt(0);
            sendPacket(0x07, out.d);
        }
    } else if (pid == 0x03) {
        sendPacket(0x03, {});
        state_ = State::Play;
        statusText_ = "En juego (Play)";
    }
}

void JavaClient::handlePlayPacket(int pid, const uint8_t* data, size_t len) {
    BufReader br{data, len, 0, false};

    if (pid == ids_.scDisconnect) {
        std::string reason = br.readAnonNbtText();
        disconnect("Desconectado: " + (reason.empty() ? "servidor" : reason));
    } else if (pid == ids_.scKeepAlive) {
        int64_t ka = br.s64();
        BufWriter w; w.s64(ka);
        sendPacket(ids_.csKeepAlive, w.d);
    } else if (pid == ids_.scPing) {
        int32_t p = br.s32();
        BufWriter w; w.s32(p);
        sendPacket(ids_.csPong, w.d);
    } else if (pid == ids_.scStartConfig) {
        sendPacket(ids_.csConfigAck, {});
        state_ = State::Configuration;
    } else if (pid == ids_.scResourcePackPush) {
        if (len >= 16) {
            BufWriter rp;
            rp.bytes(data, 16);
            rp.varInt(3);
            sendPacket(ids_.csResourcePack, rp.d);
        }
    } else if (pid == ids_.scChunkBatchFin) {
        BufWriter w; w.f32(64.0f);
        sendPacket(ids_.csChunkBatchRec, w.d);
    } else if (pid == ids_.scLogin || pid == ids_.scRespawn) {
        bool isRespawn = (pid == ids_.scRespawn);
        if (!isRespawn) {
            playerEntityId_ = br.s32();
            br.bl(); // hardcore
            int32_t dimCnt = br.varInt();
            for (int i = 0; i < dimCnt && !br.err; ++i) br.str(256);
            br.varInt(); // maxPlayers
            br.varInt(); // viewDist
            br.varInt(); // simDist
            br.bl(); // reducedDebug
            br.bl(); // respawnScreen
            br.bl(); // limitedCrafting
        }
        int32_t dimType = br.varInt();
        std::string dimName = br.str(256);
        br.s64(); // hashedSeed
        uint8_t gm = br.u8(); // gamemode: 0=Survival, 1=Creative, 2=Adventure, 3=Spectator
        DimensionID targetDim = DimensionID::Overworld;
        if (dimName.find("nether") != std::string::npos) targetDim = DimensionID::Nether;
        else if (dimName.find("end") != std::string::npos) targetDim = DimensionID::End;

        if (dimType >= 0 && dimType < static_cast<int32_t>(dimTypes_.size())) {
            chunkMinY_ = dimTypes_[dimType].minY;
            chunkHeight_ = dimTypes_[dimType].height;
        } else {
            chunkMinY_ = (targetDim == DimensionID::Overworld) ? -64 : 0;
            chunkHeight_ = (targetDim == DimensionID::Overworld) ? 384 : 256;
        }

        if (isRespawn) entities_.clear();
        hasPendingDimension = true;
        pendingDimension = targetDim;
        hasPendingGameMode = true;
        pendingGameMode = static_cast<int>(gm);
        if (!isRespawn) {
            pendingChat.push_back("§aConectado al servidor Java (" + dimName + ")");
        }
    } else if (pid == ids_.scGameEvent) {
        uint8_t ev = br.u8();
        float val = br.f32();
        if (!br.err && ev == 3) {
            hasPendingGameMode = true;
            pendingGameMode = static_cast<int>(std::round(val));
        }
    } else if (pid == ids_.scAbilities) {
        uint8_t flags = br.u8();
        if (!br.err) {
            hasPendingAbilities = true;
            pendingFlying = (flags & 0x02u) != 0;
            pendingAllowFly = (flags & 0x04u) != 0;
        }
    } else if (pid == ids_.scEntityMotion) {
        int32_t eid = br.varInt();
        if (!br.err && eid == playerEntityId_ && family_ != ProtoFamily::V26_4) {
            int16_t vx = br.s16(), vy = br.s16(), vz = br.s16();
            if (!br.err) {
                hasPendingVelocity = true;
                pendingVelocity = {vx / 400.0f, vy / 400.0f, vz / 400.0f};
            }
        }
    } else if (pid == ids_.scPlayerPos) {
        int32_t tpId = 0;
        double px = 0, py = 0, pz = 0;
        float yaw = 0, pitch = 0;
        if (family_ == ProtoFamily::V1_21_1) {
            px = br.f64(); py = br.f64(); pz = br.f64();
            yaw = br.f32(); pitch = br.f32();
            br.u8();
            tpId = br.varInt();
        } else {
            tpId = br.varInt();
            px = br.f64(); py = br.f64(); pz = br.f64();
            br.f64(); br.f64(); br.f64();
            yaw = br.f32(); pitch = br.f32();
            br.s32();
        }
        if (!br.err) {
            hasPendingTeleport = true;
            pendingTeleportPos = {static_cast<float>(px), static_cast<float>(py), static_cast<float>(pz)};
            pendingTeleportYaw = yaw + 90.0f;
            pendingTeleportPitch = -pitch;
            BufWriter ack; ack.varInt(tpId);
            sendPacket(ids_.csAcceptTeleport, ack.d);
            sendMovePosRot(px, py, pz, pendingTeleportYaw, pendingTeleportPitch, false);
        }
    } else if (pid == ids_.scChunkData) {
        decodeChunkWithLight(data, len);
    } else if (pid == ids_.scForgetChunk) {
        int cx = 0, cz = 0;
        br.chunkPos(cx, cz);
        if (!br.err) pendingUnloads.push_back({cx, cz});
    } else if (pid == ids_.scBlockUpdate) {
        glm::ivec3 pos = br.blockPos();
        int32_t sid = br.varInt();
        if (!br.err && pos.y >= 0 && pos.y < CHUNK_H) {
            auto [bid, meta] = mapGlobalState(family_, sid);
            pendingBlockUpdates.push_back({pos, bid, meta});
        }
    } else if (pid == ids_.scSectionBlocks) {
        uint64_t secLong = static_cast<uint64_t>(br.s64());
        int32_t secX = static_cast<int32_t>(static_cast<int64_t>(secLong) >> 42);
        int32_t secZ = static_cast<int32_t>(static_cast<int64_t>(secLong << 22) >> 42);
        int32_t secY = static_cast<int32_t>(static_cast<int64_t>(secLong << 44) >> 44);
        int32_t cnt = br.varInt();
        for (int i = 0; i < cnt && !br.err; ++i) {
            uint64_t v = static_cast<uint64_t>(br.varLong());
            int sid = static_cast<int>(v >> 12);
            int local = static_cast<int>(v & 0xFFFull);
            int ly = local & 0xF;
            int lz = (local >> 4) & 0xF;
            int lx = (local >> 8) & 0xF;
            int wy = secY * 16 + ly;
            if (wy >= 0 && wy < CHUNK_H) {
                auto [bid, meta] = mapGlobalState(family_, sid);
                pendingBlockUpdates.push_back({{secX * 16 + lx, wy, secZ * 16 + lz}, bid, meta});
            }
        }
    } else if (pid == ids_.scSystemChat) {
        std::string txt = br.readAnonNbtText();
        bool overlay = br.bl();
        (void)overlay;
        if (!txt.empty()) pendingChat.push_back("§7" + txt);
    } else if (pid == ids_.scDisguisedChat) {
        std::string txt = br.readAnonNbtText();
        if (!txt.empty()) pendingChat.push_back("§f" + txt);
    } else if (pid == ids_.scPlayerChat) {
        br.skip(16);
        br.varInt();
        if (br.bl()) br.skip(256);
        std::string rawMsg = br.str(256);
        if (!rawMsg.empty()) pendingChat.push_back("<Chat> " + rawMsg);
    } else if (pid == ids_.scSetHealth) {
        float hp = br.f32();
        int32_t food = br.varInt();
        if (!br.err) {
            hasPendingHealth = true;
            pendingHealth = std::clamp(hp, 0.0f, 20.0f);
            pendingFood = static_cast<float>(std::clamp(food, 0, 20));
        }
    } else if (pid == ids_.scSetTime) {
        br.s64();
        int64_t tod = br.s64();
        if (!br.err) {
            hasPendingTime = true;
            pendingWorldTime = ((tod % 24000) + 24000) % 24000;
        }
    } else if (pid == ids_.scSetHeldSlot) {
        int slot = (family_ == ProtoFamily::V1_21_1) ? static_cast<int>(br.s8()) : br.varInt();
        if (!br.err && slot >= 0 && slot < 9) {
            hasPendingHeldSlot = true;
            pendingHeldSlot = slot;
        }
    } else if (pid == ids_.scOpenScreen) {
        int32_t wid = br.varInt();
        int32_t mtype = br.varInt();
        std::string title = stripColorCodes(br.readAnonNbtText());
        if (!br.err) {
            remoteMenu.open = true;
            remoteMenu.windowId = wid;
            remoteMenu.stateId = 0;
            int rows = (mtype >= 0 && mtype <= 5) ? (mtype + 1) : 3;
            remoteMenu.containerSlotCount = rows * 9;
            remoteMenu.title = title.empty() ? "Menu del Servidor" : title;
            remoteMenu.slots.assign(static_cast<size_t>(remoteMenu.containerSlotCount), RemoteMenuSlot{});
            hasPendingMenuOpen = true;
        }
    } else if (pid == ids_.scContainerClose) {
        int32_t wid = (family_ == ProtoFamily::V1_21_1) ? static_cast<int32_t>(br.u8()) : br.varInt();
        if (!br.err && remoteMenu.open && wid == remoteMenu.windowId) {
            remoteMenu.open = false;
            hasPendingMenuClose = true;
        }
    } else if (pid == ids_.scContainerContent) {
        int32_t wid = (family_ == ProtoFamily::V1_21_1) ? static_cast<int32_t>(br.u8()) : br.varInt();
        int32_t stId = br.varInt();
        int32_t cnt = br.varInt();
        if (!br.err && cnt >= 0 && cnt <= 256) {
            std::vector<RemoteMenuSlot> parsed(static_cast<size_t>(cnt));
            for (int i = 0; i < cnt && !br.err; ++i) {
                parsed[i] = parseSlotItem(br, this, family_);
            }
            if (wid == 0) {
                for (int i = 0; i < std::min<int>(cnt, 46); ++i) playerContainerCache_[i] = parsed[i];
                pendingPlayerInvSlots = playerContainerCache_;
                hasPendingPlayerInvSync = true;
            } else if (remoteMenu.open && wid == remoteMenu.windowId) {
                remoteMenu.stateId = stId;
                int copyCnt = std::min<int>(cnt, remoteMenu.containerSlotCount);
                for (int i = 0; i < copyCnt; ++i) remoteMenu.slots[i] = parsed[i];
            }
        }
    } else if (pid == ids_.scContainerSlot) {
        int32_t wid = (family_ == ProtoFamily::V1_21_1) ? static_cast<int32_t>(br.u8()) : br.varInt();
        int32_t stId = br.varInt();
        int16_t slot = br.s16();
        RemoteMenuSlot item = parseSlotItem(br, this, family_);
        if (!br.err && slot >= 0) {
            if (wid == 0 && slot < 46) {
                playerContainerCache_[slot] = item;
                pendingPlayerInvSlots = playerContainerCache_;
                hasPendingPlayerInvSync = true;
            } else if (remoteMenu.open && wid == remoteMenu.windowId && slot < remoteMenu.containerSlotCount) {
                remoteMenu.stateId = stId;
                remoteMenu.slots[slot] = item;
            }
        }
    } else if (pid == ids_.scAddEntity) {
        int32_t eid = br.varInt();
        br.skip(16);
        int32_t typeId = br.varInt();
        double x = br.f64(), y = br.f64(), z = br.f64();
        if (family_ == ProtoFamily::V26_4) {
            uint8_t lpHdr = br.u8();
            if ((lpHdr & 0x03u) != 0) {
                br.skip(5);
                if ((lpHdr & 0x04u) != 0) {
                    while (true) { uint8_t b = br.u8(); if ((b & 0x80u) == 0 || br.err) break; }
                }
            }
        }
        int8_t pitchB = br.s8();
        int8_t yawB = br.s8();
        br.s8();
        if (!br.err) {
            RemoteEntity re;
            re.entityId = eid;
            if (typeId >= 0 && typeId < static_cast<int>(entityTypes26_4_.size())) {
                re.typeName = entityTypes26_4_[typeId];
            }
            re.isPlayer = (re.typeName == "player" || typeId == 148 || typeId == 128);
            re.pos = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
            re.prevPos = re.pos;
            re.yaw = static_cast<float>(yawB) * 360.0f / 256.0f;
            re.pitch = -static_cast<float>(pitchB) * 360.0f / 256.0f;
            entities_[eid] = std::move(re);
        }
    } else if (pid == ids_.scMoveEntPos || pid == ids_.scMoveEntPosRot) {
        int32_t eid = br.varInt();
        int16_t dx = br.s16(), dy = br.s16(), dz = br.s16();
        auto it = entities_.find(eid);
        if (it != entities_.end() && !br.err) {
            it->second.prevPos = it->second.pos;
            it->second.pos += glm::vec3(dx / 4096.0f, dy / 4096.0f, dz / 4096.0f);
            float dist = glm::length(it->second.pos - it->second.prevPos);
            it->second.walkPhase += dist * 2.5f;
            if (pid == ids_.scMoveEntPosRot) {
                it->second.yaw = static_cast<float>(br.s8()) * 360.0f / 256.0f;
                it->second.pitch = -static_cast<float>(br.s8()) * 360.0f / 256.0f;
            }
        }
    } else if (pid == ids_.scMoveEntRot) {
        int32_t eid = br.varInt();
        auto it = entities_.find(eid);
        if (it != entities_.end() && !br.err) {
            it->second.yaw = static_cast<float>(br.s8()) * 360.0f / 256.0f;
            it->second.pitch = -static_cast<float>(br.s8()) * 360.0f / 256.0f;
        }
    } else if (pid == ids_.scRotateHead) {
        int32_t eid = br.varInt();
        int8_t hy = br.s8();
        auto it = entities_.find(eid);
        if (it != entities_.end() && !br.err) {
            it->second.yaw = static_cast<float>(hy) * 360.0f / 256.0f;
        }
    } else if (pid == ids_.scTeleportEntity || pid == ids_.scEntityPosSync) {
        int32_t eid = br.varInt();
        double x = br.f64(), y = br.f64(), z = br.f64();
        auto it = entities_.find(eid);
        if (it != entities_.end() && !br.err) {
            it->second.prevPos = it->second.pos;
            it->second.pos = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
        }
    } else if (pid == ids_.scRemoveEntities) {
        int32_t cnt = br.varInt();
        for (int i = 0; i < cnt && !br.err; ++i) {
            entities_.erase(br.varInt());
        }
    }
}

void JavaClient::decodeChunkWithLight(const uint8_t* data, size_t len) {
    BufReader br{data, len, 0, false};
    int32_t cx = br.s32();
    int32_t cz = br.s32();

    if (family_ == ProtoFamily::V26_4) {
        int32_t hCount = br.varInt();
        for (int i = 0; i < hCount && !br.err; ++i) {
            br.varInt();
            int32_t longsCount = br.varInt();
            if (longsCount > 0 && longsCount <= 256) br.skip(static_cast<size_t>(longsCount) * 8);
        }
    } else {
        br.readAnonNbtText(); // heightmaps anonymous NBT compound
    }

    int32_t dataSize = br.varInt();
    if (br.err || dataSize <= 0 || dataSize > static_cast<int32_t>(br.rem())) return;

    BufReader secReader{data + br.off, static_cast<size_t>(dataSize), 0, false};
    RemoteChunkData out;
    out.cx = cx;
    out.cz = cz;
    constexpr size_t TOTAL = static_cast<size_t>(CHUNK_W) * CHUNK_H * CHUNK_W;
    out.blocks.assign(TOTAL, Blocks::Air);
    out.metas.assign(TOTAL, 0);
    out.biomes.assign(static_cast<size_t>(CHUNK_W * CHUNK_W), static_cast<uint8_t>(BiomeID::Plains));

    auto skipOrReadPalette = [&](int numEntries, bool isBlock, std::vector<int>* decodedIds) {
        uint8_t bpe = secReader.u8();
        if (bpe == 0) {
            int32_t single = secReader.varInt();
            if (family_ != ProtoFamily::V26_4) {
                int32_t lcnt = secReader.varInt();
                if (lcnt > 0) secReader.skip(static_cast<size_t>(lcnt) * 8);
            }
            if (isBlock && decodedIds) decodedIds->assign(numEntries, single);
        } else {
            int maxIndirectBpe = isBlock ? 8 : 3;
            std::vector<int32_t> palette;
            if (bpe <= maxIndirectBpe) {
                int32_t plen = secReader.varInt();
                if (plen < 0 || plen > 4096) { secReader.err = true; return; }
                palette.resize(static_cast<size_t>(plen));
                for (int i = 0; i < plen; ++i) palette[i] = secReader.varInt();
            }
            int valsPerLong = 64 / bpe;
            int expectedLongs = (numEntries + valsPerLong - 1) / valsPerLong;
            int actualLongs = expectedLongs;
            if (family_ != ProtoFamily::V26_4) {
                actualLongs = secReader.varInt();
                if (actualLongs < 0 || actualLongs > 4096) { secReader.err = true; return; }
            }
            std::vector<uint64_t> longs(static_cast<size_t>(actualLongs));
            for (int i = 0; i < actualLongs; ++i) longs[i] = static_cast<uint64_t>(secReader.s64());
            if (secReader.err || !isBlock || !decodedIds) return;

            decodedIds->resize(numEntries);
            uint64_t mask = (1ULL << bpe) - 1ULL;
            for (int i = 0; i < numEntries; ++i) {
                int li = i / valsPerLong;
                int bo = (i % valsPerLong) * bpe;
                int pidx = (li < actualLongs) ? static_cast<int>((longs[li] >> bo) & mask) : 0;
                if (bpe <= maxIndirectBpe) {
                    (*decodedIds)[i] = (pidx >= 0 && pidx < static_cast<int>(palette.size())) ? palette[pidx] : 0;
                } else {
                    (*decodedIds)[i] = pidx;
                }
            }
        }
    };

    std::vector<std::vector<int>> decodedSections;
    decodedSections.reserve(24);
    while (secReader.rem() > 0 && !secReader.err && decodedSections.size() < 32) {
        secReader.s16(); // nonEmptyBlockCount
        if (family_ == ProtoFamily::V26_4) secReader.s16(); // fluidCount

        std::vector<int> secStates;
        skipOrReadPalette(4096, true, &secStates);
        skipOrReadPalette(64, false, nullptr);
        if (!secReader.err && secStates.size() == 4096) {
            decodedSections.push_back(std::move(secStates));
        }
    }

    int baseMinY = chunkMinY_;
    int numSec = static_cast<int>(decodedSections.size());
    if (numSec * 16 != chunkHeight_) {
        baseMinY = (numSec <= 16) ? 0 : -64;
    }

    for (int s = 0; s < numSec; ++s) {
        int baseY = baseMinY + s * 16;
        const auto& secStates = decodedSections[s];
        for (int ly = 0; ly < 16; ++ly) {
            int wy = baseY + ly;
            if (wy < 0 || wy >= CHUNK_H) continue;
            for (int lz = 0; lz < 16; ++lz) {
                for (int lx = 0; lx < 16; ++lx) {
                    int globalId = secStates[(ly * 16 + lz) * 16 + lx];
                    if (globalId == 0) continue;
                    auto [bid, meta] = mapGlobalState(family_, globalId);
                    size_t dst = static_cast<size_t>((wy * CHUNK_W + lz) * CHUNK_W + lx);
                    out.blocks[dst] = bid;
                    out.metas[dst] = meta;
                }
            }
        }
    }

    pendingChunks.push_back(std::move(out));
}

void JavaClient::sendChat(const std::string& msg) {
    if (!inPlay() || msg.empty()) return;
    if (msg[0] == '/') {
        BufWriter w;
        w.str(msg.substr(1, 255));
        sendPacket(ids_.csChatCommand, w.d);
    } else {
        BufWriter w;
        w.str(msg.substr(0, 255));
        w.s64(static_cast<int64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count()));
        w.s64(0);
        w.bl(false);
        w.varInt(0);
        w.bytes(reinterpret_cast<const uint8_t*>("\0\0\0"), 3);
        if (family_ != ProtoFamily::V1_21_1) w.u8(0);
        sendPacket(ids_.csChat, w.d);
    }
}

void JavaClient::sendMovePosRot(double x, double y, double z, float yaw, float pitch, bool onGround) {
    if (!inPlay()) return;
    BufWriter w;
    w.f64(x); w.f64(y); w.f64(z);
    w.f32(yaw - 90.0f); w.f32(-pitch);
    if (family_ == ProtoFamily::V1_21_1) {
        w.bl(onGround);
    } else {
        w.u8(onGround ? 1 : 0);
    }
    sendPacket(ids_.csMovePosRot, w.d);
}

void JavaClient::sendPlayerDig(int status, int x, int y, int z, int face, int sequence) {
    if (!inPlay()) return;
    BufWriter w;
    w.varInt(status);
    w.blockPos(x, y, z);
    w.u8(static_cast<uint8_t>(face));
    w.varInt(sequence > 0 ? sequence : actionSequence_++);
    sendPacket(ids_.csPlayerAction, w.d);
}

void JavaClient::sendUseItemOn(int x, int y, int z, int face, float curX, float curY, float curZ, int sequence) {
    if (!inPlay()) return;
    BufWriter w;
    w.varInt(0);
    w.blockPos(x, y, z);
    w.varInt(face);
    w.f32(curX); w.f32(curY); w.f32(curZ);
    w.bl(false);
    w.bl(false);
    w.varInt(sequence > 0 ? sequence : actionSequence_++);
    sendPacket(ids_.csUseItemOn, w.d);
}

void JavaClient::sendUseItem(int hand, float yaw, float pitch, int sequence) {
    if (!inPlay()) return;
    BufWriter w;
    w.varInt(hand);
    w.varInt(sequence > 0 ? sequence : actionSequence_++);
    w.f32(yaw - 90.0f);
    w.f32(-pitch);
    sendPacket(ids_.csUseItem, w.d);
}

void JavaClient::sendSetCarriedItem(int slot) {
    if (!inPlay()) return;
    BufWriter w;
    w.s16(static_cast<int16_t>(std::clamp(slot, 0, 8)));
    sendPacket(ids_.csSetCarried, w.d);
}

void JavaClient::sendContainerClick(int windowId, int stateId, int slot, int mouseButton, int mode) {
    if (!inPlay()) return;
    BufWriter w;
    if (family_ == ProtoFamily::V1_21_1) w.u8(static_cast<uint8_t>(windowId));
    else w.varInt(windowId);
    w.varInt(stateId);
    w.s16(static_cast<int16_t>(slot));
    w.u8(static_cast<uint8_t>(mouseButton));
    w.varInt(mode);
    w.varInt(0); // changedSlots empty
    w.u8(0);     // empty Slot (count=0) or Optional<HashedStack>(false)
    sendPacket(ids_.csContainerClick, w.d);
}

void JavaClient::sendCloseContainer(int windowId) {
    if (!inPlay()) return;
    BufWriter w;
    if (family_ == ProtoFamily::V1_21_1) w.u8(static_cast<uint8_t>(windowId));
    else w.varInt(windowId);
    sendPacket(ids_.csContainerClose, w.d);
}

void JavaClient::sendClientRespawn() {
    if (!inPlay()) return;
    BufWriter w;
    w.varInt(0);
    sendPacket(ids_.csClientCommand, w.d);
}

} // namespace mc
