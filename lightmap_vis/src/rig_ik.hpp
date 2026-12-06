#pragma once
#include <algorithm>
#include <cmath>

#include "renderer_gl.hpp"
#include "scene_map.hpp"

namespace lm {

// =============================================================================
// 2-Bone Analytical Inverse Kinematics Solver + 2.5D Articulated Puppet Rigs
// =============================================================================
struct IK2Result {
    Vec2 mid{};
    Vec2 end{};
};

inline IK2Result solveIK2(Vec2 root, Vec2 target, float lenA, float lenB, float bendSign = 1.0f) noexcept {
    Vec2 d = target - root;
    float dist = length(d);
    float maxReach = std::max(1e-3f, lenA + lenB - 0.5f);
    float minReach = std::max(1e-3f, std::fabs(lenA - lenB) + 0.5f);
    float clamped = std::clamp(dist, minReach, maxReach);

    Vec2 dir = (dist > 1e-4f) ? (d / dist) : Vec2{0.0f, 1.0f};
    float cosA = std::clamp((lenA * lenA + clamped * clamped - lenB * lenB) / (2.0f * lenA * clamped), -1.0f, 1.0f);
    float sinA = std::sqrt(std::max(0.0f, 1.0f - cosA * cosA)) * bendSign;

    Vec2 perp{-dir.y, dir.x};
    Vec2 mid = root + dir * (lenA * cosA) + perp * (lenA * sinA);
    Vec2 end = root + dir * clamped;
    return {mid, end};
}

inline void emitLimbSegment(FrameDrawList& dl, Vec2 a, Vec2 b, float widthPx,
                            uint32_t layer, int tileCol, int tileRow, Color4 tint = {1, 1, 1, 1}) {
    Vec2 mid = (a + b) * 0.5f;
    Vec2 d = b - a;
    float len = std::max(4.0f, length(d));
    // Add generous rounded-end overlap (+0.65 * widthPx) so shoulder, elbow, hip,
    // and knee joints merge seamlessly with ZERO skeletal gaps!
    float totalLen = len + widthPx * 0.65f;
    float ang = std::atan2(d.y, d.x) - 1.5707963f;
    dl.addSprite(mid, {widthPx, totalLen}, ang, layer, tileCol, tileRow, false, tint, 0.60f);
}

// Articulated 2.5D Elf Puppet (plush storybook proportions, zero joint gaps!)
struct ElfPose {
    Vec2 hip{};
    float bodyAngle = 0.0f;    // 0 = upright, PI = upside-down hanging!
    float heightPx = 72.0f;    // Full standing height
    bool facingRight = true;
    bool redTunic = false;
    Vec2 leftHandTarget{};
    Vec2 rightHandTarget{};
    Vec2 leftFootTarget{};
    Vec2 rightFootTarget{};
    float headTilt = 0.0f;
    float alpha = 1.0f;
};

inline void emitElfPuppet(FrameDrawList& dl, const ElfPose& p) {
    const float h = p.heightPx;
    const float c = std::cos(p.bodyAngle);
    const float s = std::sin(p.bodyAngle);
    auto localToWorld = [&](Vec2 l) -> Vec2 {
        return {p.hip.x + l.x * c - l.y * s, p.hip.y + l.x * s + l.y * c};
    };

    const Color4 tint{1.0f, 1.0f, 1.0f, p.alpha};
    const float fSign = p.facingRight ? 1.0f : -1.0f;

    // Tuck shoulders and hips cleanly INSIDE the plush tunic silhouette
    Vec2 shoulderL = localToWorld({-h * 0.11f, -h * 0.24f});
    Vec2 shoulderR = localToWorld({+h * 0.11f, -h * 0.24f});
    Vec2 hipL = localToWorld({-h * 0.08f, +h * 0.01f});
    Vec2 hipR = localToWorld({+h * 0.08f, +h * 0.01f});
    Vec2 torsoPos = localToWorld({0.0f, -h * 0.13f});
    Vec2 headPos = localToWorld({0.0f, -h * 0.41f});
    Vec2 hatPos = localToWorld({-h * 0.03f * fSign, -h * 0.60f});

    // Matching cozy knit sleeves (emerald for green tunic, crimson for red tunic)
    const int sleeveCol = p.redTunic ? 0 : 3;
    const int sleeveRow = p.redTunic ? 2 : 1;

    // Legs (chunky overlapping striped stockings tucked under the fur-trimmed tunic hem!)
    const float segLeg = h * 0.20f;
    auto legL = solveIK2(hipL, p.leftFootTarget, segLeg, segLeg, -fSign);
    auto legR = solveIK2(hipR, p.rightFootTarget, segLeg, segLeg, -fSign);
    emitLimbSegment(dl, hipL, legL.mid, h * 0.19f, ATLAS_ELVES, 2, 0, tint);
    emitLimbSegment(dl, legL.mid, legL.end, h * 0.17f, ATLAS_ELVES, 2, 0, tint);
    emitLimbSegment(dl, hipR, legR.mid, h * 0.19f, ATLAS_ELVES, 2, 0, tint);
    emitLimbSegment(dl, legR.mid, legR.end, h * 0.17f, ATLAS_ELVES, 2, 0, tint);

    // Chunky Curled Elf Boots overlapping ankles cleanly
    dl.addSprite(legL.end, {h * 0.28f, h * 0.24f}, p.bodyAngle, ATLAS_ELVES, 3, 0, !p.facingRight, tint);
    dl.addSprite(legR.end, {h * 0.28f, h * 0.24f}, p.bodyAngle, ATLAS_ELVES, 3, 0, !p.facingRight, tint);

    // Back arm (cozy knit sleeve + plump mitten)
    const float segArm = h * 0.18f;
    auto armL = solveIK2(shoulderL, p.leftHandTarget, segArm, segArm, fSign);
    emitLimbSegment(dl, shoulderL, armL.mid, h * 0.19f, ATLAS_ELVES, sleeveCol, sleeveRow, tint);
    emitLimbSegment(dl, armL.mid, armL.end, h * 0.17f, ATLAS_ELVES, sleeveCol, sleeveRow, tint);
    dl.addSprite(armL.end, {h * 0.19f, h * 0.19f}, p.bodyAngle, ATLAS_ELVES, 2, 1, !p.facingRight, tint);

    // Plush Torso, Round Rosy Head & Pointy Jingle Hat (drawn over shoulder/hip sockets!)
    dl.addSprite(torsoPos, {h * 0.50f, h * 0.48f}, p.bodyAngle, ATLAS_ELVES, 1, p.redTunic ? 1 : 0, !p.facingRight, tint, 0.85f);
    dl.addSprite(headPos, {h * 0.38f, h * 0.38f}, p.bodyAngle + p.headTilt, ATLAS_ELVES, 0, 0, !p.facingRight, tint, 0.85f);
    dl.addSprite(hatPos, {h * 0.48f, h * 0.42f}, p.bodyAngle + p.headTilt * 1.15f, ATLAS_ELVES, 0, 1, !p.facingRight, tint, 0.90f);

    // Front arm (cozy knit sleeve + plump mitten)
    auto armR = solveIK2(shoulderR, p.rightHandTarget, segArm, segArm, fSign);
    emitLimbSegment(dl, shoulderR, armR.mid, h * 0.19f, ATLAS_ELVES, sleeveCol, sleeveRow, tint);
    emitLimbSegment(dl, armR.mid, armR.end, h * 0.17f, ATLAS_ELVES, sleeveCol, sleeveRow, tint);
    dl.addSprite(armR.end, {h * 0.19f, h * 0.19f}, p.bodyAngle, ATLAS_ELVES, 2, 1, !p.facingRight, tint);
}

// Articulated 2.5D Garden Gnome Puppet (tall pointy hat, lush beard, coat, IK arms)
struct GnomePose {
    Vec2 feetCenter{};
    float heightPx = 64.0f;
    float tiltRad = 0.0f;
    bool facingRight = true;
    int hatStyle = 0; // 0=red, 1=emerald, 2=tomte grey
    Vec2 aimHandTarget{};
    float alpha = 1.0f;
};

inline void emitGnomePuppet(FrameDrawList& dl, const GnomePose& g) {
    const float h = g.heightPx;
    const Color4 tint{1.0f, 1.0f, 1.0f, g.alpha};
    const float fSign = g.facingRight ? 1.0f : -1.0f;

    Vec2 bootL = {g.feetCenter.x - h * 0.13f, g.feetCenter.y - h * 0.08f};
    Vec2 bootR = {g.feetCenter.x + h * 0.13f, g.feetCenter.y - h * 0.08f};
    Vec2 body = {g.feetCenter.x, g.feetCenter.y - h * 0.34f};
    Vec2 beard = {g.feetCenter.x + fSign * h * 0.03f, g.feetCenter.y - h * 0.56f};
    Vec2 hat = {g.feetCenter.x - fSign * h * 0.02f, g.feetCenter.y - h * 0.88f};
    Vec2 shoulder = {body.x + fSign * h * 0.10f, body.y - h * 0.06f};

    // Boots & plump coat
    dl.addSprite(bootL, {h * 0.25f, h * 0.19f}, g.tiltRad, ATLAS_GNOMES, 3, 0, !g.facingRight, tint);
    dl.addSprite(bootR, {h * 0.25f, h * 0.19f}, g.tiltRad, ATLAS_GNOMES, 3, 0, !g.facingRight, tint);
    dl.addSprite(body, {h * 0.50f, h * 0.48f}, g.tiltRad, ATLAS_GNOMES, 2, 0, !g.facingRight, tint, 0.85f);
    dl.addSprite(beard, {h * 0.42f, h * 0.40f}, g.tiltRad, ATLAS_GNOMES, 0, 0, !g.facingRight, tint, 0.85f);

    // Tall pointy hat
    int hCol = (g.hatStyle == 0) ? 1 : (g.hatStyle == 1 ? 0 : 1);
    int hRow = (g.hatStyle == 0) ? 0 : 1;
    dl.addSprite(hat, {h * 0.48f, h * 0.54f}, g.tiltRad * 1.1f, ATLAS_GNOMES, hCol, hRow, !g.facingRight, tint, 0.9f);

    // Plush overlapping IK reaching / grappling arm
    auto arm = solveIK2(shoulder, g.aimHandTarget, h * 0.17f, h * 0.17f, -fSign);
    emitLimbSegment(dl, shoulder, arm.mid, h * 0.19f, ATLAS_GNOMES, 2, 1, tint);
    emitLimbSegment(dl, arm.mid, arm.end, h * 0.17f, ATLAS_GNOMES, 2, 1, tint);
    dl.addSprite(arm.end, {h * 0.17f, h * 0.17f}, g.tiltRad, ATLAS_ELVES, 2, 1, !g.facingRight, tint);
}

} // namespace lm
