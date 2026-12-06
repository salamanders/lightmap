#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "renderer_gl.hpp"
#include "scene_map.hpp"

namespace lm {

// =============================================================================
// Shared Emergent Ecosystem Blackboard ("Holiday Blue-Ball Machine")
//
// Connects independent character agents across the house through:
//   1. Physical Holiday Tokens (presents & ornaments) that actually travel
//      from chimney/eave -> elf relay -> retaining-wall couriers -> tree hooks.
//   2. Live Agent Presence records so every elf, gnome, owl, squirrel, fox,
//      cardinal, snowman, Santa, and nutcracker is subtly aware of nearby
//      neighbors & passing tokens (head gaze, hat tips, ear perks, handoffs).
// =============================================================================
enum class TokenKind : uint8_t {
    ORNAMENT_RUBY = 0,
    ORNAMENT_GOLD = 1,
    ORNAMENT_BLUE = 2,
    ORNAMENT_EMERALD = 3,
    PRESENT_RED = 4,
    PRESENT_GREEN = 5,
};

enum class TokenStage : uint8_t {
    SLIDING_ON_EAVE,       // Sliding down sloped roof eave toward dangling elf
    READY_AT_EAVE,         // Waiting at eave catch point for dangling roof elf
    HELD_BY_DANGLER,       // Swinging down with the upside-down roof elf
    HELD_BY_UPPER_ELF,     // Held by upper windowsill elf before pulley drop
    PULLEY_LOWERING,       // Lowering on golden ribbon toward lower windowsill elf
    HELD_BY_LOWER_ELF,     // Held by lower windowsill elf ready for courier pickup
    WAITING_AT_DROPOFF,    // Sitting at retaining wall / ground dropoff for a courier
    CARRIED_BY_COURIER,    // Carried along retaining wall by gnome/nutcracker courier
    WAITING_AT_LAUNCHPAD,  // Delivered to grappling-hook gnome launchpad!
    ZIPPING_TO_TREE,       // Zipping up Verlet grappling rope into the tree canopy
    HUNG_IN_TREE,          // Permanently swaying on a branch (until gentle age-out)
    STACKED_AT_GIFT_PILE,  // Neatly stacked by snowman/nutcracker (until gentle age-out)
};

struct WorldToken {
    uint32_t id = 0;
    TokenKind kind = TokenKind::ORNAMENT_RUBY;
    TokenStage stage = TokenStage::SLIDING_ON_EAVE;
    Vec2 pos{};
    Vec2 vel{};
    float angle = 0.0f;
    float sizePx = 30.0f;
    float progress = 0.0f; // Stage-specific progress [0..1]
    float ageSec = 0.0f;
    float maxAgeSec = 180.0f;
    int holderId = -1;
    bool nudgedBySquirrel = false;

    bool isOrnament() const noexcept {
        return static_cast<uint8_t>(kind) <= static_cast<uint8_t>(TokenKind::ORNAMENT_EMERALD);
    }

    void draw(FrameDrawList& dl, float timeSec, float alpha = 1.0f) const {
        if (alpha <= 0.01f) return;
        float sway = (stage == TokenStage::HUNG_IN_TREE)
                         ? std::sin(timeSec * 1.9f + static_cast<float>(id) * 1.3f) * 0.16f
                         : angle;
        if (isOrnament()) {
            int col = static_cast<int>(kind);
            dl.addParticle(pos, sizePx * 0.80f, {1.0f, 0.90f, 0.46f, alpha * 0.34f}, 1.0f);
            dl.addSprite(pos, {sizePx, sizePx}, sway, ATLAS_PROPS, col, 0, false,
                         {1.0f, 1.0f, 1.0f, alpha}, 1.0f);
        } else {
            int col = (kind == TokenKind::PRESENT_RED) ? 0 : 1;
            dl.addParticle(pos, sizePx * 0.72f, {1.0f, 0.84f, 0.42f, alpha * 0.28f}, 1.0f);
            dl.addSprite(pos, {sizePx * 1.12f, sizePx * 1.12f}, sway, ATLAS_PROPS, col, 1, false,
                         {1.0f, 1.0f, 1.0f, alpha}, 0.95f);
        }
    }
};

enum class AgentRole : uint8_t {
    SANTA,
    OWL,
    SQUIRREL,
    ELF_DANGLER,
    ELF_UPPER,
    ELF_LOWER,
    GNOME_COURIER,
    GNOME_GRAPPLER,
    SNOWMAN,
    FOX,
    CARDINAL,
    NUTCRACKER,
};

struct AgentPresence {
    int id = 0;
    AgentRole role = AgentRole::ELF_UPPER;
    Vec2 pos{};
    Vec2 vel{};
    bool carryingToken = false;
    bool greeting = false;
};

struct SocialSpark {
    Vec2 pos{};
    Vec2 vel{};
    float age = 0.0f;
    float life = 0.8f;
    Color4 color{1.0f, 0.92f, 0.55f, 1.0f};
};

struct WorldBlackboard {
    std::vector<WorldToken> tokens;
    std::vector<AgentPresence> agents;
    std::vector<SocialSpark> sparks;
    uint32_t nextTokenId = 1;

    void beginFrame() noexcept {
        agents.clear();
    }

    void publishAgent(int id, AgentRole role, Vec2 pos, Vec2 vel = {}, bool carrying = false, bool greeting = false) {
        agents.push_back({id, role, pos, vel, carrying, greeting});
    }

    void emitSocialSpark(Vec2 pos, Color4 col = {1.0f, 0.92f, 0.55f, 1.0f}) {
        if (sparks.size() >= 64) return;
        float ang = static_cast<float>((nextTokenId++ * 73u + sparks.size() * 137u) % 628u) * 0.01f;
        sparks.push_back({pos, {std::cos(ang) * 18.0f, -26.0f - std::fabs(std::sin(ang)) * 18.0f}, 0.0f, 0.85f, col});
    }

    void updateSparks(float dt) {
        for (auto& s : sparks) {
            s.age += dt;
            s.pos += s.vel * dt;
            s.vel.y *= 0.96f;
        }
        std::erase_if(sparks, [](const SocialSpark& s) { return s.age >= s.life; });
    }

    void drawSparks(FrameDrawList& dl) const {
        for (const auto& s : sparks) {
            float a = std::clamp(1.0f - s.age / s.life, 0.0f, 1.0f);
            Color4 c = s.color;
            c.a *= a;
            dl.addParticle(s.pos, 10.0f * (0.5f + 0.5f * a), c, 2.0f);
        }
    }

    // Find nearest moving token OR neighbor agent within `maxDistPx` for subtle gaze & micro-reactions!
    bool findNearestInterest(int selfAgentId, Vec2 selfPos, float maxDistPx,
                             Vec2& outTarget, float& outDist, bool* outIsAgent = nullptr,
                             AgentRole* outRole = nullptr) const noexcept {
        float best = maxDistPx;
        bool found = false;

        for (const auto& a : agents) {
            if (a.id == selfAgentId) continue;
            float d = length(a.pos - selfPos);
            if (d < best) {
                best = d;
                outTarget = a.pos;
                found = true;
                if (outIsAgent) *outIsAgent = true;
                if (outRole) *outRole = a.role;
            }
        }
        for (const auto& t : tokens) {
            if (t.stage == TokenStage::HUNG_IN_TREE || t.stage == TokenStage::STACKED_AT_GIFT_PILE) continue;
            float d = length(t.pos - selfPos);
            if (d < best) {
                best = d;
                outTarget = t.pos;
                found = true;
                if (outIsAgent) *outIsAgent = false;
            }
        }
        outDist = best;
        return found;
    }

    WorldToken* findTokenById(uint32_t id) noexcept {
        for (auto& t : tokens) if (t.id == id) return &t;
        return nullptr;
    }

    WorldToken* findTokenInStage(TokenStage stage, Vec2 nearPos, float maxDist = 1e9f) noexcept {
        WorldToken* best = nullptr;
        float bestD = maxDist;
        for (auto& t : tokens) {
            if (t.stage != stage) continue;
            float d = length(t.pos - nearPos);
            if (d < bestD) {
                bestD = d;
                best = &t;
            }
        }
        return best;
    }

    size_t countActiveInTransit() const noexcept {
        size_t n = 0;
        for (const auto& t : tokens) {
            if (t.stage != TokenStage::HUNG_IN_TREE && t.stage != TokenStage::STACKED_AT_GIFT_PILE) ++n;
        }
        return n;
    }

    size_t countInStage(TokenStage st) const noexcept {
        size_t n = 0;
        for (const auto& t : tokens) if (t.stage == st) ++n;
        return n;
    }
};

} // namespace lm
