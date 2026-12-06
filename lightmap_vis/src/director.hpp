#pragma once
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "theme.hpp"

namespace lm {

// =============================================================================
// Calm Ambient Vignette Director
// - No jarring show acts, no blackouts, no strobe spectacles.
// - Runs persistent ambient house magic continuously + 3-5 spatially separated
//   feature-matched vignettes that gently fade in, play charming beats, and
//   quietly rotate with exclusive feature locks so characters never collide.
// =============================================================================
class VignetteDirector {
public:
    void init(std::unique_ptr<HolidayTheme> theme, const SceneMap& map) {
        theme_ = std::move(theme);
        theme_->initAmbient(map);
        pool_ = theme_->createAvailableVignettes(map);
        active_.clear();
        cooldowns_.clear();
        std::printf("[Director] Theme '%s' initialized with %zu house-matched vignettes.\n",
                    theme_->name().c_str(), pool_.size());
        // Seed initial calm diorama slots immediately at startup
        fillOpenSlots(map, 0.0f);
    }

    void update(float dt, float timeSec, const SceneMap& map) {
        if (!theme_) return;
        theme_->updateAmbient(dt, timeSec, map, souvenirs_);

        // Age persistent ornaments gently
        for (auto& o : souvenirs_.ornaments) o.ageSec += dt;
        std::erase_if(souvenirs_.ornaments, [](const PersistentOrnament& o) { return o.ageSec >= o.maxAgeSec; });

        // Update active vignettes and smoothly retire finished ones
        for (auto& slot : active_) {
            slot.elapsed += dt;
            float fade = computeFade(slot.elapsed, slot.vignette->durationSec());
            slot.vignette->update(dt, timeSec, fade, map, souvenirs_);
        }

        bool retiredAny = false;
        for (auto it = active_.begin(); it != active_.end();) {
            if (it->elapsed >= it->vignette->durationSec()) {
                cooldowns_[it->vignette->id()] = timeSec + 45.0f;
                pool_.push_back(std::move(it->vignette));
                it = active_.erase(it);
                retiredAny = true;
            } else {
                ++it;
            }
        }
        if (retiredAny || active_.size() < targetConcurrent_) {
            fillOpenSlots(map, timeSec);
        }
    }

    void draw(FrameDrawList& dl, float timeSec, const SceneMap& map) const {
        if (!theme_) return;
        theme_->drawAmbient(dl, timeSec, map, souvenirs_);
        for (const auto& slot : active_) {
            float fade = computeFade(slot.elapsed, slot.vignette->durationSec());
            slot.vignette->draw(dl, timeSec, fade, map);
        }
    }

    size_t activeCount() const noexcept { return active_.size(); }

private:
    struct ActiveSlot {
        std::unique_ptr<Vignette> vignette;
        float elapsed = 0.0f;
    };

    std::unique_ptr<HolidayTheme> theme_;
    std::vector<std::unique_ptr<Vignette>> pool_;
    std::vector<ActiveSlot> active_;
    std::unordered_map<std::string, float> cooldowns_;
    WorldSouvenirs souvenirs_;
    size_t targetConcurrent_ = 6;

    static float computeFade(float elapsed, float dur) noexcept {
        const float fadeIn = std::clamp(elapsed / 2.2f, 0.0f, 1.0f);
        const float fadeOut = std::clamp((dur - elapsed) / 2.5f, 0.0f, 1.0f);
        return std::min(fadeIn, fadeOut);
    }

    void fillOpenSlots(const SceneMap& map, float timeSec) {
        (void)map;
        std::set<std::string> locked;
        for (const auto& s : active_) {
            for (const auto& fid : s.vignette->reservedFeatures()) locked.insert(fid);
        }

        for (size_t i = 0; i < pool_.size() && active_.size() < targetConcurrent_;) {
            const auto& v = pool_[i];
            auto cd = cooldowns_.find(v->id());
            if (cd != cooldowns_.end() && timeSec < cd->second) {
                ++i;
                continue;
            }
            bool conflict = false;
            for (const auto& fid : v->reservedFeatures()) {
                if (!fid.empty() && locked.count(fid)) {
                    conflict = true;
                    break;
                }
            }
            if (!conflict) {
                for (const auto& fid : v->reservedFeatures()) {
                    if (!fid.empty()) locked.insert(fid);
                }
                std::printf("[Director] Starting vignette '%s' (%s)\n", v->id().c_str(), v->category().c_str());
                active_.push_back({std::move(pool_[i]), 0.0f});
                pool_.erase(pool_.begin() + static_cast<ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
    }
};

} // namespace lm
