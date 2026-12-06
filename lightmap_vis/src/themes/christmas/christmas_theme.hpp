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

// Helper: nudge a character anchor horizontally onto solid illuminated wall/surface
// so characters standing on sills or under eaves NEVER get clipped by #000000 window glass or sky_void!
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
// Vignette #1: Elf Roof-Edge Present Relay
// - Positions the dangling roof elf along the illuminated siding column right
//   beside the upper window (so the elf & presents NEVER get clipped by the
//   #000000 window glass!), handing wrapped gifts down to an elf perched on the
//   outer window sill/trim — and relaying to the lower stacked window sill!
// =============================================================================
class ElfEavePresentPassVignette final : public Vignette {
public:
    ElfEavePresentPassVignette(const EaveAboveWindowLink& link,
                               const Polyline* eavePl,
                               const Polyline* upperSill,
                               const Polyline* lowerSill,
                               const SceneMap& map)
        : elfH_{std::clamp(map.scalePxPerMeter * 0.88f, 88.0f, 138.0f)}
    {
        reserved_.push_back(link.sillId);
        if (lowerSill) reserved_.push_back(lowerSill->id);

        // Anchor right beside the outer edge of the upper sill on solid illuminated siding!
        Vec2 sillRight = upperSill ? upperSill->points.back() : Vec2{link.eaveX + 80.0f, link.eaveY + link.dropPx};
        Vec2 sillLeft = upperSill ? upperSill->points.front() : Vec2{link.eaveX - 80.0f, link.eaveY + link.dropPx};

        // Pick whichever side of the window has wider clear siding (e.g., between window and chimney)
        Vec2 candR = findLitBodyAnchor(map, {sillRight.x + elfH_ * 0.18f, sillRight.y}, elfH_ * 0.28f, elfH_ * 0.92f, +1.0f);
        Vec2 candL = findLitBodyAnchor(map, {sillLeft.x - elfH_ * 0.18f, sillLeft.y}, elfH_ * 0.28f, elfH_ * 0.92f, -1.0f);
        float distR = length(candR - sillRight);
        float distL = length(candL - sillLeft);
        upperPerch_ = (distR <= distL) ? candR : candL;
        sideSign_ = (distR <= distL) ? 1.0f : -1.0f;

        // Place eave anchor directly above `upperPerch_.x` along the sloped/flat roof eave!
        float ey = link.eaveY;
        if (eavePl && eavePl->sampleAtX(upperPerch_.x, ey)) {
            eaveAnchor_ = {upperPerch_.x, ey + 14.0f};
        } else {
            eaveAnchor_ = {upperPerch_.x, link.eaveY + 14.0f};
        }

        if (lowerSill) {
            hasLower_ = true;
            Vec2 lRef = (sideSign_ > 0.0f) ? lowerSill->points.back() : lowerSill->points.front();
            lowerPerch_ = findLitBodyAnchor(map, {lRef.x + sideSign_ * elfH_ * 0.20f, lRef.y},
                                            elfH_ * 0.28f, elfH_ * 0.92f, sideSign_);
        }

        // Verlet rope hanging straight down in gravity (+Y) from the sloped eave,
        // sized so the dangling elf hangs cleanly ABOVE the catcher elf without overlap!
        float gap = std::max(80.0f, upperPerch_.y - eaveAnchor_.y);
        float ropeLen = std::clamp(gap - elfH_ * 2.05f, 24.0f, gap * 0.38f);
        rope_.initLine({eaveAnchor_.x + sideSign_ * 14.0f, eaveAnchor_.y},
                       {eaveAnchor_.x + sideSign_ * 14.0f, eaveAnchor_.y + ropeLen}, 8, true, false, 1.0f);
        rope_.gravityPx = 420.0f;
        rope_.damping = 0.975f;
    }

    std::string id() const override { return "elf_eave_present_pass"; }
    std::string category() const override { return "elves"; }
    float durationSec() const override { return 95.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float dt, float timeSec, float /*fade*/, const SceneMap&, WorldSouvenirs&) override {
        cycle_ += dt;
        float wind = std::sin(timeSec * 1.15f) * 65.0f;
        rope_.setEndPin(0, {eaveAnchor_.x + sideSign_ * 14.0f, eaveAnchor_.y}, true);
        rope_.step(dt, wind, 10);
    }

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&) const override {
        // 1. Verlet harness rope hanging straight down in gravity from the eave
        std::vector<Vec2> ropePts;
        ropePts.reserve(rope_.nodes.size());
        for (const auto& n : rope_.nodes) ropePts.push_back(n.pos);
        FrameDrawList::pushPolylineRibbon(dl.fgRibbons, ropePts, 3.8f, {0.96f, 0.80f, 0.44f, fade});

        Vec2 hangTip = rope_.nodes.back().pos;
        Vec2 upperHip{upperPerch_.x - sideSign_ * 8.0f, upperPerch_.y - elfH_ * 0.40f};

        // 2. Dangling roof elf (upside-down hanging straight in gravity, cleanly above catcher!)
        float sway = std::sin(timeSec * 1.15f) * 0.10f;
        Vec2 dangHip{hangTip.x + std::sin(sway) * elfH_ * 0.22f, hangTip.y + elfH_ * 0.34f};
        Vec2 passHand{
            std::lerp(dangHip.x, upperHip.x, 0.48f),
            std::lerp(dangHip.y + elfH_ * 0.42f, upperHip.y - elfH_ * 0.36f, 0.5f) + std::sin(timeSec * 2.0f) * 4.0f
        };

        ElfPose dangler;
        dangler.hip = dangHip;
        dangler.bodyAngle = kPi + sway;
        dangler.heightPx = elfH_;
        dangler.facingRight = (sideSign_ < 0.0f);
        dangler.redTunic = false;
        dangler.leftFootTarget = {hangTip.x - elfH_ * 0.09f, hangTip.y};
        dangler.rightFootTarget = {hangTip.x + elfH_ * 0.09f, hangTip.y};
        dangler.leftHandTarget = {passHand.x - elfH_ * 0.13f, passHand.y};
        dangler.rightHandTarget = {passHand.x + elfH_ * 0.13f, passHand.y};
        dangler.headTilt = std::sin(timeSec * 1.7f) * 0.09f;
        dangler.alpha = fade;
        emitElfPuppet(dl, dangler);

        // 3. Upper windowsill/trim elf balancing & reaching up to catch the present!
        ElfPose catcher;
        catcher.hip = upperHip;
        catcher.bodyAngle = std::sin(timeSec * 2.2f) * 0.05f;
        catcher.heightPx = elfH_;
        catcher.facingRight = (sideSign_ < 0.0f);
        catcher.redTunic = true;
        catcher.leftFootTarget = {upperPerch_.x - elfH_ * 0.16f, upperPerch_.y};
        catcher.rightFootTarget = {upperPerch_.x + elfH_ * 0.16f, upperPerch_.y};
        catcher.leftHandTarget = {passHand.x - elfH_ * 0.13f, passHand.y + 8.0f};
        catcher.rightHandTarget = {passHand.x + elfH_ * 0.13f, passHand.y + 8.0f};
        catcher.headTilt = -0.15f;
        catcher.alpha = fade;
        emitElfPuppet(dl, catcher);

        // 4. Oversized glowing wrapped present passed between the elves!
        dl.addParticle(passHand, elfH_ * 0.45f, {1.0f, 0.86f, 0.42f, fade * 0.35f}, 1.0f);
        dl.addSprite(passHand, {elfH_ * 0.48f, elfH_ * 0.48f}, std::sin(timeSec * 2.1f) * 0.10f,
                     ATLAS_PROPS, 0, 1, false, {1, 1, 1, fade}, 0.95f);

        // 5. Multi-story stacked-window relay down to the lower windowsill elf!
        if (hasLower_) {
            Vec2 lowerHip{lowerPerch_.x, lowerPerch_.y - elfH_ * 0.42f};
            float dropT = std::fmod(cycle_ * 0.22f + 0.35f, 1.0f);
            Vec2 relayGift = lerp({upperPerch_.x, upperPerch_.y + 10.0f},
                                  {lowerHip.x, lowerHip.y - elfH_ * 0.34f},
                                  0.25f + 0.55f * std::sin(dropT * kPi));
            FrameDrawList::pushPolylineRibbon(
                dl.fgRibbons,
                {{upperPerch_.x, upperPerch_.y + 4.0f}, relayGift},
                2.8f, {1.0f, 0.86f, 0.36f, fade * 0.9f});
            dl.addSprite(relayGift, {elfH_ * 0.44f, elfH_ * 0.44f}, std::sin(timeSec * 2.8f) * 0.12f,
                         ATLAS_PROPS, 1, 1, false, {1, 1, 1, fade}, 0.95f);

            ElfPose lowerElf;
            lowerElf.hip = lowerHip;
            lowerElf.bodyAngle = std::sin(timeSec * 1.6f) * 0.05f;
            lowerElf.heightPx = elfH_;
            lowerElf.facingRight = (sideSign_ < 0.0f);
            lowerElf.redTunic = false;
            lowerElf.leftFootTarget = {lowerPerch_.x - elfH_ * 0.16f, lowerPerch_.y};
            lowerElf.rightFootTarget = {lowerPerch_.x + elfH_ * 0.16f, lowerPerch_.y};
            lowerElf.leftHandTarget = {relayGift.x - elfH_ * 0.14f, relayGift.y + 12.0f};
            lowerElf.rightHandTarget = {relayGift.x + elfH_ * 0.14f, relayGift.y + 12.0f};
            lowerElf.alpha = fade;
            emitElfPuppet(dl, lowerElf);
        }
    }

private:
    Vec2 eaveAnchor_{};
    Vec2 upperPerch_{};
    bool hasLower_ = false;
    Vec2 lowerPerch_{};
    float sideSign_ = 1.0f;
    float elfH_ = 104.0f;
    float cycle_ = 0.0f;
    VerletChain rope_;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Vignette #11: Garden Gnomes Firing Grappling Hooks to Hang Ornaments on Trees!
// =============================================================================
class GnomeGrapplingOrnamentsVignette final : public Vignette {
public:
    GnomeGrapplingOrnamentsVignette(const TreeLaunchSite& site, const SceneMap& map)
        : targetMin_{site.targetMin}
        , targetMax_{site.targetMax}
        , gnomeH_{std::clamp(map.scalePxPerMeter * 0.82f, 84.0f, 124.0f)}
    {
        reserved_.push_back(site.treeId);
        // Position gnomes cleanly on solid illuminated retaining wall/ground beside the tree
        launchPos_ = findLitBodyAnchor(map, {site.launchPos.x + 28.0f, site.launchPos.y - 4.0f},
                                       gnomeH_ * 0.35f, gnomeH_, +1.0f);
        pickNextBranchTarget();
        rope_.initLine(launchHandPos(), branchTarget_, 14, true, true, 1.04f);
        rope_.gravityPx = 280.0f;
    }

    std::string id() const override { return "gnome_grappling_ornaments"; }
    std::string category() const override { return "gnomes"; }
    float durationSec() const override { return 105.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float dt, float timeSec, float /*fade*/, const SceneMap&, WorldSouvenirs& souv) override {
        beatTime_ += dt;
        if (beatTime_ >= 10.0f) {
            beatTime_ -= 10.0f;
            pickNextBranchTarget();
            depositedThisBeat_ = false;
        }

        Vec2 hand = launchHandPos();
        if (beatTime_ >= 1.5f && beatTime_ < 3.0f) {
            float u = (beatTime_ - 1.5f) / 1.5f;
            hookPos_ = lerp(hand, branchTarget_, u);
            hookPos_.y -= std::sin(u * kPi) * 95.0f;
            rope_.setEndPin(0, hand, true);
            rope_.setEndPin(rope_.nodes.size() - 1, hookPos_, true);
        } else if (beatTime_ >= 3.0f && beatTime_ < 8.5f) {
            hookPos_ = branchTarget_;
            rope_.setEndPin(0, hand, true);
            rope_.setEndPin(rope_.nodes.size() - 1, branchTarget_, true);
            if (beatTime_ >= 7.2f && !depositedThisBeat_) {
                depositedThisBeat_ = true;
                if (souv.ornaments.size() < 28) {
                    souv.ornaments.push_back({
                        {branchTarget_.x, branchTarget_.y + 18.0f},
                        ornamentColor_ % 4,
                        0.0f,
                        260.0f,
                        timeSec,
                        std::clamp(gnomeH_ * 0.34f, 26.0f, 38.0f),
                    });
                }
            }
        } else {
            float ang = timeSec * 7.5f;
            hookPos_ = {hand.x + std::cos(ang) * 32.0f, hand.y - 28.0f + std::sin(ang) * 18.0f};
            rope_.setEndPin(0, hand, true);
            rope_.setEndPin(rope_.nodes.size() - 1, hookPos_, true);
        }
        rope_.step(dt, std::sin(timeSec * 0.9f) * 35.0f, 8);
    }

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&) const override {
        bool faceRight = (branchTarget_.x >= launchPos_.x);
        Vec2 hand = launchHandPos();

        // 1. Bright brass-gold Verlet grappling rope arcing into the tree!
        if (beatTime_ >= 1.4f && beatTime_ < 8.5f) {
            std::vector<Vec2> pts;
            pts.reserve(rope_.nodes.size());
            for (const auto& n : rope_.nodes) pts.push_back(n.pos);
            FrameDrawList::pushPolylineRibbon(dl.fgRibbons, pts, 3.8f, {0.98f, 0.84f, 0.44f, fade});
        }

        // 2. Primary Red-Hat Gnome launching/holding the grappling line
        GnomePose g1;
        g1.feetCenter = launchPos_;
        g1.heightPx = gnomeH_;
        g1.facingRight = faceRight;
        g1.hatStyle = 0;
        g1.tiltRad = std::sin(timeSec * 2.0f) * 0.05f;
        g1.aimHandTarget = lerp(hand, hookPos_, 0.28f);
        g1.alpha = fade;
        emitGnomePuppet(dl, g1);

        // 3. Helper Emerald-Hat Gnome holding spare shiny ornament
        GnomePose g2;
        g2.feetCenter = {launchPos_.x + (faceRight ? -gnomeH_ * 0.68f : gnomeH_ * 0.68f), launchPos_.y};
        g2.heightPx = gnomeH_ * 0.92f;
        g2.facingRight = faceRight;
        g2.hatStyle = 1;
        g2.tiltRad = std::sin(timeSec * 1.6f + 1.1f) * 0.06f;
        g2.aimHandTarget = {g2.feetCenter.x + (faceRight ? 24.0f : -24.0f), g2.feetCenter.y - gnomeH_ * 0.45f};
        g2.alpha = fade;
        emitGnomePuppet(dl, g2);
        dl.addSprite(g2.aimHandTarget, {gnomeH_ * 0.34f, gnomeH_ * 0.34f}, 0.0f,
                     ATLAS_PROPS, (ornamentColor_ + 1) % 4, 0, false, {1, 1, 1, fade}, 0.95f);

        // 4. Brass Grappling Hook latched in the tree canopy
        Vec2 hookDir = normalize(hookPos_ - hand);
        float hookAng = std::atan2(hookDir.y, hookDir.x) + kPi * 0.5f;
        dl.addSprite(hookPos_, {gnomeH_ * 0.52f, gnomeH_ * 0.52f}, hookAng, ATLAS_GNOMES, 3, 1, false, {1, 1, 1, fade}, 1.0f);

        // 5. Glowing glossy ornament zipping up the Verlet rope!
        if (beatTime_ >= 3.0f && beatTime_ < 7.2f) {
            float zt = (beatTime_ - 3.0f) / 4.2f;
            float idxF = zt * static_cast<float>(rope_.nodes.size() - 1);
            size_t i0 = static_cast<size_t>(idxF);
            size_t i1 = std::min(i0 + 1, rope_.nodes.size() - 1);
            Vec2 oPos = lerp(rope_.nodes[i0].pos, rope_.nodes[i1].pos, idxF - float(i0));
            oPos.y += 18.0f;
            dl.addParticle(oPos, 28.0f, {1.0f, 0.90f, 0.48f, fade * 0.55f}, 1.0f);
            dl.addSprite(oPos, {gnomeH_ * 0.44f, gnomeH_ * 0.44f}, std::sin(timeSec * 5.0f) * 0.16f,
                         ATLAS_PROPS, ornamentColor_ % 4, 0, false, {1, 1, 1, fade}, 1.0f);
        }
    }

private:
    Vec2 launchPos_{};
    Vec2 targetMin_{};
    Vec2 targetMax_{};
    float gnomeH_ = 96.0f;
    float beatTime_ = 4.4f;
    int ornamentColor_ = 0;
    bool depositedThisBeat_ = false;
    Vec2 branchTarget_{};
    Vec2 hookPos_{};
    VerletChain rope_;
    std::vector<std::string> reserved_;

    Vec2 launchHandPos() const noexcept {
        float dir = (branchTarget_.x >= launchPos_.x) ? 1.0f : -1.0f;
        return {launchPos_.x + dir * gnomeH_ * 0.28f, launchPos_.y - gnomeH_ * 0.50f};
    }

    void pickNextBranchTarget() noexcept {
        ++ornamentColor_;
        float rx = std::fmod(ornamentColor_ * 0.6180339f, 1.0f);
        float ry = std::fmod(ornamentColor_ * 0.3819660f + 0.18f, 1.0f);
        branchTarget_ = {
            targetMin_.x + rx * (targetMax_.x - targetMin_.x),
            targetMin_.y + ry * (targetMax_.y - targetMin_.y),
        };
    }
};

// =============================================================================
// Vignette #20: Blinking Snowy Owl Sentry (nestled on solid wall beneath eave)
// =============================================================================
class SnowyOwlVignette final : public Vignette {
public:
    SnowyOwlVignette(Vec2 perch, const std::string& featId, const SceneMap& map)
        : sizePx_{std::clamp(map.scalePxPerMeter * 0.78f, 76.0f, 118.0f)}
    {
        if (!featId.empty()) reserved_.push_back(featId);
        // Position the owl cleanly on the solid wall directly below the eave return
        // (so its head never extends upward into sky_void!)
        perch_ = {perch.x - 18.0f, perch.y + sizePx_ * 0.54f};
        while (map.isBlackout(perch_.x, perch_.y - sizePx_ * 0.42f) && perch_.y < map.height * 0.6f) {
            perch_.y += 10.0f;
        }
    }

    std::string id() const override { return "wildlife_snowy_owl"; }
    std::string category() const override { return "wildlife"; }
    float durationSec() const override { return 85.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float, float, float, const SceneMap&, WorldSouvenirs&) override {}

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&) const override {
        float blinkCycle = std::fmod(timeSec, 4.6f);
        bool blinking = (blinkCycle > 4.25f && blinkCycle < 4.48f);
        float breathe = 1.0f + std::sin(timeSec * 1.9f) * 0.025f;
        float headBob = std::sin(timeSec * 0.85f) * 0.06f;
        // Cozy miniature snow-covered branch perch on the siding
        FrameDrawList::pushPolylineRibbon(
            dl.bgRibbons,
            {{perch_.x - sizePx_ * 0.48f, perch_.y + 4.0f}, {perch_.x + sizePx_ * 0.48f, perch_.y + 2.0f}},
            5.0f, {0.58f, 0.42f, 0.28f, fade});
        dl.addSprite({perch_.x, perch_.y - sizePx_ * 0.42f},
                     {sizePx_ * breathe, sizePx_ * breathe},
                     headBob, ATLAS_WILDLIFE, blinking ? 1 : 0, 0, false, {1, 1, 1, fade}, 0.9f);
    }

private:
    Vec2 perch_{};
    float sizePx_ = 88.0f;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Vignette #28: Jolly Santa on the Chimney Facade (strictly below sky_void!)
// =============================================================================
class SantaChimneyPeekVignette final : public Vignette {
public:
    SantaChimneyPeekVignette(Vec2 chimneyTop, const std::string& featId, const SceneMap& map)
        : sizePx_{std::clamp(map.scalePxPerMeter * 1.05f, 96.0f, 148.0f)}
    {
        if (!featId.empty()) reserved_.push_back(featId);
        // Position Santa on the solid lit upper chimney masonry just below the cap
        pos_ = {chimneyTop.x, chimneyTop.y + sizePx_ * 0.62f};
        while (map.isBlackout(pos_.x, pos_.y - sizePx_ * 0.45f) && pos_.y < map.height * 0.5f) {
            pos_.y += 10.0f;
        }
    }

    std::string id() const override { return "icon_santa_chimney_peek"; }
    std::string category() const override { return "icons"; }
    float durationSec() const override { return 80.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float, float, float, const SceneMap&, WorldSouvenirs&) override {}

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&) const override {
        float bob = std::sin(timeSec * 1.2f) * 5.0f;
        Vec2 p{pos_.x, pos_.y + bob};
        dl.addParticle(p, sizePx_ * 0.65f, {1.0f, 0.85f, 0.42f, fade * 0.25f}, 1.0f);
        dl.addSprite(p, {sizePx_, sizePx_}, std::sin(timeSec * 0.9f) * 0.05f,
                     ATLAS_ICONS, 0, 0, false, {1, 1, 1, fade}, 0.95f);
        for (int i = 0; i < 3; ++i) {
            float ph = std::fmod(timeSec * 0.45f + i * 0.33f, 1.0f);
            Vec2 sp{p.x + std::sin(timeSec * 1.4f + i * 2.1f) * 32.0f, p.y - sizePx_ * 0.25f - ph * 26.0f};
            dl.addParticle(sp, 11.0f * (1.0f - ph * 0.5f), {1.0f, 0.92f, 0.48f, fade * (1.0f - ph)}, 2.0f);
        }
    }

private:
    Vec2 pos_{};
    float sizePx_ = 112.0f;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Vignette #22 & #43: Illuminated Siding Menorah + Pine Wreath + Red Cardinal
// (Placed cleanly on the illuminated siding right below the window sill —
//  strictly ZERO light onto the #000000 glass above!)
// =============================================================================
class SillMenorahAndCardinalsVignette final : public Vignette {
public:
    SillMenorahAndCardinalsVignette(const Polyline& sill, const SceneMap& map)
        : unit_{std::clamp(map.scalePxPerMeter * 0.66f, 64.0f, 96.0f)}
    {
        reserved_.push_back(sill.id);
        Vec2 mid = sill.sample(0.5f);
        // Place the glowing menorah & cardinal cleanly on the lit wall shelf
        // right beneath the window sill so 100% of their silhouettes shine brightly!
        shelfPos_ = {mid.x, mid.y + unit_ * 0.88f};
        birdPos_ = {sill.points.back().x + unit_ * 0.32f, sill.points.back().y};
        birdPos_ = findLitBodyAnchor(map, birdPos_, unit_ * 0.30f, unit_ * 0.65f, +1.0f);
    }

    std::string id() const override { return "trad_sill_menorah"; }
    std::string category() const override { return "inclusive_traditions"; }
    float durationSec() const override { return 90.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float, float, float, const SceneMap&, WorldSouvenirs&) override {}

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&) const override {
        // Warm glowing Hanukkah Menorah framed beneath the arched window sill
        Vec2 menPos{shelfPos_.x, shelfPos_.y - unit_ * 0.36f};
        float flicker = 0.86f + 0.14f * std::sin(timeSec * 9.5f);
        dl.addParticle({menPos.x, menPos.y - unit_ * 0.24f}, unit_ * 0.72f * flicker,
                       {1.0f, 0.78f, 0.28f, fade * 0.48f}, 1.0f);
        dl.addSprite(menPos, {unit_ * 1.05f, unit_ * 1.05f}, 0.0f, ATLAS_PROPS, 0, 2, false, {1, 1, 1, fade}, 1.0f);

        // Bright crimson red cardinal perched on the outer trim edge
        float hop = std::fabs(std::sin(timeSec * 2.2f)) * 5.0f;
        dl.addSprite({birdPos_.x, birdPos_.y - unit_ * 0.30f - hop},
                     {unit_ * 0.78f, unit_ * 0.78f}, -0.05f, ATLAS_WILDLIFE, 2, 0, true, {1, 1, 1, fade}, 0.95f);
    }

private:
    Vec2 shelfPos_{};
    Vec2 birdPos_{};
    float unit_ = 74.0f;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Vignette #30, #24 & #44: Self-Stacking Snowman, Sleeping Red Fox & Spinning
// Dreidel + Marching Nutcracker along the Retaining Wall / Patio Ledge!
// =============================================================================
class SnowmanAndFoxLedgeVignette final : public Vignette {
public:
    SnowmanAndFoxLedgeVignette(const Polyline& ledge, const SceneMap& map)
        : scale_{std::clamp(map.scalePxPerMeter * 0.80f, 76.0f, 118.0f)}
    {
        reserved_.push_back(ledge.id);
        snowPos_ = findLitBodyAnchor(map, ledge.sample(0.66f), scale_ * 0.35f, scale_ * 1.4f, +1.0f);
        foxPos_  = findLitBodyAnchor(map, ledge.sample(0.42f), scale_ * 0.45f, scale_ * 0.65f, -1.0f);
        nutPos_  = findLitBodyAnchor(map, ledge.sample(0.82f), scale_ * 0.35f, scale_ * 1.1f, -1.0f);
    }

    std::string id() const override { return "icon_self_building_snowman"; }
    std::string category() const override { return "icons"; }
    float durationSec() const override { return 100.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float, float, float, const SceneMap&, WorldSouvenirs&) override {}

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&) const override {
        // 1. Self-stacking storybook snowman
        float sway = std::sin(timeSec * 1.4f) * 0.05f;
        Vec2 base{snowPos_.x, snowPos_.y - scale_ * 0.34f};
        Vec2 mid{snowPos_.x + sway * 18.0f, base.y - scale_ * 0.48f};
        Vec2 head{snowPos_.x + sway * 36.0f, mid.y - scale_ * 0.46f};
        dl.addSprite(base, {scale_ * 0.80f, scale_ * 0.72f}, sway * 0.3f, ATLAS_ICONS, 1, 0, false, {1, 1, 1, fade}, 0.85f);
        dl.addSprite(mid, {scale_ * 0.62f, scale_ * 0.56f}, sway * 0.6f, ATLAS_ICONS, 1, 0, false, {1, 1, 1, fade}, 0.85f);
        dl.addSprite(head, {scale_ * 0.66f, scale_ * 0.66f}, sway * 1.1f, ATLAS_ICONS, 2, 0, false, {1, 1, 1, fade}, 0.95f);

        // 2. Curled sleeping red fox breathing peacefully on the retaining wall
        float foxBreathe = 1.0f + std::sin(timeSec * 1.3f) * 0.03f;
        dl.addSprite({foxPos_.x, foxPos_.y - scale_ * 0.28f},
                     {scale_ * 1.05f * foxBreathe, scale_ * 0.82f * foxBreathe},
                     0.0f, ATLAS_WILDLIFE, 0, 1, false, {1, 1, 1, fade}, 0.9f);

        // 3. Spinning golden dreidel trailing tiny blue-gold sparkles
        float wobble = std::sin(timeSec * 5.2f) * 0.16f;
        Vec2 drPos{foxPos_.x + scale_ * 1.05f, foxPos_.y - scale_ * 0.28f};
        dl.addParticle(drPos, scale_ * 0.42f, {0.35f, 0.72f, 1.0f, fade * 0.35f}, 1.0f);
        dl.addSprite(drPos, {scale_ * 0.56f, scale_ * 0.56f}, wobble, ATLAS_PROPS, 1, 2, false, {1, 1, 1, fade}, 0.95f);

        // 4. Marching Nutcracker patrolling calmly near the right side
        float marchX = std::sin(timeSec * 0.65f) * 32.0f;
        float stepBob = std::fabs(std::sin(timeSec * 4.2f)) * 5.0f;
        bool facingR = std::cos(timeSec * 0.65f) >= 0.0f;
        dl.addSprite({nutPos_.x + marchX, nutPos_.y - scale_ * 0.52f - stepBob},
                     {scale_ * 0.96f, scale_ * 1.08f}, 0.0f, ATLAS_ICONS, 3, 0, !facingR, {1, 1, 1, fade}, 0.95f);
    }

private:
    Vec2 snowPos_{};
    Vec2 foxPos_{};
    Vec2 nutPos_{};
    float scale_ = 92.0f;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Vignette #32 & #21: Gingerbread Climber + Gutter Squirrel + Door Wreath
// =============================================================================
class GingerbreadAndSquirrelVignette final : public Vignette {
public:
    GingerbreadAndSquirrelVignette(const Polyline* corner, const Polyline* eave, float scalePxPerM)
        : corner_{corner}
        , eave_{eave}
        , scale_{std::clamp(scalePxPerM * 0.70f, 68.0f, 102.0f)}
    {
        if (corner_) reserved_.push_back(corner_->id);
    }

    std::string id() const override { return "icon_gingerbread_climbers"; }
    std::string category() const override { return "icons"; }
    float durationSec() const override { return 90.0f; }
    const std::vector<std::string>& reservedFeatures() const override { return reserved_; }

    void update(float, float, float, const SceneMap&, WorldSouvenirs&) override {}

    void draw(FrameDrawList& dl, float timeSec, float fade, const SceneMap&) const override {
        if (corner_) {
            float u = 0.28f + 0.44f * (0.5f + 0.5f * std::sin(timeSec * 0.35f));
            Vec2 pos = corner_->sample(u);
            float climbRock = std::sin(timeSec * 4.5f) * 0.14f;
            dl.addSprite({pos.x - 16.0f, pos.y}, {scale_ * 0.95f, scale_ * 0.95f},
                         climbRock, ATLAS_ICONS, 0, 1, false, {1, 1, 1, fade}, 0.95f);
            dl.addSprite({pos.x - 36.0f, pos.y - scale_ * 0.22f}, {scale_ * 0.50f, scale_ * 0.50f},
                         -0.3f, ATLAS_PROPS, 0, 3, false, {1, 1, 1, fade}, 0.9f);
        }
        if (eave_) {
            float su = 0.20f + 0.60f * (0.5f + 0.5f * std::sin(timeSec * 0.28f + 1.2f));
            Vec2 spos = eave_->sample(su);
            Vec2 tang = eave_->tangent(su);
            bool goingRight = std::cos(timeSec * 0.28f + 1.2f) >= 0.0f;
            float slopeAng = std::atan2(tang.y, tang.x);
            float scurryHop = std::fabs(std::sin(timeSec * 7.5f)) * 4.0f;
            // Scurry just INSIDE the lit fascia beneath the roofline so never clipped by sky_void!
            dl.addSprite({spos.x, spos.y + scale_ * 0.36f - scurryHop},
                         {scale_ * 0.78f, scale_ * 0.78f},
                         slopeAng * 0.8f, ATLAS_WILDLIFE, 3, 0, !goingRight, {1, 1, 1, fade}, 0.95f);
        }
    }

private:
    const Polyline* corner_ = nullptr;
    const Polyline* eave_ = nullptr;
    float scale_ = 82.0f;
    std::vector<std::string> reserved_;
};

// =============================================================================
// Flagship Winter / Holiday Theme Implementation (--theme christmas)
// =============================================================================
class ChristmasTheme final : public HolidayTheme {
public:
    std::string name() const override { return "christmas"; }

    void initAmbient(const SceneMap& map) override {
        flakes_.resize(560);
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
                // Hang fairy-light strand +8px beneath the eave so every glowing bulb shines on real trim!
                Vec2 a = {pl.points.front().x, pl.points.front().y + 10.0f};
                Vec2 b = {pl.points.back().x, pl.points.back().y + 10.0f};
                strand.initLine(a, b, bulbs, true, true, 1.032f);
                strand.gravityPx = 180.0f;
                for (int k = 0; k < 25; ++k) strand.step(0.016f, 0.0f, 10);
                fairyStrands_.push_back(std::move(strand));
            }
        }
    }

    void updateAmbient(float dt, float timeSec, const SceneMap& map, WorldSouvenirs& souv) override {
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

        if (!seededInitialOrnaments_) {
            seededInitialOrnaments_ = true;
            auto trees = map.findRegions("tree");
            // Decorate every detected tree canopy (especially the main Japanese maple!)
            for (const auto* t : trees) {
                for (int k = 0; k < 5; ++k) {
                    float fx = 0.24f + 0.52f * std::fmod((k + 1) * 0.618f, 1.0f);
                    float fy = 0.22f + 0.56f * (k / 5.0f);
                    Vec2 p{t->bboxX + t->bboxW * fx, t->bboxY + t->bboxH * fy};
                    if (!map.isBlackout(p.x, p.y)) {
                        souv.ornaments.push_back({p, k % 4, 0.0f, 320.0f, static_cast<float>(k) * 1.3f, 30.0f});
                    }
                }
                if (t->hasCrown && t->bboxY > 120.0f) {
                    souv.treeStarPlaced = true;
                    souv.treeStarPos = {t->crownPt.x, t->crownPt.y + 22.0f};
                }
            }
        }
    }

    void drawAmbient(FrameDrawList& dl, float timeSec, const SceneMap& map, const WorldSouvenirs& souv) const override {
        // 1. Snow pillows & gravity-vertical shimmering icicles along all eaves, sills & retaining walls
        for (const auto& pl : map.polylines) {
            if (pl.type == "roof_eave" || pl.type == "eave_return" || pl.type == "chimney_shoulder") {
                Polyline shifted = pl;
                for (auto& pt : shifted.points) pt.y += 7.0f; // Hug solid fascia just inside roofline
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

        // 2. Warm glowing catenary fairy lights along eaves/gutters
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

        // 3. Persistent swaying ornaments hung by gnomes in trees + golden star topper
        for (const auto& o : souv.ornaments) {
            float fade = std::min(std::clamp(o.ageSec / 1.5f, 0.0f, 1.0f),
                                  std::clamp((o.maxAgeSec - o.ageSec) / 4.0f, 0.0f, 1.0f));
            float sway = std::sin(timeSec * 1.8f + o.phase) * 0.14f;
            dl.addParticle(o.pos, o.sizePx * 0.72f, {1.0f, 0.88f, 0.45f, fade * 0.26f}, 1.0f);
            dl.addSprite(o.pos, {o.sizePx, o.sizePx}, sway, ATLAS_PROPS, o.colorIdx % 4, 0, false,
                         {1.0f, 1.0f, 1.0f, fade}, 1.0f);
        }
        if (souv.treeStarPlaced) {
            float pulse = 0.92f + 0.08f * std::sin(timeSec * 2.5f);
            dl.addParticle(souv.treeStarPos, 48.0f * pulse, {1.0f, 0.88f, 0.35f, 0.65f}, 1.0f);
            dl.addSprite(souv.treeStarPos, {54.0f * pulse, 54.0f * pulse},
                         std::sin(timeSec * 0.9f) * 0.08f, ATLAS_PROPS, 2, 1, false, {1, 1, 1, 1}, 1.0f);
        }

        // 4. Gentle falling snowflakes across the scene
        for (const auto& f : flakes_) {
            dl.addParticle(f.pos, f.radius, {0.92f, 0.96f, 1.0f, 0.78f}, 0.0f);
        }
    }

    std::vector<std::unique_ptr<Vignette>> createAvailableVignettes(const SceneMap& map) const override {
        std::vector<std::unique_ptr<Vignette>> list;

        // 1. Roof-to-Window Elf Present Relay (preferring multi-story stacked_window_pairs!)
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
            const Polyline* eavePl = map.getPolylineById(bestLink->eaveId);
            const Polyline* upperSill = map.getPolylineById(bestLink->sillId);
            list.push_back(std::make_unique<ElfEavePresentPassVignette>(*bestLink, eavePl, upperSill, lowerSill, map));
        }

        // 2. Gnome Grappling-Hook Tree Decorating (prefer the main lower/mid-facade tree!)
        if (!map.treeLaunchSites.empty()) {
            const TreeLaunchSite* bestTree = &map.treeLaunchSites.front();
            float bestY = -1.0f;
            for (const auto& tls : map.treeLaunchSites) {
                if (tls.targetMax.y > bestY) {
                    bestY = tls.targetMax.y;
                    bestTree = &tls;
                }
            }
            list.push_back(std::make_unique<GnomeGrapplingOrnamentsVignette>(*bestTree, map));
        }

        // 3. Jolly Santa on Chimney / Gable Peak
        auto chimAnchors = map.findAnchors("chimney_top");
        auto gableAnchors = map.findAnchors("gable_peak");
        if (!chimAnchors.empty()) {
            list.push_back(std::make_unique<SantaChimneyPeekVignette>(
                chimAnchors.front()->pos, chimAnchors.front()->parentId, map));
        } else if (!gableAnchors.empty()) {
            list.push_back(std::make_unique<SantaChimneyPeekVignette>(
                gableAnchors.front()->pos, "gable_peak", map));
        }

        // 4. Blinking Snowy Owl under Right Eave Return / Chimney Shoulder
        auto returns = map.findPolylines("eave_return");
        auto shoulders = map.findPolylines("chimney_shoulder");
        if (!returns.empty()) {
            const Polyline* perchPl = returns.back();
            list.push_back(std::make_unique<SnowyOwlVignette>(perchPl->sample(0.5f), perchPl->id, map));
        } else if (!shoulders.empty()) {
            list.push_back(std::make_unique<SnowyOwlVignette>(shoulders.front()->sample(0.5f), shoulders.front()->id, map));
        }

        // 5. Self-Stacking Snowman, Sleeping Red Fox, Dreidel & Marching Nutcracker on Retaining Wall
        auto retWalls = map.findPolylines("retaining_wall");
        auto grounds = map.findPolylines("ground_edge");
        if (!retWalls.empty()) {
            list.push_back(std::make_unique<SnowmanAndFoxLedgeVignette>(*retWalls.front(), map));
        } else if (!grounds.empty()) {
            list.push_back(std::make_unique<SnowmanAndFoxLedgeVignette>(*grounds.front(), map));
        }

        // 6. Cozy Illuminated Siding Menorah + Red Cardinal beneath remaining Windowsill (arched window!)
        auto sills = map.findPolylines("window_sill");
        for (const auto* s : sills) {
            list.push_back(std::make_unique<SillMenorahAndCardinalsVignette>(*s, map));
        }

        // 7. Gingerbread Wall-Corner Climber + Gutter-Running Squirrel
        auto corners = map.findPolylines("wall_corner");
        auto eaves = map.findPolylines("roof_eave");
        if (!corners.empty() || !eaves.empty()) {
            list.push_back(std::make_unique<GingerbreadAndSquirrelVignette>(
                corners.empty() ? nullptr : corners.back(),
                eaves.empty() ? nullptr : eaves.back(),
                map.scalePxPerMeter));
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
    bool seededInitialOrnaments_ = false;
};

} // namespace lm::christmas
