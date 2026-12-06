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
// Calm Ambient Ecosystem Director
// Coordinates persistent supply-chain stations + rotating ambient vignettes
// through the shared WorldBlackboard so characters have independent local goals
// while subtly reacting to passing tokens and neighboring characters.
// =============================================================================
class VignetteDirector {
public:
    void init(std::unique_ptr<HolidayTheme> theme, const SceneMap& map) {
        theme_ = std::move(theme);
        world_ = WorldBlackboard{};
        souvenirs_ = WorldSouvenirs{};
        theme_->initAmbient(map, world_, souvenirs_);
        pool_ = theme_->createAvailableVignettes(map);
        active_.clear();
        cooldowns_.clear();
        std::printf("[Director] Theme '%s' initialized with %zu house-matched stations/vignettes.\n",
                    theme_->name().c_str(), pool_.size());
        fillOpenSlots(map, 0.0f);
    }

    void update(float dt, float timeSec, const SceneMap& map) {
        if (!theme_) return;
        world_.beginFrame();
        theme_->updateAmbient(dt, timeSec, map, world_, souvenirs_);
        world_.updateSparks(dt);

        // Age resting ornaments & stacked presents gently so the house keeps evolving
        for (auto& t : world_.tokens) {
            if (t.stage == TokenStage::HUNG_IN_TREE || t.stage == TokenStage::STACKED_AT_GIFT_PILE) {
                t.ageSec += dt;
            }
        }
        std::erase_if(world_.tokens, [](const WorldToken& t) {
            return (t.stage == TokenStage::HUNG_IN_TREE || t.stage == TokenStage::STACKED_AT_GIFT_PILE) &&
                   t.ageSec >= t.maxAgeSec;
        });

        for (auto& slot : active_) {
            slot.elapsed += dt;
            float fade = computeFade(slot.elapsed, slot.vignette->durationSec());
            slot.vignette->update(dt, timeSec, fade, map, world_, souvenirs_);
        }

        bool retiredAny = false;
        for (auto it = active_.begin(); it != active_.end();) {
            float dur = it->vignette->durationSec();
            if (dur > 0.0f && it->elapsed >= dur) {
                cooldowns_[it->vignette->id()] = timeSec + 40.0f;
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
        theme_->drawAmbient(dl, timeSec, map, world_, souvenirs_);
        for (const auto& slot : active_) {
            float fade = computeFade(slot.elapsed, slot.vignette->durationSec());
            slot.vignette->draw(dl, timeSec, fade, map, world_);
        }
        // Draw shared physical tokens & subtle social reaction sparkles on top
        for (const auto& t : world_.tokens) {
            float alpha = 1.0f;
            if (t.stage == TokenStage::HUNG_IN_TREE || t.stage == TokenStage::STACKED_AT_GIFT_PILE) {
                alpha = std::min(std::clamp(t.ageSec / 1.2f, 0.0f, 1.0f),
                                 std::clamp((t.maxAgeSec - t.ageSec) / 4.0f, 0.0f, 1.0f));
            }
            t.draw(dl, timeSec, alpha);
        }
        world_.drawSparks(dl);
    }

    size_t activeCount() const noexcept { return active_.size(); }
    size_t tokenCount() const noexcept { return world_.tokens.size(); }

private:
    struct ActiveSlot {
        std::unique_ptr<Vignette> vignette;
        float elapsed = 0.0f;
    };

    std::unique_ptr<HolidayTheme> theme_;
    std::vector<std::unique_ptr<Vignette>> pool_;
    std::vector<ActiveSlot> active_;
    std::unordered_map<std::string, float> cooldowns_;
    WorldBlackboard world_;
    WorldSouvenirs souvenirs_;
    size_t targetConcurrent_ = 8;

    static float computeFade(float elapsed, float dur) noexcept {
        float fadeIn = std::clamp(elapsed / 1.6f, 0.0f, 1.0f);
        if (dur <= 0.0f) return fadeIn;
        float fadeOut = std::clamp((dur - elapsed) / 2.2f, 0.0f, 1.0f);
        return std::min(fadeIn, fadeOut);
    }

    void fillOpenSlots(const SceneMap& /*map*/, float timeSec) {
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
                std::printf("[Director] Activated '%s' (%s)\n", v->id().c_str(), v->category().c_str());
                active_.push_back({std::move(pool_[i]), 0.0f});
                pool_.erase(pool_.begin() + static_cast<ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
    }
};

} // namespace lm
