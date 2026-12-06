#pragma once
#include <memory>
#include <string>
#include <vector>

#include "renderer_gl.hpp"
#include "scene_map.hpp"

namespace lm {

// =============================================================================
// Pluggable Holiday Theme & Vignette Interface
// Ships flagship Winter/Holiday pack (--theme christmas) first; future holiday
// packs (--theme halloween, --theme autumn, etc.) implement this same contract.
// =============================================================================
struct PersistentOrnament {
    Vec2 pos{};
    int colorIdx = 0; // 0=red, 1=gold, 2=blue, 3=emerald
    float ageSec = 0.0f;
    float maxAgeSec = 240.0f;
    float phase = 0.0f;
    float sizePx = 22.0f;
};

struct WorldSouvenirs {
    std::vector<PersistentOrnament> ornaments;
    bool treeStarPlaced = false;
    Vec2 treeStarPos{};
};

class Vignette {
public:
    virtual ~Vignette() = default;
    virtual std::string id() const = 0;
    virtual std::string category() const = 0;
    virtual float durationSec() const = 0;
    virtual const std::vector<std::string>& reservedFeatures() const = 0;

    virtual void update(float dt, float timeSec, float fadeAlpha,
                        const SceneMap& map, WorldSouvenirs& souvenirs) = 0;
    virtual void draw(FrameDrawList& dl, float timeSec, float fadeAlpha,
                      const SceneMap& map) const = 0;
};

class HolidayTheme {
public:
    virtual ~HolidayTheme() = default;
    virtual std::string name() const = 0;
    virtual void initAmbient(const SceneMap& map) = 0;
    virtual void updateAmbient(float dt, float timeSec, const SceneMap& map, WorldSouvenirs& souvenirs) = 0;
    virtual void drawAmbient(FrameDrawList& dl, float timeSec, const SceneMap& map, const WorldSouvenirs& souvenirs) const = 0;
    virtual std::vector<std::unique_ptr<Vignette>> createAvailableVignettes(const SceneMap& map) const = 0;
};

} // namespace lm
