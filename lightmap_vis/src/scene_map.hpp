#pragma once
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include "png_io.hpp"

namespace lm {

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;

    Vec2 operator+(Vec2 o) const noexcept { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const noexcept { return {x - o.x, y - o.y}; }
    Vec2 operator*(float s) const noexcept { return {x * s, y * s}; }
    Vec2 operator/(float s) const noexcept { return {x / s, y / s}; }
    Vec2& operator+=(Vec2 o) noexcept { x += o.x; y += o.y; return *this; }
    Vec2& operator-=(Vec2 o) noexcept { x -= o.x; y -= o.y; return *this; }
};

inline float length(Vec2 v) noexcept { return std::hypot(v.x, v.y); }
inline Vec2 normalize(Vec2 v) noexcept {
    float l = length(v);
    return (l > 1e-5f) ? Vec2{v.x / l, v.y / l} : Vec2{1.0f, 0.0f};
}
inline Vec2 lerp(Vec2 a, Vec2 b, float t) noexcept { return a + (b - a) * t; }

struct Region {
    std::string id;
    std::string type;
    float bboxX = 0, bboxY = 0, bboxW = 0, bboxH = 0;
    Vec2 centroid{};
    float depthRel = 0.0f;
    float confidence = 0.0f;
    bool blackout = false;
    bool isArched = false;
    std::string sillId;
    Vec2 crownPt{};
    bool hasCrown = false;
    std::vector<Vec2> polygon;
};

struct Polyline {
    std::string id;
    std::string type;
    std::string parentRegionId;
    std::vector<Vec2> points;
    float lengthPx = 0.0f;
    float slopeDeg = 0.0f;
    float depthRel = 0.0f;
    Vec2 normal2D{0.0f, -1.0f};

    Vec2 sample(float t) const noexcept {
        if (points.empty()) return {};
        if (points.size() == 1) return points.front();
        t = std::clamp(t, 0.0f, 1.0f);
        float total = 0.0f;
        for (size_t i = 0; i + 1 < points.size(); ++i) total += length(points[i + 1] - points[i]);
        if (total < 1e-4f) return points.front();
        float target = t * total;
        float acc = 0.0f;
        for (size_t i = 0; i + 1 < points.size(); ++i) {
            float seg = length(points[i + 1] - points[i]);
            if (acc + seg >= target || i + 2 == points.size()) {
                float u = (seg > 1e-4f) ? std::clamp((target - acc) / seg, 0.0f, 1.0f) : 0.0f;
                return lerp(points[i], points[i + 1], u);
            }
            acc += seg;
        }
        return points.back();
    }

    Vec2 tangent(float t) const noexcept {
        Vec2 a = sample(std::max(0.0f, t - 0.02f));
        Vec2 b = sample(std::min(1.0f, t + 0.02f));
        return normalize(b - a);
    }

    bool sampleAtX(float x, float& outY) const noexcept {
        for (size_t i = 0; i + 1 < points.size(); ++i) {
            float x0 = points[i].x, x1 = points[i + 1].x;
            float lo = std::min(x0, x1), hi = std::max(x0, x1);
            if (x >= lo - 2.0f && x <= hi + 2.0f) {
                float u = (std::fabs(x1 - x0) > 1e-4f) ? std::clamp((x - x0) / (x1 - x0), 0.0f, 1.0f) : 0.5f;
                outY = points[i].y + u * (points[i + 1].y - points[i].y);
                return true;
            }
        }
        return false;
    }
};

struct Anchor {
    std::string id;
    std::string type;
    Vec2 pos{};
    std::string parentId;
};

struct EaveAboveWindowLink {
    std::string eaveId;
    float eaveX = 0.0f;
    float eaveY = 0.0f;
    std::string sillId;
    float dropPx = 0.0f;
};

struct StackedWindowPair {
    std::string upperSillId;
    std::string lowerSillId;
    float dropPx = 0.0f;
};

struct TreeLaunchSite {
    std::string treeId;
    std::string launchType;
    std::string launchId;
    Vec2 launchPos{};
    Vec2 targetMin{};
    Vec2 targetMax{};
};

struct EaveDownspoutJoint {
    std::string gutterId;
    std::string downspoutId;
    Vec2 jointPos{};
};

struct AdjacentWindowPair {
    std::string sillA;
    std::string sillB;
    float distPx = 0.0f;
};

struct SceneMap {
    int width = 1920;
    int height = 1080;
    float scalePxPerMeter = 160.0f;
    std::string source;
    std::string backend;

    std::vector<Region> regions;
    std::vector<Polyline> polylines;
    std::vector<Anchor> anchors;

    std::vector<EaveAboveWindowLink> eaveAboveWindows;
    std::vector<StackedWindowPair> stackedWindowPairs;
    std::vector<TreeLaunchSite> treeLaunchSites;
    std::vector<EaveDownspoutJoint> eaveDownspoutJoints;
    std::vector<AdjacentWindowPair> adjacentWindowPairs;

    ImageBuffer blackoutMask; // R8: 255 = strict #000000 blackout
    ImageBuffer labelMap;     // R8: semantic paint-by-numbers class IDs
    ImageBuffer depthMap;     // R8: 128 = main wall
    ImageBuffer previewPbn;   // RGB8: optional diagnostic overlay

    bool loadFromCacheDir(const std::string& cacheDir) {
        namespace fs = std::filesystem;
        fs::path dir(cacheDir);
        fs::path jsonPath = dir / "scene_map.json";
        if (!fs::exists(jsonPath)) return false;

        std::ifstream ifs(jsonPath);
        if (!ifs) return false;

        nlohmann::json j;
        try {
            ifs >> j;
        } catch (const std::exception& e) {
            std::fprintf(stderr, "[SceneMap] JSON parse error in %s: %s\n", jsonPath.c_str(), e.what());
            return false;
        }

        width = j.value("projector", nlohmann::json::object()).value("width", 1920);
        height = j.value("projector", nlohmann::json::object()).value("height", 1080);
        auto meta = j.value("scan_metadata", nlohmann::json::object());
        source = meta.value("source", "unknown");
        backend = meta.value("semantic_backend", "unknown");
        scalePxPerMeter = meta.value("facade_scale_px_per_meter_est", 160.0f);

        regions.clear();
        for (const auto& rj : j.value("regions", nlohmann::json::array())) {
            Region r;
            r.id = rj.value("id", "");
            r.type = rj.value("type", "");
            if (rj.contains("bbox") && rj["bbox"].size() == 4) {
                r.bboxX = rj["bbox"][0].get<float>();
                r.bboxY = rj["bbox"][1].get<float>();
                r.bboxW = rj["bbox"][2].get<float>();
                r.bboxH = rj["bbox"][3].get<float>();
            }
            if (rj.contains("centroid") && rj["centroid"].size() == 2) {
                r.centroid = {rj["centroid"][0].get<float>(), rj["centroid"][1].get<float>()};
            }
            r.depthRel = rj.value("depth_rel", 0.0f);
            r.confidence = rj.value("confidence", 0.85f);
            r.blackout = rj.value("blackout", false);
            if (rj.contains("meta") && rj["meta"].is_object()) {
                const auto& mj = rj["meta"];
                r.isArched = (mj.value("shape", "") == "arched");
                r.sillId = mj.value("sill_id", "");
                if (mj.contains("crown_pt") && mj["crown_pt"].size() == 2) {
                    r.crownPt = {mj["crown_pt"][0].get<float>(), mj["crown_pt"][1].get<float>()};
                    r.hasCrown = true;
                }
            }
            for (const auto& pt : rj.value("polygon", nlohmann::json::array())) {
                if (pt.size() == 2) r.polygon.push_back({pt[0].get<float>(), pt[1].get<float>()});
            }
            regions.push_back(std::move(r));
        }

        polylines.clear();
        for (const auto& pj : j.value("polylines", nlohmann::json::array())) {
            Polyline p;
            p.id = pj.value("id", "");
            p.type = pj.value("type", "");
            p.parentRegionId = pj.value("parent_region_id", "");
            p.lengthPx = pj.value("length_px", 0.0f);
            p.slopeDeg = pj.value("slope_deg", 0.0f);
            p.depthRel = pj.value("depth_rel", 0.0f);
            if (pj.contains("normal_2d") && pj["normal_2d"].size() == 2) {
                p.normal2D = {pj["normal_2d"][0].get<float>(), pj["normal_2d"][1].get<float>()};
            }
            for (const auto& pt : pj.value("points", nlohmann::json::array())) {
                if (pt.size() == 2) p.points.push_back({pt[0].get<float>(), pt[1].get<float>()});
            }
            if (p.points.size() >= 2) polylines.push_back(std::move(p));
        }

        anchors.clear();
        for (const auto& aj : j.value("anchors", nlohmann::json::array())) {
            Anchor a;
            a.id = aj.value("id", "");
            a.type = aj.value("type", "");
            a.parentId = aj.value("parent_id", "");
            if (aj.contains("pos") && aj["pos"].size() == 2) {
                a.pos = {aj["pos"][0].get<float>(), aj["pos"][1].get<float>()};
            }
            anchors.push_back(std::move(a));
        }

        const auto links = j.value("links", nlohmann::json::object());
        eaveAboveWindows.clear();
        for (const auto& lj : links.value("eave_above_windows", nlohmann::json::array())) {
            eaveAboveWindows.push_back({
                lj.value("eave_id", ""),
                lj.value("eave_x", 0.0f),
                lj.value("eave_y", 0.0f),
                lj.value("sill_id", ""),
                lj.value("drop_px", 0.0f),
            });
        }
        stackedWindowPairs.clear();
        for (const auto& lj : links.value("stacked_window_pairs", nlohmann::json::array())) {
            stackedWindowPairs.push_back({
                lj.value("upper_sill_id", ""),
                lj.value("lower_sill_id", ""),
                lj.value("drop_px", 0.0f),
            });
        }
        treeLaunchSites.clear();
        for (const auto& lj : links.value("tree_launch_sites", nlohmann::json::array())) {
            TreeLaunchSite tls;
            tls.treeId = lj.value("tree_id", "");
            tls.launchType = lj.value("launch_type", "");
            tls.launchId = lj.value("launch_id", "");
            if (lj.contains("launch_pos") && lj["launch_pos"].size() == 2) {
                tls.launchPos = {lj["launch_pos"][0].get<float>(), lj["launch_pos"][1].get<float>()};
            }
            if (lj.contains("target_zone") && lj["target_zone"].size() == 2) {
                tls.targetMin = {lj["target_zone"][0][0].get<float>(), lj["target_zone"][0][1].get<float>()};
                tls.targetMax = {lj["target_zone"][1][0].get<float>(), lj["target_zone"][1][1].get<float>()};
            }
            treeLaunchSites.push_back(std::move(tls));
        }
        eaveDownspoutJoints.clear();
        for (const auto& lj : links.value("eave_to_downspout_joints", nlohmann::json::array())) {
            EaveDownspoutJoint edj;
            edj.gutterId = lj.value("gutter_id", "");
            edj.downspoutId = lj.value("downspout_id", "");
            if (lj.contains("joint_pos") && lj["joint_pos"].size() == 2) {
                edj.jointPos = {lj["joint_pos"][0].get<float>(), lj["joint_pos"][1].get<float>()};
            }
            eaveDownspoutJoints.push_back(std::move(edj));
        }
        adjacentWindowPairs.clear();
        for (const auto& lj : links.value("adjacent_window_pairs", nlohmann::json::array())) {
            adjacentWindowPairs.push_back({
                lj.value("sill_a", ""),
                lj.value("sill_b", ""),
                lj.value("dist_px", 0.0f),
            });
        }

        const auto masks = j.value("masks", nlohmann::json::object());
        const std::string boFile = masks.value("blackout", "blackout_mask.png");
        const std::string lbFile = masks.value("labels", "label_map.png");
        const std::string dpFile = masks.value("depth", "depth_map.png");

        if (!loadPngFile((dir / boFile).string(), 1, blackoutMask)) {
            std::fprintf(stderr, "[SceneMap] Warning: blackout mask missing, initializing empty.\n");
            blackoutMask.width = width;
            blackoutMask.height = height;
            blackoutMask.channels = 1;
            blackoutMask.pixels.assign(static_cast<size_t>(width) * height, 0);
        }
        loadPngFile((dir / lbFile).string(), 1, labelMap);
        loadPngFile((dir / dpFile).string(), 1, depthMap);
        loadPngFile((dir / "preview_pbn.png").string(), 3, previewPbn);

        std::printf("[SceneMap] Loaded '%s' (%s): %zu regions, %zu polylines, %zu anchors (scale=%.1f px/m)\n",
                    source.c_str(), backend.c_str(), regions.size(), polylines.size(), anchors.size(), scalePxPerMeter);
        return true;
    }

    const Polyline* getPolylineById(std::string_view id) const noexcept {
        for (const auto& p : polylines) if (p.id == id) return &p;
        return nullptr;
    }
    const Region* getRegionById(std::string_view id) const noexcept {
        for (const auto& r : regions) if (r.id == id) return &r;
        return nullptr;
    }
    std::vector<const Polyline*> findPolylines(std::string_view type) const {
        std::vector<const Polyline*> out;
        for (const auto& p : polylines) if (p.type == type) out.push_back(&p);
        return out;
    }
    std::vector<const Region*> findRegions(std::string_view type) const {
        std::vector<const Region*> out;
        for (const auto& r : regions) if (r.type == type) out.push_back(&r);
        return out;
    }
    std::vector<const Anchor*> findAnchors(std::string_view type) const {
        std::vector<const Anchor*> out;
        for (const auto& a : anchors) if (a.type == type) out.push_back(&a);
        return out;
    }

    bool isBlackout(float x, float y) const noexcept {
        if (!blackoutMask.valid()) return false;
        int ix = std::clamp(static_cast<int>(x), 0, blackoutMask.width - 1);
        int iy = std::clamp(static_cast<int>(y), 0, blackoutMask.height - 1);
        return blackoutMask.pixels[static_cast<size_t>(iy) * blackoutMask.width + ix] > 128;
    }
};

} // namespace lm
