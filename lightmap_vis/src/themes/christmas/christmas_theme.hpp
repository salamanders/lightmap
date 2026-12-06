#pragma once
#include <omp.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "../../rig_ik.hpp"
#include "../../theme.hpp"
#include "../../verlet.hpp"

namespace lm::christmas {

constexpr float kPi = 3.14159265358979323846f;

// Nudge character anchor onto solid illuminated siding/surface (avoiding #000000 glass & sky_void)
inline Vec2 findLitBodyAnchor(const SceneMap& map, Vec2 basePos, float bodyHalfW, float bodyH, float preferDir = 1.0f) {
    auto isClear = [&](Vec2 p) -> bool {
        const float xs[3] = {p.x - bodyHalfW * 0.7f, p.x, p.x + bodyHalfW * 0.7f};
        const float ys[3] = {p.y - bodyH * 0.85f, p.y - bodyH * 0.45f, p.y - bodyH * 0.12f};
        for (float x : xs) {
            for (float y : ys) {
                if (map.isBlackout(x, y)) return false;
            }
        }
        return true;
    };
    if (isClear(basePos)) return basePos;
    for (float step = 12.0f; step <= 220.0f; step += 12.0f) {
        Vec2 p1{basePos.x + preferDir * step, basePos.y};
        if (isClear(p1)) return p1;
        Vec2 p2{basePos.x - preferDir * step, basePos.y};
        if (isClear(p2)) return p2;
    }
    return basePos;
}

// =============================================================================
// Station 1: Santa Chimney Workshop Dispenser
// Calmly dispenses physical ornaments & wrapped presents onto the sloped gable
// eave slide whenever the house supply chain has room, and tilts his head to
// watch them travel away!
// =============================================================================
class SantaDispenserStation final : public Vignette {
public:
    SantaDispenserStation(Vec2 chimneyTop, const Polyline* slideEave, Vec2 catchPt,
                          const std::string& featId, const SceneMap& map)
        : slideEave_{slideEave}
        , catchPt_{catchPt}
        , sizePx_{std::clamp(map.scalePxPerMeter * 1.02f, 92.0f, 142.0f)}
        , tokenSize_{std::clamp(map.scalePxPerMeter * 0.34f, 28.0f, 40.0f)}
    {
        if (!featId.empty()) reserved_.push_back(featId);
        pos_ = {chimneyTop.x, chimneyTop.y + sizePx_ * 0.62f};
        while (map.isBlackout(pos_.x, pos_.y - sizePx_ * 0.45f) && pos_.y < map.height * 0.5f) {
            pos_.y += 10.0f;
        }
    }

    std::string id() const override { return "station_santa_dispenser"; }
    std::string category() const override { return "icons"; }
    float durationSec() const override { return 0.0f; } // Persistent supply-chain source
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float dt, float /*timeSec*/, float /*fade*/, const SceneMap&, WorldBlackboard& world, WorldSouvenirs&) override {
        spawnTimer_ += dt;
        // Look subtly toward nearest moving token or passing squirrel
        Vec2 interest{};
        float dist = 0.0f;
        if (world.findNearestInterest(101, pos_, 260.0f, interest, dist)) {
            float want = std::clamp((interest.x - pos_.x) * 0.0012f, -0.16f, 0.16f);
            gazeTilt_ += (want - gazeTilt_) * std::min(1.0f, dt * 4.0f);
        }

        // Advance any tokens currently sliding along the sloped eave toward the dangler catch point!
        for (auto& t : world.tokens) {
            if (t.stage != TokenStage::SLIDING_ON_EAVE) continue;
            float speed = t.nudgedBySquirrel ? 0.52f : 0.30f;
            t.progress = std::min(1.0f, t.progress + dt * speed);
            Vec2 startPt{pos_.x - sizePx_ * 0.32f, pos_.y + sizePx_ * 0.36f};
            if (slideEave_) {
                // Follow the real sloped roof eave down to catchPt_!
                float x = std::lerp(startPt.x, catchPt_.x, t.progress);
                float y = catchPt_.y;
                if (slideEave_->sampleAtX(x, y)) {
                    t.pos = {x, y + 10.0f};
                } else {
                    t.pos = lerp(startPt, catchPt_, t.progress);
                }
            } else {
                t.pos = lerp(startPt, catchPt_, t.progress);
            }
            t.angle += dt * (t.nudgedBySquirrel ? 5.5f : 2.6f);
            if (t.progress >= 1.0f) {
                t.stage = TokenStage::READY_AT_EAVE;
                t.progress = 0.0f;
            }
        }

        // Dispense a fresh ornament or present every ~4.2s if supply chain isn't saturated
        if (spawnTimer_ >= 4.2f && world.countActiveInTransit() < 6 &&
            world.countInStage(TokenStage::SLIDING_ON_EAVE) == 0 &&
            world.countInStage(TokenStage::READY_AT_EAVE) == 0) {
            spawnTimer_ = 0.0f;
            ++dispensedCount_;
            // Alternate ornaments (~65%) and wrapped presents (~35%) so both the tree & gift pile grow!
            TokenKind kind = (dispensedCount_ % 3 == 0)
                                 ? ((dispensedCount_ % 6 == 0) ? TokenKind::PRESENT_GREEN : TokenKind::PRESENT_RED)
                                 : static_cast<TokenKind>(dispensedCount_ % 4);
            Vec2 startPt{pos_.x - sizePx_ * 0.32f, pos_.y + sizePx_ * 0.36f};
            WorldToken tok;
            tok.id = world.nextTokenId++;
            tok.kind = kind;
            tok.stage = TokenStage::SLIDING_ON_EAVE;
            tok.pos = startPt;
            tok.sizePx = tokenSize_;
            world.tokens.push_back(tok);
            world.emitSocialSpark(startPt, {1.0f, 0.90f, 0.48f, 1.0f});
        }

        world.publishAgent(101, AgentRole::SANTA, pos_);
    }

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&, const WorldBlackboard&) const override {
        float bob = std::sin(timeSec * 1.2f) * 4.0f;
        Vec2 p{pos_.x, pos_.y + bob};
        dl.addParticle(p, sizePx_ * 0.65f, {1.0f, 0.85f, 0.42f, fade * 0.24f}, 1.0f);
        dl.addSprite(p, {sizePx_, sizePx_}, gazeTilt_, ATLAS_ICONS, 0, 0, false, {1, 1, 1, fade}, 0.95f);
    }

private:
    const Polyline* slideEave_ = nullptr;
    Vec2 catchPt_{};
    Vec2 pos_{};
    float sizePx_ = 112.0f;
    float tokenSize_ = 34.0f;
    float spawnTimer_ = 3.5f; // Dispense almost immediately at startup
    float gazeTilt_ = 0.0f;
    uint32_t dispensedCount_ = 0;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Station 2: Multi-Story 3-Elf Present & Ornament Relay (Live Handshakes!)
// - Dangler Elf waits for a real READY_AT_EAVE token, swings down on its Verlet
//   rope, and hands it off ONLY when Upper Sill Elf is free.
// - Upper Sill Elf lowers that exact token on a golden ribbon to Lower Sill Elf.
// - Lower Sill Elf places it onto the retaining wall dropoff for Courier Gnomes!
// =============================================================================
class ElfRelayStation final : public Vignette {
public:
    ElfRelayStation(const EaveAboveWindowLink& link,
                    const Polyline* eavePl,
                    const Polyline* upperSill,
                    const Polyline* lowerSill,
                    Vec2 dropoffSpot,
                    const SceneMap& map)
        : dropoffSpot_{dropoffSpot}
        , elfH_{std::clamp(map.scalePxPerMeter * 0.88f, 88.0f, 134.0f)}
    {
        reserved_.push_back(link.sillId);
        if (lowerSill) reserved_.push_back(lowerSill->id);

        Vec2 sillRight = upperSill ? upperSill->points.back() : Vec2{link.eaveX + 80.0f, link.eaveY + link.dropPx};
        Vec2 sillLeft = upperSill ? upperSill->points.front() : Vec2{link.eaveX - 80.0f, link.eaveY + link.dropPx};
        Vec2 candR = findLitBodyAnchor(map, {sillRight.x + elfH_ * 0.18f, sillRight.y}, elfH_ * 0.28f, elfH_ * 0.92f, +1.0f);
        Vec2 candL = findLitBodyAnchor(map, {sillLeft.x - elfH_ * 0.18f, sillLeft.y}, elfH_ * 0.28f, elfH_ * 0.92f, -1.0f);
        bool useRight = length(candR - sillRight) <= length(candL - sillLeft);
        upperPerch_ = useRight ? candR : candL;
        sideSign_ = useRight ? 1.0f : -1.0f;

        float ey = link.eaveY;
        if (eavePl && eavePl->sampleAtX(upperPerch_.x, ey)) {
            eaveAnchor_ = {upperPerch_.x + sideSign_ * 14.0f, ey + 14.0f};
        } else {
            eaveAnchor_ = {upperPerch_.x + sideSign_ * 14.0f, link.eaveY + 14.0f};
        }

        if (lowerSill) {
            hasLower_ = true;
            Vec2 lRef = (sideSign_ > 0.0f) ? lowerSill->points.back() : lowerSill->points.front();
            lowerPerch_ = findLitBodyAnchor(map, {lRef.x + sideSign_ * elfH_ * 0.20f, lRef.y},
                                            elfH_ * 0.28f, elfH_ * 0.92f, sideSign_);
        }

        float gap = std::max(80.0f, upperPerch_.y - eaveAnchor_.y);
        float ropeLen = std::clamp(gap - elfH_ * 2.05f, 24.0f, gap * 0.38f);
        rope_.initLine(eaveAnchor_, {eaveAnchor_.x, eaveAnchor_.y + ropeLen}, 8, true, false, 1.0f);
        rope_.gravityPx = 420.0f;
        rope_.damping = 0.975f;
    }

    Vec2 eaveCatchPoint() const noexcept { return eaveAnchor_; }
    Vec2 dropoffPoint() const noexcept { return dropoffSpot_; }

    std::string id() const override { return "station_elf_relay"; }
    std::string category() const override { return "elves"; }
    float durationSec() const override { return 0.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float dt, float timeSec, float /*fade*/, const SceneMap&, WorldBlackboard& world, WorldSouvenirs&) override {
        float wind = std::sin(timeSec * 1.15f) * 65.0f;
        rope_.setEndPin(0, eaveAnchor_, true);
        rope_.step(dt, wind, 10);

        Vec2 hangTip = rope_.nodes.back().pos;
        float sway = std::sin(timeSec * 1.15f) * 0.10f;
        Vec2 dangHip{hangTip.x + std::sin(sway) * elfH_ * 0.22f, hangTip.y + elfH_ * 0.34f};
        Vec2 upperHip{upperPerch_.x - sideSign_ * 8.0f, upperPerch_.y - elfH_ * 0.40f};
        Vec2 passSpot{std::lerp(dangHip.x, upperHip.x, 0.48f),
                      std::lerp(dangHip.y + elfH_ * 0.42f, upperHip.y - elfH_ * 0.36f, 0.5f)};

        // 1. Dangler Elf state machine
        if (danglerTokenId_ == 0) {
            if (auto* ready = world.findTokenInStage(TokenStage::READY_AT_EAVE, eaveAnchor_)) {
                danglerTokenId_ = ready->id;
                ready->stage = TokenStage::HELD_BY_DANGLER;
                ready->progress = 0.0f;
            }
        } else if (auto* tok = world.findTokenById(danglerTokenId_)) {
            tok->progress = std::min(1.0f, tok->progress + dt * 0.72f);
            tok->pos = lerp(eaveAnchor_, passSpot, tok->progress);
            tok->angle = sway * 1.2f;
            // Live handshake with Upper Elf when Upper Elf is free!
            if (tok->progress >= 1.0f && upperTokenId_ == 0 && pulleyTokenId_ == 0) {
                upperTokenId_ = tok->id;
                danglerTokenId_ = 0;
                tok->stage = TokenStage::HELD_BY_UPPER_ELF;
                tok->progress = 0.0f;
                world.emitSocialSpark(passSpot, {1.0f, 0.94f, 0.55f, 1.0f});
            }
        } else {
            danglerTokenId_ = 0;
        }

        // 2. Upper Sill Elf -> Lowering Pulley Ribbon
        if (upperTokenId_ != 0) {
            if (auto* tok = world.findTokenById(upperTokenId_)) {
                tok->progress += dt * 0.85f;
                tok->pos = lerp(passSpot, {upperPerch_.x, upperPerch_.y + 8.0f}, std::clamp(tok->progress, 0.0f, 1.0f));
                tok->angle = std::sin(timeSec * 3.0f) * 0.08f;
                if (tok->progress >= 1.0f) {
                    if (hasLower_ && lowerTokenId_ == 0) {
                        pulleyTokenId_ = tok->id;
                        upperTokenId_ = 0;
                        tok->stage = TokenStage::PULLEY_LOWERING;
                        tok->progress = 0.0f;
                    } else if (!hasLower_) {
                        // Single-story fallback: lower directly to ground dropoff
                        pulleyTokenId_ = tok->id;
                        upperTokenId_ = 0;
                        tok->stage = TokenStage::PULLEY_LOWERING;
                        tok->progress = 0.0f;
                    }
                }
            } else {
                upperTokenId_ = 0;
            }
        }

        // 3. Pulley Ribbon lowering down to Lower Sill Elf (or dropoff)
        if (pulleyTokenId_ != 0) {
            if (auto* tok = world.findTokenById(pulleyTokenId_)) {
                tok->progress = std::min(1.0f, tok->progress + dt * 0.45f);
                Vec2 pStart{upperPerch_.x, upperPerch_.y + 10.0f};
                Vec2 pEnd = hasLower_ ? Vec2{lowerPerch_.x, lowerPerch_.y - elfH_ * 0.72f} : dropoffSpot_;
                tok->pos = lerp(pStart, pEnd, tok->progress);
                tok->pos.x += std::sin(timeSec * 3.5f) * 4.0f * std::sin(tok->progress * kPi);
                tok->angle = std::sin(timeSec * 3.5f) * 0.14f;
                if (tok->progress >= 1.0f) {
                    if (hasLower_) {
                        lowerTokenId_ = tok->id;
                        pulleyTokenId_ = 0;
                        tok->stage = TokenStage::HELD_BY_LOWER_ELF;
                        tok->progress = 0.0f;
                        world.emitSocialSpark(tok->pos, {0.65f, 1.0f, 0.72f, 1.0f});
                    } else {
                        pulleyTokenId_ = 0;
                        tok->stage = TokenStage::WAITING_AT_DROPOFF;
                        tok->pos = dropoffSpot_;
                        tok->angle = 0.0f;
                    }
                }
            } else {
                pulleyTokenId_ = 0;
            }
        }

        // 4. Lower Sill Elf gently places token onto retaining wall / ground dropoff!
        if (lowerTokenId_ != 0) {
            if (auto* tok = world.findTokenById(lowerTokenId_)) {
                tok->progress += dt * 0.65f;
                Vec2 holdPt{lowerPerch_.x, lowerPerch_.y - elfH_ * 0.70f};
                Vec2 putPt = dropoffSpot_;
                tok->pos = lerp(holdPt, putPt, std::clamp(tok->progress, 0.0f, 1.0f));
                tok->angle = 0.0f;
                if (tok->progress >= 1.0f && world.countInStage(TokenStage::WAITING_AT_DROPOFF) < 3) {
                    tok->stage = TokenStage::WAITING_AT_DROPOFF;
                    tok->pos = {putPt.x + static_cast<float>((tok->id % 3) * 14 - 14), putPt.y};
                    lowerTokenId_ = 0;
                }
            } else {
                lowerTokenId_ = 0;
            }
        }

        // Check if a Courier Gnome is nearby so Lower Elf waves warmly!
        Vec2 nearPos{};
        float nearD = 0.0f;
        AgentRole nearRole = AgentRole::FOX;
        bool isAg = false;
        lowerWave_ = hasLower_ && world.findNearestInterest(203, lowerPerch_, 130.0f, nearPos, nearD, &isAg, &nearRole)
                     && isAg && nearRole == AgentRole::GNOME_COURIER;

        world.publishAgent(201, AgentRole::ELF_DANGLER, dangHip, {}, danglerTokenId_ != 0);
        world.publishAgent(202, AgentRole::ELF_UPPER, upperHip, {}, upperTokenId_ != 0);
        if (hasLower_) {
            world.publishAgent(203, AgentRole::ELF_LOWER, {lowerPerch_.x, lowerPerch_.y - elfH_ * 0.42f}, {},
                               lowerTokenId_ != 0, lowerWave_);
        }
    }

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&, const WorldBlackboard& world) const override {
        // 1. Verlet rope from sloped eave
        std::vector<Vec2> ropePts;
        ropePts.reserve(rope_.nodes.size());
        for (const auto& n : rope_.nodes) ropePts.push_back(n.pos);
        FrameDrawList::pushPolylineRibbon(dl.fgRibbons, ropePts, 3.8f, {0.96f, 0.80f, 0.44f, fade});

        Vec2 hangTip = rope_.nodes.back().pos;
        float sway = std::sin(timeSec * 1.15f) * 0.10f;
        Vec2 dangHip{hangTip.x + std::sin(sway) * elfH_ * 0.22f, hangTip.y + elfH_ * 0.34f};
        Vec2 upperHip{upperPerch_.x - sideSign_ * 8.0f, upperPerch_.y - elfH_ * 0.40f};
        Vec2 passSpot{std::lerp(dangHip.x, upperHip.x, 0.48f),
                      std::lerp(dangHip.y + elfH_ * 0.42f, upperHip.y - elfH_ * 0.36f, 0.5f)};

        // 2. Dangling Elf reaches toward active token (or sways cheerfully waiting)
        Vec2 dangReach = passSpot;
        if (danglerTokenId_ != 0) {
            for (const auto& t : world.tokens) if (t.id == danglerTokenId_) { dangReach = t.pos; break; }
        }
        ElfPose dangler;
        dangler.hip = dangHip;
        dangler.bodyAngle = kPi + sway;
        dangler.heightPx = elfH_;
        dangler.facingRight = (sideSign_ < 0.0f);
        dangler.redTunic = false;
        dangler.leftFootTarget = {hangTip.x - elfH_ * 0.09f, hangTip.y};
        dangler.rightFootTarget = {hangTip.x + elfH_ * 0.09f, hangTip.y};
        dangler.leftHandTarget = {dangReach.x - elfH_ * 0.13f, dangReach.y};
        dangler.rightHandTarget = {dangReach.x + elfH_ * 0.13f, dangReach.y};
        dangler.headTilt = std::sin(timeSec * 1.7f) * 0.09f;
        dangler.alpha = fade;
        emitElfPuppet(dl, dangler);

        // 3. Upper Sill Elf reaches up to catch OR cranks the golden pulley ribbon
        Vec2 upReach = passSpot;
        if (upperTokenId_ != 0) {
            for (const auto& t : world.tokens) if (t.id == upperTokenId_) { upReach = t.pos; break; }
        } else if (pulleyTokenId_ != 0) {
            upReach = {upperHip.x, upperHip.y + elfH_ * 0.05f + std::sin(timeSec * 6.0f) * 7.0f};
        }
        ElfPose catcher;
        catcher.hip = upperHip;
        catcher.bodyAngle = std::sin(timeSec * 2.2f) * 0.05f;
        catcher.heightPx = elfH_;
        catcher.facingRight = (sideSign_ < 0.0f);
        catcher.redTunic = true;
        catcher.leftFootTarget = {upperPerch_.x - elfH_ * 0.16f, upperPerch_.y};
        catcher.rightFootTarget = {upperPerch_.x + elfH_ * 0.16f, upperPerch_.y};
        catcher.leftHandTarget = {upReach.x - elfH_ * 0.13f, upReach.y + 6.0f};
        catcher.rightHandTarget = {upReach.x + elfH_ * 0.13f, upReach.y + 6.0f};
        catcher.headTilt = (pulleyTokenId_ != 0) ? 0.16f : -0.14f;
        catcher.alpha = fade;
        emitElfPuppet(dl, catcher);

        // 4. Golden lowering ribbon whenever a token is being lowered!
        if (pulleyTokenId_ != 0) {
            for (const auto& t : world.tokens) {
                if (t.id == pulleyTokenId_) {
                    FrameDrawList::pushPolylineRibbon(
                        dl.fgRibbons,
                        {{upperPerch_.x, upperPerch_.y + 4.0f}, t.pos},
                        2.8f, {1.0f, 0.86f, 0.36f, fade * 0.92f});
                    break;
                }
            }
        }

        // 5. Lower Sill Elf catching from pulley or waving to Courier Gnomes!
        if (hasLower_) {
            Vec2 lowerHip{lowerPerch_.x, lowerPerch_.y - elfH_ * 0.40f};
            Vec2 loReach{lowerHip.x, lowerHip.y - elfH_ * 0.30f};
            if (lowerTokenId_ != 0) {
                for (const auto& t : world.tokens) if (t.id == lowerTokenId_) { loReach = t.pos; break; }
            } else if (pulleyTokenId_ != 0) {
                for (const auto& t : world.tokens) if (t.id == pulleyTokenId_) { loReach = {t.pos.x, std::max(lowerHip.y - elfH_ * 0.42f, t.pos.y)}; break; }
            }
            ElfPose lowerElf;
            lowerElf.hip = lowerHip;
            lowerElf.bodyAngle = std::sin(timeSec * 1.6f) * 0.05f;
            lowerElf.heightPx = elfH_;
            lowerElf.facingRight = (sideSign_ < 0.0f);
            lowerElf.redTunic = false;
            lowerElf.leftFootTarget = {lowerPerch_.x - elfH_ * 0.16f, lowerPerch_.y};
            lowerElf.rightFootTarget = {lowerPerch_.x + elfH_ * 0.16f, lowerPerch_.y};
            lowerElf.leftHandTarget = {loReach.x - elfH_ * 0.14f, loReach.y};
            lowerElf.rightHandTarget = lowerWave_
                ? Vec2{lowerHip.x + elfH_ * 0.28f, lowerHip.y - elfH_ * 0.34f + std::sin(timeSec * 9.0f) * 9.0f}
                : Vec2{loReach.x + elfH_ * 0.14f, loReach.y};
            lowerElf.alpha = fade;
            emitElfPuppet(dl, lowerElf);
        }
    }

private:
    Vec2 eaveAnchor_{};
    Vec2 upperPerch_{};
    bool hasLower_ = false;
    Vec2 lowerPerch_{};
    Vec2 dropoffSpot_{};
    float sideSign_ = 1.0f;
    float elfH_ = 104.0f;
    uint32_t danglerTokenId_ = 0;
    uint32_t upperTokenId_ = 0;
    uint32_t pulleyTokenId_ = 0;
    uint32_t lowerTokenId_ = 0;
    bool lowerWave_ = false;
    VerletChain rope_;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Station 3: Retaining-Wall Courier Highway + Aware Snowman, Fox & Nutcracker
// - Two independent Courier Gnomes walk the real retaining_wall/ground_edge
//   polyline collecting WAITING_AT_DROPOFF tokens:
//     * Ornaments -> carried over to the Tree Grappling-Hook Launchpad!
//     * Wrapped Presents -> carried to the Gift Pile beside the Snowman!
// - Micro-reactions:
//     * Snowman tips its top hat when a courier or nutcracker walks within 95px!
//     * Sleeping Red Fox perks awake briefly when someone walks within 85px!
//     * Crossing Couriers pause briefly to nod & emit a warm friendship sparkle!
// =============================================================================
class RetainingWallCommunityStation final : public Vignette {
public:
    RetainingWallCommunityStation(const Polyline& ledge, Vec2 dropoffPt, Vec2 launchpadPt, const SceneMap& map)
        : ledge_{ledge}
        , scale_{std::clamp(map.scalePxPerMeter * 0.78f, 74.0f, 114.0f)}
        , dropoffT_{projectT(ledge, dropoffPt)}
        , launchT_{projectT(ledge, launchpadPt)}
    {
        reserved_.push_back(ledge.id);
        snowPos_ = findLitBodyAnchor(map, ledge.sample(0.68f), scale_ * 0.35f, scale_ * 1.4f, +1.0f);
        foxPos_  = findLitBodyAnchor(map, ledge.sample(0.38f), scale_ * 0.45f, scale_ * 0.65f, -1.0f);
        giftPileT_ = std::clamp(projectT(ledge, {snowPos_.x + scale_ * 0.72f, snowPos_.y}), 0.12f, 0.90f);

        // Two independent Courier Gnomes starting at different spots with slightly different walk speeds
        couriers_[0] = {301, 0, dropoffT_ - 0.08f, dropoffT_, 0.16f, 0, 0.0f, false};
        couriers_[1] = {302, 1, launchT_ + 0.12f, dropoffT_, 0.135f, 0, 0.0f, true};
        nutT_ = 0.84f;
    }

    std::string id() const override { return "station_retaining_wall_community"; }
    std::string category() const override { return "icons"; }
    float durationSec() const override { return 0.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float dt, float timeSec, float /*fade*/, const SceneMap&, WorldBlackboard& world, WorldSouvenirs&) override {
        // 1. Update both autonomous Courier Gnomes
        for (int i = 0; i < 2; ++i) {
            auto& c = couriers_[i];
            if (c.greetPause > 0.0f) {
                c.greetPause = std::max(0.0f, c.greetPause - dt);
            } else {
                // Choose goal autonomously
                if (c.tokenId == 0) {
                    c.targetT = dropoffT_;
                    Vec2 myPos = ledge_.sample(c.t);
                    if (auto* waiting = world.findTokenInStage(TokenStage::WAITING_AT_DROPOFF, myPos, 56.0f)) {
                        c.tokenId = waiting->id;
                        waiting->stage = TokenStage::CARRIED_BY_COURIER;
                        waiting->holderId = c.agentId;
                        c.targetT = waiting->isOrnament() ? launchT_ : giftPileT_;
                        world.emitSocialSpark(myPos, {1.0f, 0.94f, 0.56f, 1.0f});
                    }
                } else if (auto* tok = world.findTokenById(c.tokenId)) {
                    c.targetT = tok->isOrnament() ? launchT_ : giftPileT_;
                    if (std::fabs(c.t - c.targetT) < 0.03f) {
                        if (tok->isOrnament()) {
                            tok->stage = TokenStage::WAITING_AT_LAUNCHPAD;
                            tok->pos = ledge_.sample(launchT_);
                        } else {
                            tok->stage = TokenStage::STACKED_AT_GIFT_PILE;
                            size_t pileIdx = world.countInStage(TokenStage::STACKED_AT_GIFT_PILE);
                            Vec2 gp = ledge_.sample(giftPileT_);
                            tok->pos = {gp.x + static_cast<float>((pileIdx % 3) * 20 - 20),
                                        gp.y - 16.0f - static_cast<float>((pileIdx / 3) * 22)};
                            tok->ageSec = 0.0f;
                            tok->maxAgeSec = 140.0f;
                        }
                        world.emitSocialSpark(tok->pos, {0.55f, 1.0f, 0.72f, 1.0f});
                        c.tokenId = 0;
                        // Wander slightly before heading back to dropoff so movement feels organic
                        c.targetT = dropoffT_;
                    }
                } else {
                    c.tokenId = 0;
                }

                float diff = c.targetT - c.t;
                if (std::fabs(diff) > 0.008f) {
                    c.facingRight = (diff > 0.0f);
                    c.t += std::copysign(std::min(std::fabs(diff), c.speed * dt), diff);
                }
            }

            Vec2 pos = ledge_.sample(c.t);
            if (c.tokenId != 0) {
                if (auto* tok = world.findTokenById(c.tokenId)) {
                    tok->pos = {pos.x + (c.facingRight ? 20.0f : -20.0f), pos.y - scale_ * 0.44f};
                    tok->angle = std::sin(timeSec * 6.0f) * 0.10f;
                }
            }
            world.publishAgent(c.agentId, AgentRole::GNOME_COURIER, pos, {}, c.tokenId != 0, c.greetPause > 0.0f);
        }

        // Social crossing micro-interaction between the two Courier Gnomes!
        if (std::fabs(couriers_[0].t - couriers_[1].t) < 0.045f &&
            couriers_[0].greetPause <= 0.0f && couriers_[1].greetPause <= 0.0f &&
            (timeSec - lastCourierGreet_) > 8.0f) {
            lastCourierGreet_ = timeSec;
            couriers_[0].greetPause = 0.75f;
            couriers_[1].greetPause = 0.75f;
            Vec2 mid = ledge_.sample(0.5f * (couriers_[0].t + couriers_[1].t));
            world.emitSocialSpark({mid.x, mid.y - scale_ * 0.75f}, {1.0f, 0.88f, 0.48f, 1.0f});
        }

        // 2. Nutcracker patrol near the gift pile
        nutT_ = 0.82f + std::sin(timeSec * 0.45f) * 0.07f;
        Vec2 nutPos = ledge_.sample(nutT_);
        world.publishAgent(305, AgentRole::NUTCRACKER, nutPos);

        // 3. Snowman subtle awareness: tips its hat when a Courier or Nutcracker passes within 95px!
        Vec2 nearS{};
        float distS = 0.0f;
        bool isAgS = false;
        bool snowGreet = world.findNearestInterest(303, snowPos_, 95.0f, nearS, distS, &isAgS) && isAgS;
        float wantHatTip = snowGreet ? 0.28f : 0.0f;
        snowHatTip_ += (wantHatTip - snowHatTip_) * std::min(1.0f, dt * 6.0f);
        world.publishAgent(303, AgentRole::SNOWMAN, snowPos_, {}, false, snowGreet);

        // 4. Sleeping Red Fox subtle awareness: perks awake briefly when a Courier steps within 85px!
        Vec2 nearF{};
        float distF = 0.0f;
        bool isAgF = false;
        bool foxStir = world.findNearestInterest(304, foxPos_, 85.0f, nearF, distF, &isAgF) && isAgF;
        float wantAlert = foxStir ? 1.0f : 0.0f;
        foxAlert_ += (wantAlert - foxAlert_) * std::min(1.0f, dt * 4.5f);
        world.publishAgent(304, AgentRole::FOX, foxPos_);
    }

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&, const WorldBlackboard&) const override {
        // 1. Snowman (tips top hat smoothly when neighbors pass by!)
        float sway = std::sin(timeSec * 1.4f) * 0.05f + snowHatTip_ * 0.25f;
        Vec2 base{snowPos_.x, snowPos_.y - scale_ * 0.34f};
        Vec2 mid{snowPos_.x + sway * 16.0f, base.y - scale_ * 0.48f};
        Vec2 head{snowPos_.x + sway * 34.0f, mid.y - scale_ * 0.46f - snowHatTip_ * 14.0f};
        dl.addSprite(base, {scale_ * 0.80f, scale_ * 0.72f}, sway * 0.3f, ATLAS_ICONS, 1, 0, false, {1, 1, 1, fade}, 0.85f);
        dl.addSprite(mid, {scale_ * 0.62f, scale_ * 0.56f}, sway * 0.6f, ATLAS_ICONS, 1, 0, false, {1, 1, 1, fade}, 0.85f);
        dl.addSprite(head, {scale_ * 0.66f, scale_ * 0.66f}, sway + snowHatTip_, ATLAS_ICONS, 2, 0, false, {1, 1, 1, fade}, 0.95f);

        // 2. Curled Sleeping Red Fox (gently perks up when a gnome walks close!)
        float foxBreathe = 1.0f + std::sin(timeSec * 1.3f) * 0.03f;
        dl.addSprite({foxPos_.x, foxPos_.y - scale_ * 0.28f - foxAlert_ * 6.0f},
                     {scale_ * 1.05f * foxBreathe, scale_ * (0.82f + 0.08f * foxAlert_) * foxBreathe},
                     foxAlert_ * 0.09f, ATLAS_WILDLIFE, 0, 1, false, {1, 1, 1, fade}, 0.9f);

        // 3. Spinning Golden Dreidel beside the fox
        float wobble = std::sin(timeSec * 5.2f) * 0.16f;
        Vec2 drPos{foxPos_.x + scale_ * 1.02f, foxPos_.y - scale_ * 0.28f};
        dl.addParticle(drPos, scale_ * 0.40f, {0.35f, 0.72f, 1.0f, fade * 0.35f}, 1.0f);
        dl.addSprite(drPos, {scale_ * 0.56f, scale_ * 0.56f}, wobble, ATLAS_PROPS, 1, 2, false, {1, 1, 1, fade}, 0.95f);

        // 4. Marching Nutcracker patrolling beside the gift pile
        Vec2 nutPos = ledge_.sample(nutT_);
        float stepBob = std::fabs(std::sin(timeSec * 4.2f)) * 5.0f;
        bool nutRight = std::cos(timeSec * 0.45f) >= 0.0f;
        dl.addSprite({nutPos.x, nutPos.y - scale_ * 0.52f - stepBob},
                     {scale_ * 0.94f, scale_ * 1.06f}, 0.0f, ATLAS_ICONS, 3, 0, !nutRight, {1, 1, 1, fade}, 0.95f);

        // 5. Autonomous Courier Gnomes carrying real presents & ornaments along the retaining wall!
        for (const auto& c : couriers_) {
            Vec2 pos = ledge_.sample(c.t);
            float walkBob = (c.greetPause > 0.0f) ? 0.0f : std::fabs(std::sin(timeSec * 7.0f + c.agentId)) * 4.0f;
            GnomePose gp;
            gp.feetCenter = {pos.x, pos.y - walkBob};
            gp.heightPx = scale_ * 0.92f;
            gp.facingRight = c.facingRight;
            gp.hatStyle = c.hatStyle;
            gp.tiltRad = (c.greetPause > 0.0f) ? (c.facingRight ? 0.14f : -0.14f) : std::sin(timeSec * 5.0f) * 0.05f;
            gp.aimHandTarget = {pos.x + (c.facingRight ? 22.0f : -22.0f), pos.y - scale_ * 0.44f};
            gp.alpha = fade;
            emitGnomePuppet(dl, gp);
        }
    }

private:
    struct Courier {
        int agentId = 0;
        int hatStyle = 0;
        float t = 0.5f;
        float targetT = 0.5f;
        float speed = 0.15f;
        uint32_t tokenId = 0;
        float greetPause = 0.0f;
        bool facingRight = true;
    };
    Polyline ledge_;
    Vec2 snowPos_{};
    Vec2 foxPos_{};
    float scale_ = 90.0f;
    float dropoffT_ = 0.5f;
    float launchT_ = 0.2f;
    float giftPileT_ = 0.78f;
    float nutT_ = 0.84f;
    float snowHatTip_ = 0.0f;
    float foxAlert_ = 0.0f;
    float lastCourierGreet_ = -10.0f;
    Courier couriers_[2];
    std::vector<std::string> reserved_;

    static float projectT(const Polyline& pl, Vec2 pt) noexcept {
        float bestT = 0.5f, bestD = 1e9f;
        for (int i = 0; i <= 40; ++i) {
            float t = static_cast<float>(i) / 40.0f;
            float d = length(pl.sample(t) - pt);
            if (d < bestD) { bestD = d; bestT = t; }
        }
        return bestT;
    }
};

// =============================================================================
// Station 4: Tree Grappling-Hook Gnome Crew (Consumes Delivered Ornaments!)
// Receives real WAITING_AT_LAUNCHPAD ornaments delivered by Courier Gnomes,
// fires a brass grappling hook on a Verlet rope into a tree branch, zips that
// exact ornament up into the canopy, and leaves it swaying softly!
// =============================================================================
class GnomeGrapplerStation final : public Vignette {
public:
    GnomeGrapplerStation(const TreeLaunchSite& site, const SceneMap& map)
        : targetMin_{site.targetMin}
        , targetMax_{site.targetMax}
        , gnomeH_{std::clamp(map.scalePxPerMeter * 0.82f, 84.0f, 120.0f)}
    {
        reserved_.push_back(site.treeId);
        launchPos_ = findLitBodyAnchor(map, {site.launchPos.x + 24.0f, site.launchPos.y - 4.0f},
                                       gnomeH_ * 0.35f, gnomeH_, +1.0f);
        pickNextBranchTarget();
        rope_.initLine(launchHandPos(), branchTarget_, 14, true, true, 1.04f);
        rope_.gravityPx = 280.0f;
        hookPos_ = branchTarget_;
    }

    Vec2 launchpadPoint() const noexcept { return launchPos_; }

    std::string id() const override { return "station_gnome_grappler"; }
    std::string category() const override { return "gnomes"; }
    float durationSec() const override { return 0.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float dt, float timeSec, float /*fade*/, const SceneMap&, WorldBlackboard& world, WorldSouvenirs&) override {
        Vec2 hand = launchHandPos();
        if (activeTokenId_ == 0) {
            // Grab a real ornament delivered by a Courier Gnome — or if launchpad is quiet
            // for >6s, pull a spare from the gnome's satchel so the tree never goes idle!
            idleSec_ += dt;
            if (auto* delivered = world.findTokenInStage(TokenStage::WAITING_AT_LAUNCHPAD, launchPos_, 110.0f)) {
                activeTokenId_ = delivered->id;
                delivered->stage = TokenStage::ZIPPING_TO_TREE;
                delivered->progress = 0.0f;
                phaseTime_ = 0.0f;
                idleSec_ = 0.0f;
                pickNextBranchTarget();
            } else if (idleSec_ > 6.5f && world.countInStage(TokenStage::HUNG_IN_TREE) < 16) {
                idleSec_ = 0.0f;
                WorldToken spare;
                spare.id = world.nextTokenId++;
                spare.kind = static_cast<TokenKind>(shotCount_ % 4);
                spare.stage = TokenStage::ZIPPING_TO_TREE;
                spare.pos = hand;
                spare.sizePx = std::clamp(gnomeH_ * 0.34f, 26.0f, 36.0f);
                activeTokenId_ = spare.id;
                world.tokens.push_back(spare);
                phaseTime_ = 0.0f;
                pickNextBranchTarget();
            }
            // Gently twirl grappling hook overhead while waiting for next delivery
            float ang = timeSec * 5.2f;
            hookPos_ = {hand.x + std::cos(ang) * 26.0f, hand.y - 26.0f + std::sin(ang) * 14.0f};
            rope_.setEndPin(0, hand, true);
            rope_.setEndPin(rope_.nodes.size() - 1, hookPos_, true);
        } else if (auto* tok = world.findTokenById(activeTokenId_)) {
            phaseTime_ += dt;
            if (phaseTime_ < 1.3f) {
                // Launch brass grappling hook along parabolic arc into the tree!
                float u = phaseTime_ / 1.3f;
                hookPos_ = lerp(hand, branchTarget_, u);
                hookPos_.y -= std::sin(u * kPi) * 90.0f;
                tok->pos = hand;
                rope_.setEndPin(0, hand, true);
                rope_.setEndPin(rope_.nodes.size() - 1, hookPos_, true);
            } else if (phaseTime_ < 4.8f) {
                // Zip THAT EXACT ornament up the Verlet rope onto the tree branch!
                hookPos_ = branchTarget_;
                rope_.setEndPin(0, hand, true);
                rope_.setEndPin(rope_.nodes.size() - 1, branchTarget_, true);
                float zt = (phaseTime_ - 1.3f) / 3.5f;
                float idxF = zt * static_cast<float>(rope_.nodes.size() - 1);
                size_t i0 = static_cast<size_t>(idxF);
                size_t i1 = std::min(i0 + 1, rope_.nodes.size() - 1);
                tok->pos = lerp(rope_.nodes[i0].pos, rope_.nodes[i1].pos, idxF - float(i0));
                tok->pos.y += 16.0f;
                tok->angle = std::sin(timeSec * 5.0f) * 0.16f;
            } else {
                // Clip ornament permanently into the tree canopy!
                tok->stage = TokenStage::HUNG_IN_TREE;
                tok->pos = {branchTarget_.x, branchTarget_.y + 16.0f};
                tok->ageSec = 0.0f;
                tok->maxAgeSec = 240.0f;
                world.emitSocialSpark(tok->pos, {1.0f, 0.92f, 0.45f, 1.0f});
                activeTokenId_ = 0;
            }
        } else {
            activeTokenId_ = 0;
        }

        rope_.step(dt, std::sin(timeSec * 0.9f) * 35.0f, 8);
        world.publishAgent(401, AgentRole::GNOME_GRAPPLER, launchPos_, {}, activeTokenId_ != 0);
    }

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&, const WorldBlackboard&) const override {
        bool faceRight = (branchTarget_.x >= launchPos_.x);
        Vec2 hand = launchHandPos();

        if (activeTokenId_ != 0) {
            std::vector<Vec2> pts;
            pts.reserve(rope_.nodes.size());
            for (const auto& n : rope_.nodes) pts.push_back(n.pos);
            FrameDrawList::pushPolylineRibbon(dl.fgRibbons, pts, 3.8f, {0.98f, 0.84f, 0.44f, fade});
        }

        GnomePose g1;
        g1.feetCenter = launchPos_;
        g1.heightPx = gnomeH_;
        g1.facingRight = faceRight;
        g1.hatStyle = 0;
        g1.tiltRad = std::sin(timeSec * 2.0f) * 0.05f;
        g1.aimHandTarget = lerp(hand, hookPos_, 0.30f);
        g1.alpha = fade;
        emitGnomePuppet(dl, g1);

        Vec2 hookDir = normalize(hookPos_ - hand);
        float hookAng = std::atan2(hookDir.y, hookDir.x) + kPi * 0.5f;
        dl.addSprite(hookPos_, {gnomeH_ * 0.50f, gnomeH_ * 0.50f}, hookAng, ATLAS_GNOMES, 3, 1, false, {1, 1, 1, fade}, 1.0f);
    }

private:
    Vec2 launchPos_{};
    Vec2 targetMin_{};
    Vec2 targetMax_{};
    float gnomeH_ = 96.0f;
    uint32_t activeTokenId_ = 0;
    float phaseTime_ = 0.0f;
    float idleSec_ = 6.0f; // Fire first shot swiftly on boot!
    int shotCount_ = 0;
    Vec2 branchTarget_{};
    Vec2 hookPos_{};
    VerletChain rope_;
    std::vector<std::string> reserved_;

    Vec2 launchHandPos() const noexcept {
        float dir = (branchTarget_.x >= launchPos_.x) ? 1.0f : -1.0f;
        return {launchPos_.x + dir * gnomeH_ * 0.28f, launchPos_.y - gnomeH_ * 0.50f};
    }

    void pickNextBranchTarget() noexcept {
        ++shotCount_;
        float rx = std::fmod(shotCount_ * 0.6180339f, 1.0f);
        float ry = std::fmod(shotCount_ * 0.3819660f + 0.18f, 1.0f);
        branchTarget_ = {
            targetMin_.x + rx * (targetMax_.x - targetMin_.x),
            targetMin_.y + ry * (targetMax_.y - targetMin_.y),
        };
    }
};

// =============================================================================
// Station 5: Aware Snowy Owl + Mischievous Gutter Squirrel (Cross-Aware!)
// - Squirrel scampers along the sloped gable eave, playfully nudging sliding
//   gifts faster down the roof — and darts back if it gets near the Snowy Owl!
// - Snowy Owl swivels its head to track the squirrel or nearest sliding gift!
// =============================================================================
class OwlAndSquirrelStation final : public Vignette {
public:
    OwlAndSquirrelStation(Vec2 owlPerch, const Polyline* eavePl, const std::string& featId, const SceneMap& map)
        : eave_{eavePl}
        , sizePx_{std::clamp(map.scalePxPerMeter * 0.78f, 74.0f, 114.0f)}
    {
        if (!featId.empty()) reserved_.push_back(featId);
        owlPos_ = {owlPerch.x - 16.0f, owlPerch.y + sizePx_ * 0.54f};
        while (map.isBlackout(owlPos_.x, owlPos_.y - sizePx_ * 0.42f) && owlPos_.y < map.height * 0.6f) {
            owlPos_.y += 10.0f;
        }
    }

    std::string id() const override { return "station_owl_and_squirrel"; }
    std::string category() const override { return "wildlife"; }
    float durationSec() const override { return 0.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float dt, float /*timeSec*/, float /*fade*/, const SceneMap&, WorldBlackboard& world, WorldSouvenirs&) override {
        // 1. Squirrel scampering along sloped roof eave with opportunistic token nudging & owl shyness!
        if (eave_) {
            sqT_ += sqDir_ * 0.19f * dt;
            if (sqT_ > 0.88f) { sqT_ = 0.88f; sqDir_ = -1.0f; }
            if (sqT_ < 0.12f) { sqT_ = 0.12f; sqDir_ = +1.0f; }
            Vec2 sp = eave_->sample(sqT_);
            sqPos_ = {sp.x, sp.y + sizePx_ * 0.26f};

            // Shy micro-reaction: if squirrel gets within 135px of Snowy Owl, turn around playfully!
            if (length(sqPos_ - owlPos_) < 135.0f && (owlPos_.x - sqPos_.x) * sqDir_ > 0.0f) {
                sqDir_ = -sqDir_;
                world.emitSocialSpark(sqPos_, {0.82f, 0.92f, 1.0f, 1.0f});
            }
            // Mischievous micro-reaction: bat any sliding roof token within 52px slightly faster!
            for (auto& t : world.tokens) {
                if (t.stage == TokenStage::SLIDING_ON_EAVE && !t.nudgedBySquirrel && length(t.pos - sqPos_) < 54.0f) {
                    t.nudgedBySquirrel = true;
                    world.emitSocialSpark(t.pos, {1.0f, 0.86f, 0.42f, 1.0f});
                }
            }
            world.publishAgent(502, AgentRole::SQUIRREL, sqPos_);
        }

        // 2. Snowy Owl head gaze tracking nearest moving token or squirrel!
        Vec2 target{};
        float d = 0.0f;
        if (world.findNearestInterest(501, owlPos_, 340.0f, target, d)) {
            float want = std::clamp((target.x - owlPos_.x) * 0.0010f, -0.22f, 0.22f);
            owlGaze_ += (want - owlGaze_) * std::min(1.0f, dt * 3.5f);
        }
        world.publishAgent(501, AgentRole::OWL, owlPos_);
    }

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&, const WorldBlackboard&) const override {
        float blinkCycle = std::fmod(timeSec, 4.6f);
        bool blinking = (blinkCycle > 4.25f && blinkCycle < 4.48f);
        float breathe = 1.0f + std::sin(timeSec * 1.9f) * 0.025f;
        FrameDrawList::pushPolylineRibbon(
            dl.bgRibbons,
            {{owlPos_.x - sizePx_ * 0.46f, owlPos_.y + 4.0f}, {owlPos_.x + sizePx_ * 0.46f, owlPos_.y + 2.0f}},
            5.0f, {0.58f, 0.42f, 0.28f, fade});
        dl.addSprite({owlPos_.x, owlPos_.y - sizePx_ * 0.42f},
                     {sizePx_ * breathe, sizePx_ * breathe},
                     owlGaze_, ATLAS_WILDLIFE, blinking ? 1 : 0, 0, false, {1, 1, 1, fade}, 0.92f);

        if (eave_) {
            Vec2 tang = eave_->tangent(sqT_);
            float slopeAng = std::atan2(tang.y, tang.x);
            float hop = std::fabs(std::sin(timeSec * 8.5f)) * 4.5f;
            dl.addSprite({sqPos_.x, sqPos_.y - hop},
                         {sizePx_ * 0.72f, sizePx_ * 0.72f},
                         slopeAng * 0.75f, ATLAS_WILDLIFE, 3, 0, sqDir_ < 0.0f, {1, 1, 1, fade}, 0.95f);
        }
    }

private:
    const Polyline* eave_ = nullptr;
    Vec2 owlPos_{};
    Vec2 sqPos_{};
    float sizePx_ = 88.0f;
    float sqT_ = 0.35f;
    float sqDir_ = 1.0f;
    float owlGaze_ = 0.0f;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Station 6: Glowing Windowsill Menorah + Aware Red Cardinal
// Cardinal hops excitedly with tiny sparkle motes whenever a present lowers
// past on the nearby elf pulley!
// =============================================================================
class SillMenorahAndCardinalsStation final : public Vignette {
public:
    SillMenorahAndCardinalsStation(const Polyline& sill, const SceneMap& map)
        : unit_{std::clamp(map.scalePxPerMeter * 0.66f, 64.0f, 94.0f)}
    {
        reserved_.push_back(sill.id);
        Vec2 mid = sill.sample(0.5f);
        shelfPos_ = {mid.x, mid.y + unit_ * 0.88f};
        birdPos_ = findLitBodyAnchor(map, {sill.points.back().x + unit_ * 0.32f, sill.points.back().y},
                                     unit_ * 0.30f, unit_ * 0.65f, +1.0f);
    }

    std::string id() const override { return "station_sill_menorah_cardinal"; }
    std::string category() const override { return "inclusive_traditions"; }
    float durationSec() const override { return 0.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float dt, float /*timeSec*/, float /*fade*/, const SceneMap&, WorldBlackboard& world, WorldSouvenirs&) override {
        Vec2 near{};
        float dist = 0.0f;
        bool isAg = false;
        bool excited = world.findNearestInterest(601, birdPos_, 210.0f, near, dist, &isAg) && !isAg;
        float want = excited ? 1.0f : 0.0f;
        excitement_ += (want - excitement_) * std::min(1.0f, dt * 5.0f);
        birdFaceRight_ = excited ? (near.x >= birdPos_.x) : false;
        world.publishAgent(601, AgentRole::CARDINAL, birdPos_);
    }

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&, const WorldBlackboard&) const override {
        Vec2 menPos{shelfPos_.x, shelfPos_.y - unit_ * 0.36f};
        float flicker = 0.86f + 0.14f * std::sin(timeSec * 9.5f);
        dl.addParticle({menPos.x, menPos.y - unit_ * 0.24f}, unit_ * 0.72f * flicker,
                       {1.0f, 0.78f, 0.28f, fade * 0.48f}, 1.0f);
        dl.addSprite(menPos, {unit_ * 1.05f, unit_ * 1.05f}, 0.0f, ATLAS_PROPS, 0, 2, false, {1, 1, 1, fade}, 1.0f);

        float hopSpeed = 2.2f + excitement_ * 6.5f;
        float hopAmp = 4.5f + excitement_ * 8.0f;
        float hop = std::fabs(std::sin(timeSec * hopSpeed)) * hopAmp;
        dl.addSprite({birdPos_.x, birdPos_.y - unit_ * 0.30f - hop},
                     {unit_ * 0.78f, unit_ * 0.78f}, -0.05f, ATLAS_WILDLIFE, 2, 0, !birdFaceRight_, {1, 1, 1, fade}, 0.95f);
    }

private:
    Vec2 shelfPos_{};
    Vec2 birdPos_{};
    float unit_ = 74.0f;
    float excitement_ = 0.0f;
    bool birdFaceRight_ = false;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Flagship Winter / Holiday Theme Implementation (--theme christmas)
// =============================================================================
class ChristmasTheme final : public HolidayTheme {
public:
    std::string name() const override { return "christmas"; }

    void initAmbient(const SceneMap& map, WorldBlackboard& world, WorldSouvenirs& souv) override {
        flakes_.resize(540);
        for (size_t i = 0; i < flakes_.size(); ++i) {
            uint32_t h1 = static_cast<uint32_t>(i * 2654435761u);
            uint32_t h2 = static_cast<uint32_t>((i + 17) * 2246822519u);
            flakes_[i].pos = {
                static_cast<float>(h1 % static_cast<uint32_t>(map.width)),
                static_cast<float>(h2 % static_cast<uint32_t>(map.height)),
            };
            flakes_[i].speedY = 26.0f + static_cast<float>(h1 % 42u);
            flakes_[i].radius = 2.6f + static_cast<float>(h2 % 38u) * 0.11f;
            flakes_[i].phase = static_cast<float>(h1 % 628u) * 0.01f;
        }

        fairyStrands_.clear();
        for (const auto& pl : map.polylines) {
            if (pl.type == "roof_eave" || pl.type == "gutter" || pl.type == "porch_rail") {
                int bulbs = std::clamp(static_cast<int>(pl.lengthPx / 32.0f), 4, 38);
                VerletChain strand;
                Vec2 a = {pl.points.front().x, pl.points.front().y + 10.0f};
                Vec2 b = {pl.points.back().x, pl.points.back().y + 10.0f};
                strand.initLine(a, b, bulbs, true, true, 1.032f);
                strand.gravityPx = 180.0f;
                for (int k = 0; k < 25; ++k) strand.step(0.016f, 0.0f, 10);
                fairyStrands_.push_back(std::move(strand));
            }
        }

        // Seed initial swaying ornaments on detected trees + golden star topper
        auto trees = map.findRegions("tree");
        for (const auto* t : trees) {
            for (int k = 0; k < 4; ++k) {
                float fx = 0.24f + 0.52f * std::fmod((k + 1) * 0.618f, 1.0f);
                float fy = 0.22f + 0.56f * (k / 4.0f);
                Vec2 p{t->bboxX + t->bboxW * fx, t->bboxY + t->bboxH * fy};
                if (!map.isBlackout(p.x, p.y)) {
                    WorldToken o;
                    o.id = world.nextTokenId++;
                    o.kind = static_cast<TokenKind>(k % 4);
                    o.stage = TokenStage::HUNG_IN_TREE;
                    o.pos = p;
                    o.sizePx = 30.0f;
                    o.ageSec = 5.0f;
                    o.maxAgeSec = 280.0f;
                    world.tokens.push_back(o);
                }
            }
            if (t->hasCrown && t->bboxY > 120.0f) {
                souv.treeStarPlaced = true;
                souv.treeStarPos = {t->crownPt.x, t->crownPt.y + 22.0f};
            }
        }
    }

    void updateAmbient(float dt, float timeSec, const SceneMap& map, WorldBlackboard&, WorldSouvenirs&) override {
        const float w = static_cast<float>(map.width);
        const float h = static_cast<float>(map.height);

        #pragma omp parallel for schedule(static) num_threads(4)
        for (int i = 0; i < static_cast<int>(flakes_.size()); ++i) {
            auto& f = flakes_[static_cast<size_t>(i)];
            f.pos.y += f.speedY * dt;
            f.pos.x += std::sin(timeSec * 0.75f + f.phase) * 18.0f * dt;
            if (f.pos.y > h) f.pos.y -= h;
            if (f.pos.x < 0.0f) f.pos.x += w;
            if (f.pos.x >= w) f.pos.x -= w;
        }
    }

    void drawAmbient(FrameDrawList& dl, float timeSec, const SceneMap& map,
                     const WorldBlackboard&, const WorldSouvenirs& souv) const override {
        for (const auto& pl : map.polylines) {
            if (pl.type == "roof_eave" || pl.type == "eave_return" || pl.type == "chimney_shoulder") {
                Polyline shifted = pl;
                for (auto& pt : shifted.points) pt.y += 7.0f;
                dl.addSnowPillow(shifted, 13.0f);
            } else if (pl.type == "window_sill" || pl.type == "porch_rail" || pl.type == "retaining_wall") {
                dl.addSnowPillow(pl, 10.0f);
            }

            if (pl.type == "roof_eave" || pl.type == "gutter" || pl.type == "eave_return" || pl.type == "window_sill") {
                float spacing = (pl.type == "window_sill") ? 24.0f : 30.0f;
                int count = std::clamp(static_cast<int>(pl.lengthPx / spacing), 2, 30);
                for (int i = 1; i < count; ++i) {
                    float u = static_cast<float>(i) / static_cast<float>(count);
                    Vec2 pt = pl.sample(u);
                    float len = (pl.type == "window_sill" ? 20.0f : 32.0f) *
                                (0.55f + 0.45f * std::sin(i * 2.37f + pl.lengthPx));
                    float glint = 0.80f + 0.20f * std::sin(timeSec * 2.4f + i * 1.7f);
                    dl.addGravityIcicle({pt.x, pt.y + 6.0f}, 4.2f, len,
                                        {0.72f * glint, 0.92f * glint, 1.0f, 0.86f});
                }
            }
        }

        const Color4 bulbPalette[4] = {
            {1.00f, 0.82f, 0.34f, 0.98f},
            {1.00f, 0.32f, 0.28f, 0.96f},
            {0.34f, 0.96f, 0.48f, 0.96f},
            {0.42f, 0.80f, 1.00f, 0.96f},
        };
        for (size_t s = 0; s < fairyStrands_.size(); ++s) {
            const auto& strand = fairyStrands_[s];
            std::vector<Vec2> wirePts;
            wirePts.reserve(strand.nodes.size());
            for (const auto& n : strand.nodes) wirePts.push_back(n.pos);
            FrameDrawList::pushPolylineRibbon(dl.bgRibbons, wirePts, 2.0f, {0.22f, 0.44f, 0.24f, 0.90f});
            for (size_t i = 1; i + 1 < strand.nodes.size(); ++i) {
                float tw = 0.78f + 0.22f * std::sin(timeSec * 2.1f + static_cast<float>(i * 1.3f + s * 2.0f));
                Color4 c = bulbPalette[(i + s) % 4];
                c.a *= tw;
                dl.addParticle({strand.nodes[i].pos.x, strand.nodes[i].pos.y + 4.0f}, 15.0f * tw, c, 1.0f);
            }
        }

        if (souv.treeStarPlaced) {
            float pulse = 0.92f + 0.08f * std::sin(timeSec * 2.5f);
            dl.addParticle(souv.treeStarPos, 48.0f * pulse, {1.0f, 0.88f, 0.35f, 0.65f}, 1.0f);
            dl.addSprite(souv.treeStarPos, {54.0f * pulse, 54.0f * pulse},
                         std::sin(timeSec * 0.9f) * 0.08f, ATLAS_PROPS, 2, 1, false, {1, 1, 1, 1}, 1.0f);
        }

        for (const auto& f : flakes_) {
            dl.addParticle(f.pos, f.radius, {0.92f, 0.96f, 1.0f, 0.78f}, 0.0f);
        }
    }

    std::vector<std::unique_ptr<Vignette>> createAvailableVignettes(const SceneMap& map) const override {
        std::vector<std::unique_ptr<Vignette>> list;

        // Resolve the retaining wall / ground highway first so all stations wire cleanly together!
        auto retWalls = map.findPolylines("retaining_wall");
        auto grounds = map.findPolylines("ground_edge");
        const Polyline* highway = !retWalls.empty() ? retWalls.front() : (!grounds.empty() ? grounds.front() : nullptr);

        // 1. Tree Grappling-Hook Station
        Vec2 launchpadPt = highway ? highway->sample(0.22f) : Vec2{300.0f, map.height * 0.8f};
        if (!map.treeLaunchSites.empty()) {
            const TreeLaunchSite* bestTree = &map.treeLaunchSites.front();
            float bestY = -1.0f;
            for (const auto& tls : map.treeLaunchSites) {
                if (tls.targetMax.y > bestY) { bestY = tls.targetMax.y; bestTree = &tls; }
            }
            auto grappler = std::make_unique<GnomeGrapplerStation>(*bestTree, map);
            launchpadPt = grappler->launchpadPoint();
            list.push_back(std::move(grappler));
        }

        // 2. Multi-Story Elf Relay Station
        Vec2 eaveCatchPt{map.width * 0.5f, map.height * 0.25f};
        Vec2 dropoffPt = highway ? highway->sample(0.55f) : Vec2{map.width * 0.5f, map.height * 0.8f};
        const Polyline* slideEave = nullptr;
        if (!map.eaveAboveWindows.empty()) {
            const EaveAboveWindowLink* bestLink = &map.eaveAboveWindows.front();
            const Polyline* lowerSill = nullptr;
            for (const auto& lnk : map.eaveAboveWindows) {
                for (const auto& sp : map.stackedWindowPairs) {
                    if (sp.upperSillId == lnk.sillId) {
                        bestLink = &lnk;
                        lowerSill = map.getPolylineById(sp.lowerSillId);
                        break;
                    }
                }
                if (lowerSill) break;
            }
            slideEave = map.getPolylineById(bestLink->eaveId);
            const Polyline* upperSill = map.getPolylineById(bestLink->sillId);
            // Project lower sill X cleanly down onto the retaining wall / ground highway for courier pickup!
            float dropX = lowerSill ? lowerSill->points.back().x + 28.0f : bestLink->eaveX;
            float dropY = highway ? highway->sample(0.55f).y : map.height * 0.8f;
            if (highway) highway->sampleAtX(dropX, dropY);
            dropoffPt = {dropX, dropY - 14.0f};

            auto relay = std::make_unique<ElfRelayStation>(*bestLink, slideEave, upperSill, lowerSill, dropoffPt, map);
            eaveCatchPt = relay->eaveCatchPoint();
            list.push_back(std::move(relay));
        }

        // 3. Santa Chimney Dispenser Station (feeds tokens directly into the sloped eave -> Elf Relay!)
        auto chimAnchors = map.findAnchors("chimney_top");
        auto gableAnchors = map.findAnchors("gable_peak");
        if (!chimAnchors.empty()) {
            list.push_back(std::make_unique<SantaDispenserStation>(
                chimAnchors.front()->pos, slideEave, eaveCatchPt, chimAnchors.front()->parentId, map));
        } else if (!gableAnchors.empty()) {
            list.push_back(std::make_unique<SantaDispenserStation>(
                gableAnchors.front()->pos, slideEave, eaveCatchPt, "gable_peak", map));
        }

        // 4. Retaining-Wall Courier Highway + Aware Snowman, Fox, Dreidel & Nutcracker
        if (highway) {
            list.push_back(std::make_unique<RetainingWallCommunityStation>(*highway, dropoffPt, launchpadPt, map));
        }

        // 5. Aware Snowy Owl + Mischievous Gutter Squirrel
        auto returns = map.findPolylines("eave_return");
        auto shoulders = map.findPolylines("chimney_shoulder");
        auto eaves = map.findPolylines("roof_eave");
        const Polyline* sqEave = !eaves.empty() ? eaves.back() : nullptr;
        if (!returns.empty()) {
            list.push_back(std::make_unique<OwlAndSquirrelStation>(
                returns.back()->sample(0.5f), sqEave, returns.back()->id, map));
        } else if (!shoulders.empty()) {
            list.push_back(std::make_unique<OwlAndSquirrelStation>(
                shoulders.front()->sample(0.5f), sqEave, shoulders.front()->id, map));
        }

        // 6. Glowing Menorah + Aware Red Cardinal beneath remaining Windowsill (arched window!)
        auto sills = map.findPolylines("window_sill");
        for (const auto* s : sills) {
            list.push_back(std::make_unique<SillMenorahAndCardinalsStation>(*s, map));
        }

        return list;
    }

private:
    struct Snowflake {
        Vec2 pos{};
        float speedY = 36.0f;
        float radius = 3.0f;
        float phase = 0.0f;
    };
    std::vector<Snowflake> flakes_;
    std::vector<VerletChain> fairyStrands_;
};

} // namespace lm::christmas
