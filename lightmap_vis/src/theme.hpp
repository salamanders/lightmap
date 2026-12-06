#pragma once
#include <memory>
#include <string>
#include <vector>

#include "renderer_gl.hpp"
#include "scene_map.hpp"
#include "world_sim.hpp"

namespace lm {

// =============================================================================
// Pluggable Holiday Theme & Vignette/Station Interface
// Supports both standalone Vignettes and interconnected Blue-Ball-Machine
// Stations communicating via the shared WorldBlackboard.
// =============================================================================
struct WorldSouvenirs {
    bool treeStarPlaced = false;
    Vec2 treeStarPos{};
};

class Vignette {
public:
    virtual ~Vignette() = default;
    virtual std::string id() const = 0;
    virtual std::string category() const = 0;
    virtual float durationSec() const = 0; // <= 0 means persistent living station
    virtual const std::vector<std::string>& reservedFeatures() const = 0;

    virtual void update(float dt, float timeSec, float fadeAlpha,
                        const SceneMap& map, WorldBlackboard& world, WorldSouvenirs& souvenirs) = 0;
    virtual void draw(FrameDrawList& dl, float timeSec, float fadeAlpha,
                      const SceneMap& map, const WorldBlackboard& world) const = 0;
};

class HolidayTheme {
public:
    virtual ~HolidayTheme() = default;
    virtual std::string name() const = 0;
    virtual void initAmbient(const SceneMap& map, WorldBlackboard& world, WorldSouvenirs& souvenirs) = 0;
    virtual void updateAmbient(float dt, float timeSec, const SceneMap& map,
                               WorldBlackboard& world, WorldSouvenirs& souvenirs) = 0;
    virtual void drawAmbient(FrameDrawList& dl, float timeSec, const SceneMap& map,
                             const WorldBlackboard& world, const WorldSouvenirs& souvenirs) const = 0;
    virtual std::vector<std::unique_ptr<Vignette>> createAvailableVignettes(const SceneMap& map) const = 0;
};

} // namespace lm
