#pragma once
#include <cmath>
#include <vector>

#include "scene_map.hpp"

namespace lm {

// =============================================================================
// Fast Verlet Rope / Chain / Catenary / Pendulum Physics Solver
// Drives grappling hook ropes, hanging elf chains, swinging presents,
// catenary fairy-light strands, scarves, and hanging solstice lanterns.
// =============================================================================
struct VerletNode {
    Vec2 pos{};
    Vec2 prevPos{};
    bool pinned = false;
};

struct VerletChain {
    std::vector<VerletNode> nodes;
    float segLen = 12.0f;
    float damping = 0.985f;
    float gravityPx = 560.0f; // +Y is screen down (real gravity!)

    void initLine(Vec2 a, Vec2 b, int numNodes, bool pinStart = true, bool pinEnd = false, float slackRatio = 1.0f) {
        numNodes = std::max(2, numNodes);
        nodes.resize(static_cast<size_t>(numNodes));
        float totalLen = length(b - a) * slackRatio;
        segLen = std::max(2.0f, totalLen / static_cast<float>(numNodes - 1));
        for (int i = 0; i < numNodes; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(numNodes - 1);
            Vec2 p = lerp(a, b, t);
            nodes[static_cast<size_t>(i)] = {p, p, (i == 0 && pinStart) || (i == numNodes - 1 && pinEnd)};
        }
    }

    void setEndPin(size_t idx, Vec2 p, bool pinned = true) noexcept {
        if (idx >= nodes.size()) return;
        nodes[idx].pos = p;
        nodes[idx].prevPos = p;
        nodes[idx].pinned = pinned;
    }

    void step(float dt, float windX = 0.0f, int constraintIters = 10) noexcept {
        if (nodes.size() < 2) return;
        float dt2 = dt * dt;

        // 1. Verlet integration
        for (auto& n : nodes) {
            if (n.pinned) continue;
            Vec2 vel = (n.pos - n.prevPos) * damping;
            n.prevPos = n.pos;
            n.pos.x += vel.x + windX * dt2;
            n.pos.y += vel.y + gravityPx * dt2;
        }

        // 2. Distance constraint relaxation
        for (int iter = 0; iter < constraintIters; ++iter) {
            for (size_t i = 0; i + 1 < nodes.size(); ++i) {
                auto& a = nodes[i];
                auto& b = nodes[i + 1];
                Vec2 d = b.pos - a.pos;
                float dist = length(d);
                if (dist < 1e-5f) continue;
                float diff = (dist - segLen) / dist;
                Vec2 corr = d * diff;
                if (!a.pinned && !b.pinned) {
                    a.pos += corr * 0.5f;
                    b.pos -= corr * 0.5f;
                } else if (!a.pinned) {
                    a.pos += corr;
                } else if (!b.pinned) {
                    b.pos -= corr;
                }
            }
        }
    }
};

} // namespace lm
