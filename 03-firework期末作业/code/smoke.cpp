#include "smoke.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>

namespace {

// 24 x 18 x 24 cell centers with a one-cell, zero-valued halo.
// xyz stores velocity in world units per second, w stores heat.
constexpr int kX = 24, kY = 18, kZ = 24;
constexpr int dy = kX + 2, dz = dy * (kY + 2);
constexpr int kCells = dz * (kZ + 2);
constexpr float h = 112.0f / kX;
const glm::vec3 kOrigin(-56.0f, 0.0f, -56.0f);
using Field = std::array<glm::vec4, kCells>;
Field gFields[2]{}, gCurl{};
Field* gFlow = &gFields[0];
Field* gNext = &gFields[1];
float gPressure[kCells]{}, gDiv[kCells]{};

template<class F>
void cells(F visit) {
    for (int z = 1; z <= kZ; ++z)
        for (int y = 1; y <= kY; ++y)
            for (int x = 1; x <= kX; ++x)
                visit(x + dy * y + dz * z, glm::vec3(x, y, z));
}

glm::vec3 grid(const glm::vec3& position) {
    return (position - kOrigin) / h + 0.5f;
}

glm::vec4 sample(const Field& f, glm::vec3 p) {
    p = glm::clamp(p, glm::vec3(0.0f), glm::vec3(kX, kY, kZ) + 0.999f);
    const glm::ivec3 b(p);
    const int i = b.x + dy * b.y + dz * b.z;
    p -= glm::vec3(b);
    auto plane = [&](int j) {
        return glm::mix(glm::mix(f[j], f[j + 1], p.x),
                        glm::mix(f[j + dy], f[j + dy + 1], p.x), p.y);
    };
    return glm::mix(plane(i), plane(i + dz), p.z);
}

void splat(glm::vec3 position, float radius, float impulse, float lift, float heat) {
    const glm::vec3 p = grid(position);
    const glm::ivec3 lo = glm::max(glm::ivec3(1), glm::ivec3(glm::ceil(p - radius)));
    const glm::ivec3 hi = glm::min(glm::ivec3(kX, kY, kZ), glm::ivec3(glm::floor(p + radius)));
    for (int z = lo.z; z <= hi.z; ++z) {
        for (int y = lo.y; y <= hi.y; ++y) {
            for (int x = lo.x; x <= hi.x; ++x) {
                const glm::vec3 d = glm::vec3(x, y, z) - p;
                const float w = 1.0f - glm::smoothstep(0.0f, radius, glm::length(d));
                glm::vec4& v = (*gFlow)[x + dy * y + dz * z];
                v += w * glm::vec4(d * impulse + glm::vec3(0, lift, 0), heat);
                v.w = std::min(v.w, 5.0f);
            }
        }
    }
}

void solve(float dt) {
    Field& f = *gFlow;
    const glm::vec4 decay(glm::vec3(std::exp(-0.18f * dt)), std::exp(-0.52f * dt));
    cells([&](int i, glm::vec3 p) {
        (*gNext)[i] = sample(f, p - glm::vec3(f[i]) * (dt / h)) * decay;
        (*gNext)[i].y += 4.4f * dt * (*gNext)[i].w;
        // Subtle high-altitude drift so large smoke banks slowly billow across the sky.
        const float altitude = p.y / static_cast<float>(kY);
        (*gNext)[i].x += (0.22f + 0.42f * altitude) * dt;
    });
    std::swap(gFlow, gNext);
    Field& v = *gFlow;
    cells([&](int i, glm::vec3) {
        const glm::vec3 x(v[i + 1] - v[i - 1]);
        const glm::vec3 y(v[i + dy] - v[i - dy]);
        const glm::vec3 z(v[i + dz] - v[i - dz]);
        const glm::vec3 curl = glm::vec3(y.z - z.y, z.x - x.z, x.y - y.x) / (2.0f * h);
        gCurl[i] = glm::vec4(curl, glm::length(curl));
    });
    cells([&](int i, glm::vec3) {
        auto diff = [&](int s) { return gCurl[i + s].w - gCurl[i - s].w; };
        const glm::vec3 grad(diff(1), diff(dy), diff(dz));
        const glm::vec3 n = grad / std::max(glm::length(grad), 1e-5f);
        v[i] += glm::vec4(glm::cross(n, glm::vec3(gCurl[i])) * (1.20f * h * dt), 0.0f);
    });

    // Backward divergence and forward gradient compose to the same
    // seven-point Laplacian used below. Pressure is scaled by dt / h.
    cells([&](int i, glm::vec3) {
        gDiv[i] = v[i].x - v[i - 1].x + v[i].y - v[i - dy].y + v[i].z - v[i - dz].z;
        gPressure[i] = 0.0f;
    });
    float* p = gPressure;
    for (int pass = 0; pass < 7; ++pass) {
        cells([&](int i, glm::vec3) {
            p[i] = (p[i - 1] + p[i + 1] + p[i - dy] + p[i + dy] +
                    p[i - dz] + p[i + dz] - gDiv[i]) / 6.0f;
        });
    }
    cells([&](int i, glm::vec3) {
        glm::vec3 u = glm::vec3(v[i]) - (glm::vec3(p[i + 1], p[i + dy], p[i + dz]) - p[i]);
        v[i] = glm::vec4(u * (24.0f / std::max(24.0f, glm::length(u))), v[i].w);
    });
}

struct Puff {
    glm::vec3 position, velocity, tint;
    glm::vec2 offset;
    float radius, start, end, angle, spin, age, lifetime, density;
};

constexpr size_t kLimit = 2800;
std::vector<Puff> gPuffs;
std::vector<SmokeInstance> gDraw;
std::mt19937 gRandom;

float roll(float a, float b) {
    return std::uniform_real_distribution<float>(a, b)(gRandom);
}

void emitLayer(glm::vec3 pos, glm::vec3 color, int count, float posMin, float posMax,
               float speedMin, float speedMax, float startMin, float startMax,
               float endMin, float endMax, float lifeMin, float lifeMax,
               float density, glm::vec3 normal) {
    for (int i = 0; i < count && gPuffs.size() < kLimit; ++i) {
        const float a = roll(0, 6.283185f);
        const float y = roll(-1, 1);
        const float r = std::sqrt(1.0f - y * y);
        glm::vec3 dir(r * std::cos(a), y, r * std::sin(a));
        dir -= normal * (0.85f * glm::dot(normal, dir));
        const float dirLen = glm::length(dir);
        if (dirLen > 1e-4f) dir /= dirLen;
        Puff p{};
        p.position = pos + dir * roll(posMin, posMax);
        p.velocity = dir * roll(speedMin, speedMax);
        p.tint = glm::mix(glm::vec3(1.0f), color, 0.14f);
        p.offset = glm::vec2(roll(0.0f, 1.0f), roll(0.0f, 1.0f));
        p.radius = p.start = roll(startMin, startMax);
        p.end = roll(endMin, endMax);
        p.angle = a;
        p.spin = roll(-0.85f, 0.85f);
        p.lifetime = roll(lifeMin, lifeMax);
        p.density = density * roll(0.86f, 1.14f);
        gPuffs.push_back(p);
    }
}

} // namespace

void smokeReset() {
    gFlow->fill(glm::vec4(0));
    gPuffs.clear();
    gDraw.clear();
    gPuffs.reserve(kLimit);
    gDraw.reserve(kLimit);
    gRandom.seed(7541);
}

void smokeTrail(const glm::vec3& position) {
    splat(position, 1.5f, 0.0f, 0.14f, 0.04f);
    emitLayer(position, glm::vec3(1.0f), 1, 0.05f, 0.45f, 0.4f, 1.8f,
              0.75f, 1.25f, 2.8f, 4.6f, 3.0f, 4.8f, 0.50f, glm::vec3(0.0f));
}

void smokeBurst(const glm::vec3& position, const glm::vec3& color, const glm::vec3& normal) {
    splat(position, 3.4f, 13.0f, 1.4f, 4.6f);
    // Dense inner core cloud right around the detonation center.
    emitLayer(position, color, 32, 0.3f, 2.8f, 2.5f, 8.5f,
              2.4f, 4.2f, 9.5f, 15.0f, 7.5f, 11.5f, 0.64f, normal);
    // Broad outer billowing smoke bank that expands and lingers across the sky.
    emitLayer(position, color, 44, 1.2f, 5.2f, 7.0f, 16.5f,
              3.4f, 5.6f, 12.5f, 21.0f, 8.5f, 13.5f, 0.50f, normal);
}

void smokeSplit(const glm::vec3& position, const glm::vec3& color) {
    splat(position, 1.8f, 3.5f, 0.35f, 0.75f);
    emitLayer(position, color, 5, 0.15f, 1.4f, 2.0f, 6.5f,
              1.4f, 2.4f, 5.5f, 9.5f, 4.8f, 7.5f, 0.52f, glm::vec3(0.0f));
}

void smokeUpdate(float dt) {
    solve(dt);
    const float follow = 1.0f - std::exp(-1.55f * dt);
    for (Puff& p : gPuffs) {
        const glm::vec3 q = grid(p.position);
        p.velocity = glm::mix(p.velocity, glm::vec3(sample(*gFlow, q)), follow);
        p.position += dt * p.velocity;
        p.angle += dt * p.spin * (1.0f + 2.6f * sample(gCurl, q).w);
        p.age += dt;
        const float t = p.age / p.lifetime;
        p.radius = glm::mix(p.start, p.end, t * (2.0f - t));
    }
    gPuffs.erase(std::remove_if(gPuffs.begin(), gPuffs.end(),
                                [](const Puff& p) { return p.age >= p.lifetime; }), gPuffs.end());
}

const std::vector<SmokeInstance>& smokeInstances(const glm::vec3& camera) {
    gDraw.clear();
    for (const Puff& p : gPuffs) {
        const float t = p.age / p.lifetime;
        const float fadeIn = glm::smoothstep(0.0f, 0.07f, t);
        const float fadeOut = 1.0f - glm::smoothstep(0.32f, 1.0f, t);
        const float expandAtten = std::pow(p.start / std::max(p.radius, 0.01f), 0.32f);
        const float opacity = p.density * fadeIn * fadeOut * expandAtten;
        gDraw.push_back({glm::vec4(p.position, p.radius), glm::vec4(p.tint, opacity),
                         glm::vec3(p.angle, p.offset)});
    }
    auto distance2 = [&](const SmokeInstance& s) {
        const glm::vec3 d = glm::vec3(s.centerRadius) - camera;
        return glm::dot(d, d);
    };
    std::sort(gDraw.begin(), gDraw.end(), [&](const SmokeInstance& a, const SmokeInstance& b) {
        return distance2(a) > distance2(b);
    });
    return gDraw;
}
