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
    // Vertical capsule in atlas points along +Y, so rotate by atan2(dy, dx) - pi/2
    float ang = std::atan2(d.y, d.x) - 1.5707963f;
    dl.addSprite(mid, {widthPx, len * 1.15f}, ang, layer, tileCol, tileRow, false, tint, 0.55f);
}

// Articulated 2.5D Elf Puppet (stands upright OR dangles upside-down from roof eave!)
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

    Vec2 shoulderL = localToWorld({-h * 0.14f, -h * 0.28f});
    Vec2 shoulderR = localToWorld({+h * 0.14f, -h * 0.28f});
    Vec2 hipL = localToWorld({-h * 0.10f, +h * 0.04f});
    Vec2 hipR = localToWorld({+h * 0.10f, +h * 0.04f});
    Vec2 torsoPos = localToWorld({0.0f, -h * 0.14f});
    Vec2 headPos = localToWorld({0.0f, -h * 0.44f});
    Vec2 hatPos = localToWorld({-h * 0.03f * fSign, -h * 0.64f});

    // Legs (2-bone IK to boot targets!)
    const float segLeg = h * 0.22f;
    auto legL = solveIK2(hipL, p.leftFootTarget, segLeg, segLeg, -fSign);
    auto legR = solveIK2(hipR, p.rightFootTarget, segLeg, segLeg, -fSign);
    emitLimbSegment(dl, hipL, legL.mid, h * 0.13f, ATLAS_ELVES, 2, 0, tint);
    emitLimbSegment(dl, legL.mid, legL.end, h * 0.12f, ATLAS_ELVES, 2, 0, tint);
    emitLimbSegment(dl, hipR, legR.mid, h * 0.13f, ATLAS_ELVES, 2, 0, tint);
    emitLimbSegment(dl, legR.mid, legR.end, h * 0.12f, ATLAS_ELVES, 2, 0, tint);

    // Curled Elf Boots
    dl.addSprite(legL.end, {h * 0.24f, h * 0.20f}, p.bodyAngle, ATLAS_ELVES, 3, 0, !p.facingRight, tint);
    dl.addSprite(legR.end, {h * 0.24f, h * 0.20f}, p.bodyAngle, ATLAS_ELVES, 3, 0, !p.facingRight, tint);

    // Back arm
    const float segArm = h * 0.19f;
    auto armL = solveIK2(shoulderL, p.leftHandTarget, segArm, segArm, fSign);
    emitLimbSegment(dl, shoulderL, armL.mid, h * 0.12f, ATLAS_ELVES, 2, 0, tint);
    emitLimbSegment(dl, armL.mid, armL.end, h * 0.11f, ATLAS_ELVES, 2, 0, tint);
    dl.addSprite(armL.end, {h * 0.15f, h * 0.15f}, p.bodyAngle, ATLAS_ELVES, 2, 1, !p.facingRight, tint);

    // Torso, Head & Pointy Jingle Hat
    dl.addSprite(torsoPos, {h * 0.42f, h * 0.44f}, p.bodyAngle, ATLAS_ELVES, 1, p.redTunic ? 1 : 0, !p.facingRight, tint, 0.8f);
    dl.addSprite(headPos, {h * 0.34f, h * 0.34f}, p.bodyAngle + p.headTilt, ATLAS_ELVES, 0, 0, !p.facingRight, tint, 0.8f);
    dl.addSprite(hatPos, {h * 0.44f, h * 0.38f}, p.bodyAngle + p.headTilt * 1.2f, ATLAS_ELVES, 0, 1, !p.facingRight, tint, 0.85f);

    // Front arm
    auto armR = solveIK2(shoulderR, p.rightHandTarget, segArm, segArm, fSign);
    emitLimbSegment(dl, shoulderR, armR.mid, h * 0.12f, ATLAS_ELVES, 2, 0, tint);
    emitLimbSegment(dl, armR.mid, armR.end, h * 0.11f, ATLAS_ELVES, 2, 0, tint);
    dl.addSprite(armR.end, {h * 0.15f, h * 0.15f}, p.bodyAngle, ATLAS_ELVES, 2, 1, !p.facingRight, tint);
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
    Vec2 shoulder = {body.x + fSign * h * 0.12f, body.y - h * 0.08f};

    // Boots & plump coat
    dl.addSprite(bootL, {h * 0.24f, h * 0.18f}, g.tiltRad, ATLAS_GNOMES, 3, 0, !g.facingRight, tint);
    dl.addSprite(bootR, {h * 0.24f, h * 0.18f}, g.tiltRad, ATLAS_GNOMES, 3, 0, !g.facingRight, tint);
    dl.addSprite(body, {h * 0.48f, h * 0.46f}, g.tiltRad, ATLAS_GNOMES, 2, 0, !g.facingRight, tint, 0.8f);
    dl.addSprite(beard, {h * 0.40f, h * 0.38f}, g.tiltRad, ATLAS_GNOMES, 0, 0, !g.facingRight, tint, 0.85f);

    // Tall pointy hat
    int hCol = (g.hatStyle == 0) ? 1 : (g.hatStyle == 1 ? 0 : 1);
    int hRow = (g.hatStyle == 0) ? 0 : 1;
    dl.addSprite(hat, {h * 0.46f, h * 0.52f}, g.tiltRad * 1.1f, ATLAS_GNOMES, hCol, hRow, !g.facingRight, tint, 0.9f);

    // IK reaching / grappling arm
    auto arm = solveIK2(shoulder, g.aimHandTarget, h * 0.18f, h * 0.18f, -fSign);
    emitLimbSegment(dl, shoulder, arm.mid, h * 0.13f, ATLAS_GNOMES, 2, 1, tint);
    emitLimbSegment(dl, arm.mid, arm.end, h * 0.12f, ATLAS_GNOMES, 2, 1, tint);
    dl.addSprite(arm.end, {h * 0.14f, h * 0.14f}, g.tiltRad, ATLAS_ELVES, 2, 1, !g.facingRight, tint);
}

} // namespace lm
