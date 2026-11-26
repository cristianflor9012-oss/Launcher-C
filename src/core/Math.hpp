#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <glm/glm.hpp>
#include <numeric>
#include <random>

namespace mc {

struct AABB {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};

    AABB() = default;
    AABB(const glm::vec3& mn, const glm::vec3& mx) : min(mn), max(mx) {}

    bool intersects(const AABB& o) const {
        return (min.x < o.max.x && max.x > o.min.x) &&
               (min.y < o.max.y && max.y > o.min.y) &&
               (min.z < o.max.z && max.z > o.min.z);
    }

    AABB offset(const glm::vec3& d) const { return AABB(min + d, max + d); }
    glm::vec3 center() const { return (min + max) * 0.5f; }
    glm::vec3 size() const { return max - min; }
};

struct Frustum {
    glm::vec4 planes[6]{};

    void update(const glm::mat4& vp) {
        // Gribb-Hartmann extraction (column-major glm::mat4)
        glm::vec4 r0(vp[0][0], vp[1][0], vp[2][0], vp[3][0]);
        glm::vec4 r1(vp[0][1], vp[1][1], vp[2][1], vp[3][1]);
        glm::vec4 r2(vp[0][2], vp[1][2], vp[2][2], vp[3][2]);
        glm::vec4 r3(vp[0][3], vp[1][3], vp[2][3], vp[3][3]);

        planes[0] = r3 + r0; // Left
        planes[1] = r3 - r0; // Right
        planes[2] = r3 + r1; // Bottom
        planes[3] = r3 - r1; // Top
        planes[4] = r3 + r2; // Near
        planes[5] = r3 - r2; // Far

        for (int i = 0; i < 6; ++i) {
            float len = glm::length(glm::vec3(planes[i]));
            if (len > 1e-6f) planes[i] /= len;
        }
    }

    bool intersectsAABB(const glm::vec3& mn, const glm::vec3& mx) const {
        for (int i = 0; i < 6; ++i) {
            const glm::vec4& p = planes[i];
            glm::vec3 pv(
                p.x >= 0.0f ? mx.x : mn.x,
                p.y >= 0.0f ? mx.y : mn.y,
                p.z >= 0.0f ? mx.z : mn.z
            );
            if (glm::dot(glm::vec3(p), pv) + p.w < 0.0f) {
                return false;
            }
        }
        return true;
    }
};

inline uint64_t splitmix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

inline uint32_t hash3D(int x, int y, int z, uint64_t seed) {
    uint64_t h = seed ^ (static_cast<uint64_t>(x) * 73856093ULL)
                      ^ (static_cast<uint64_t>(y) * 19349663ULL)
                      ^ (static_cast<uint64_t>(z) * 83492791ULL);
    return static_cast<uint32_t>(splitmix64(h) & 0xFFFFFFFFULL);
}

inline float hashFloat01(int x, int y, int z, uint64_t seed) {
    return static_cast<float>(hash3D(x, y, z, seed) & 0xFFFFFF) / static_cast<float>(0x1000000);
}

class PerlinNoise {
public:
    explicit PerlinNoise(uint64_t seed = 1337) { reseed(seed); }

    void reseed(uint64_t seed) {
        std::array<uint8_t, 256> p{};
        std::iota(p.begin(), p.end(), 0);
        std::mt19937_64 rng(seed);
        std::shuffle(p.begin(), p.end(), rng);
        for (int i = 0; i < 256; ++i) {
            perm_[i] = perm_[i + 256] = p[i];
        }
    }

    float noise2D(double x, double y) const {
        int X = static_cast<int>(std::floor(x)) & 255;
        int Y = static_cast<int>(std::floor(y)) & 255;
        double xf = x - std::floor(x);
        double yf = y - std::floor(y);
        double u = fade(xf);
        double v = fade(yf);

        int aa = perm_[perm_[X] + Y];
        int ab = perm_[perm_[X] + Y + 1];
        int ba = perm_[perm_[X + 1] + Y];
        int bb = perm_[perm_[X + 1] + Y + 1];

        double x1 = lerp(grad2(aa, xf, yf), grad2(ba, xf - 1.0, yf), u);
        double x2 = lerp(grad2(ab, xf, yf - 1.0), grad2(bb, xf - 1.0, yf - 1.0), u);
        return static_cast<float>(lerp(x1, x2, v));
    }

    float noise3D(double x, double y, double z) const {
        int X = static_cast<int>(std::floor(x)) & 255;
        int Y = static_cast<int>(std::floor(y)) & 255;
        int Z = static_cast<int>(std::floor(z)) & 255;
        double xf = x - std::floor(x);
        double yf = y - std::floor(y);
        double zf = z - std::floor(z);
        double u = fade(xf);
        double v = fade(yf);
        double w = fade(zf);

        int A = perm_[X] + Y, AA = perm_[A] + Z, AB = perm_[A + 1] + Z;
        int B = perm_[X + 1] + Y, BA = perm_[B] + Z, BB = perm_[B + 1] + Z;

        double res = lerp(
            lerp(lerp(grad3(perm_[AA], xf, yf, zf), grad3(perm_[BA], xf - 1, yf, zf), u),
                 lerp(grad3(perm_[AB], xf, yf - 1, zf), grad3(perm_[BB], xf - 1, yf - 1, zf), u), v),
            lerp(lerp(grad3(perm_[AA + 1], xf, yf, zf - 1), grad3(perm_[BA + 1], xf - 1, yf, zf - 1), u),
                 lerp(grad3(perm_[AB + 1], xf, yf - 1, zf - 1), grad3(perm_[BB + 1], xf - 1, yf - 1, zf - 1), u), v),
            w);
        return static_cast<float>(res);
    }

    float fbm2D(double x, double y, int octaves = 4, double lacunarity = 2.0, double gain = 0.5) const {
        double sum = 0.0;
        double amp = 1.0;
        double freq = 1.0;
        double norm = 0.0;
        for (int i = 0; i < octaves; ++i) {
            sum += noise2D(x * freq, y * freq) * amp;
            norm += amp;
            amp *= gain;
            freq *= lacunarity;
        }
        return static_cast<float>(sum / norm);
    }

    float fbm3D(double x, double y, double z, int octaves = 3, double lacunarity = 2.0, double gain = 0.5) const {
        double sum = 0.0;
        double amp = 1.0;
        double freq = 1.0;
        double norm = 0.0;
        for (int i = 0; i < octaves; ++i) {
            sum += noise3D(x * freq, y * freq, z * freq) * amp;
            norm += amp;
            amp *= gain;
            freq *= lacunarity;
        }
        return static_cast<float>(sum / norm);
    }

    float ridged2D(double x, double y, int octaves = 4) const {
        double sum = 0.0;
        double amp = 1.0;
        double freq = 1.0;
        double norm = 0.0;
        for (int i = 0; i < octaves; ++i) {
            double n = 1.0 - std::abs(static_cast<double>(noise2D(x * freq, y * freq)));
            sum += (n * n) * amp;
            norm += amp;
            amp *= 0.5;
            freq *= 2.05;
        }
        return static_cast<float>(sum / norm);
    }

private:
    std::array<uint8_t, 512> perm_{};

    static double fade(double t) { return t * t * t * (t * (t * 6.0 - 15.0) + 10.0); }
    static double lerp(double a, double b, double t) { return a + t * (b - a); }

    static double grad2(int hash, double x, double y) {
        int h = hash & 7;
        double u = h < 4 ? x : y;
        double v = h < 4 ? y : x;
        return ((h & 1) ? -u : u) + ((h & 2) ? -2.0 * v : 2.0 * v) * 0.5;
    }

    static double grad3(int hash, double x, double y, double z) {
        int h = hash & 15;
        double u = h < 8 ? x : y;
        double v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
        return ((h & 1) == 0 ? u : -u) + ((h & 2) == 0 ? v : -v);
    }
};

} // namespace mc
