#pragma once
#include <GLES3/gl3.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "cpp26.hpp"
#include "png_io.hpp"
#include "scene_map.hpp"

// Compile-time embedded GLSL ES 3.00 shaders in .rodata
LM_EMBED_BINARY(puppet_vert, "shaders/puppet_quad.vert");
LM_EMBED_BINARY(puppet_frag, "shaders/puppet_quad.frag");
LM_EMBED_BINARY(ribbon_vert, "shaders/ribbon_rope.vert");
LM_EMBED_BINARY(ribbon_frag, "shaders/ribbon_rope.frag");
LM_EMBED_BINARY(particle_vert, "shaders/particle.vert");
LM_EMBED_BINARY(particle_frag, "shaders/particle.frag");
LM_EMBED_BINARY(blackout_vert, "shaders/blackout.vert");
LM_EMBED_BINARY(blackout_frag, "shaders/blackout.frag");
LM_EMBED_BINARY(pattern_frag, "shaders/pattern_gen.frag");

// Compile-time embedded 1024x1024 RGBA8 storybook part-atlases in .rodata
LM_EMBED_BINARY(atlas_elves_png, "assets/atlas_elves.png");
LM_EMBED_BINARY(atlas_gnomes_png, "assets/atlas_gnomes.png");
LM_EMBED_BINARY(atlas_wildlife_png, "assets/atlas_wildlife.png");
LM_EMBED_BINARY(atlas_icons_png, "assets/atlas_icons.png");
LM_EMBED_BINARY(atlas_props_png, "assets/atlas_props.png");

namespace lm {

enum AtlasLayer : uint32_t {
    ATLAS_ELVES = 0,
    ATLAS_GNOMES = 1,
    ATLAS_WILDLIFE = 2,
    ATLAS_ICONS = 3,
    ATLAS_PROPS = 4,
    ATLAS_COUNT = 5,
};

struct Color4 {
    float r = 1.0f, g = 1.0f, b = 1.0f, a = 1.0f;
};

struct PuppetInstance {
    float pos[2];     // Location 1
    float size[2];    // Location 2
    float angle;      // Location 3
    float uvRect[4];  // Location 4: (u0, v0, u1, v1)
    float tint[4];    // Location 5
    uint32_t layer;   // Location 6 (glVertexAttribIPointer!)
    float rim;        // Location 7
};

struct RibbonVertex {
    float pos[2];   // Location 0
    float color[4]; // Location 1
    float uv[2];    // Location 2
};

struct ParticleInstance {
    float pos[2];   // Location 1
    float radius;   // Location 2
    float color[4]; // Location 3
    float kind;     // Location 4: 0=snowflake, 1=bulb/halo, 2=star glint
};

inline std::array<float, 4> tileUV(int col, int row, bool flipX = false) noexcept {
    constexpr float step = 0.25f;
    constexpr float pad = 0.002f;
    float u0 = col * step + pad;
    float v0 = row * step + pad;
    float u1 = (col + 1) * step - pad;
    float v1 = (row + 1) * step - pad;
    if (flipX) return {u1, v0, u0, v1};
    return {u0, v0, u1, v1};
}

class FrameDrawList {
public:
    std::vector<RibbonVertex> bgRibbons;     // Pass 1: snow pillows, garlands, icicles, arches
    std::vector<PuppetInstance> puppets;     // Pass 2: 2.5D articulated characters & props
    std::vector<RibbonVertex> fgRibbons;     // Pass 3a: Verlet ropes, grappling cords, scarves
    std::vector<ParticleInstance> particles; // Pass 3b: snowflakes, fairy bulbs, lantern halos

    void clear() noexcept {
        bgRibbons.clear();
        puppets.clear();
        fgRibbons.clear();
        particles.clear();
    }

    void addSprite(Vec2 center, Vec2 size, float angleRad, uint32_t layer,
                   int tileCol, int tileRow, bool flipX = false,
                   Color4 tint = {1, 1, 1, 1}, float rim = 0.65f) {
        auto uv = tileUV(tileCol, tileRow, flipX);
        puppets.push_back({
            {center.x, center.y},
            {size.x, size.y},
            angleRad,
            {uv[0], uv[1], uv[2], uv[3]},
            {tint.r, tint.g, tint.b, tint.a},
            layer,
            rim,
        });
    }

    void addParticle(Vec2 pos, float radius, Color4 col, float kind) {
        particles.push_back({{pos.x, pos.y}, radius, {col.r, col.g, col.b, col.a}, kind});
    }

    // Emit a ribbon polyline (either into bgRibbons or fgRibbons)
    static void pushPolylineRibbon(std::vector<RibbonVertex>& dst,
                                   const std::vector<Vec2>& pts,
                                   float halfWidth,
                                   Color4 col,
                                   bool taperEnd = false) {
        if (pts.size() < 2) return;
        float distAcc = 0.0f;
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            Vec2 a = pts[i];
            Vec2 b = pts[i + 1];
            Vec2 d = b - a;
            float seg = length(d);
            if (seg < 1e-3f) continue;
            Vec2 n{-d.y / seg, d.x / seg};

            float t0 = static_cast<float>(i) / static_cast<float>(pts.size() - 1);
            float t1 = static_cast<float>(i + 1) / static_cast<float>(pts.size() - 1);
            float w0 = taperEnd ? halfWidth * (1.0f - 0.85f * t0) : halfWidth;
            float w1 = taperEnd ? halfWidth * (1.0f - 0.85f * t1) : halfWidth;

            Vec2 aL = a - n * w0, aR = a + n * w0;
            Vec2 bL = b - n * w1, bR = b + n * w1;

            float u0 = distAcc * 0.05f;
            float u1 = (distAcc + seg) * 0.05f;
            distAcc += seg;

            RibbonVertex v0{{aL.x, aL.y}, {col.r, col.g, col.b, col.a}, {u0, 0.0f}};
            RibbonVertex v1{{aR.x, aR.y}, {col.r, col.g, col.b, col.a}, {u0, 1.0f}};
            RibbonVertex v2{{bL.x, bL.y}, {col.r, col.g, col.b, col.a}, {u1, 0.0f}};
            RibbonVertex v3{{bR.x, bR.y}, {col.r, col.g, col.b, col.a}, {u1, 1.0f}};

            dst.push_back(v0); dst.push_back(v1); dst.push_back(v2);
            dst.push_back(v2); dst.push_back(v1); dst.push_back(v3);
        }
    }

    // Emit a gravity-vertical crystalline icicle hanging straight down (+Y) from `top`
    void addGravityIcicle(Vec2 top, float halfBaseW, float lengthPx, Color4 col) {
        Vec2 pL{top.x - halfBaseW, top.y};
        Vec2 pR{top.x + halfBaseW, top.y};
        Vec2 tip{top.x, top.y + lengthPx};
        Color4 tipCol{col.r * 1.1f, col.g * 1.1f, 1.0f, col.a * 0.65f};
        bgRibbons.push_back({{pL.x, pL.y}, {col.r, col.g, col.b, col.a}, {0.0f, 0.1f}});
        bgRibbons.push_back({{pR.x, pR.y}, {col.r, col.g, col.b, col.a}, {0.0f, 0.9f}});
        bgRibbons.push_back({{tip.x, tip.y}, {tipCol.r, tipCol.g, tipCol.b, tipCol.a}, {1.0f, 0.5f}});
    }

    // Emit a soft scalloped snow pillow sitting ON TOP of a flat or sloped ledge
    void addSnowPillow(const Polyline& pl, float thicknessPx, Color4 col = {0.92f, 0.96f, 1.0f, 0.92f}) {
        if (pl.points.size() < 2) return;
        const int steps = std::clamp(static_cast<int>(pl.lengthPx / 14.0f), 6, 96);
        std::vector<Vec2> ridge;
        ridge.reserve(static_cast<size_t>(steps + 1));
        for (int i = 0; i <= steps; ++i) {
            float t = static_cast<float>(i) / static_cast<float>(steps);
            Vec2 base = pl.sample(t);
            // Taper smoothly at the ledge ends + subtle pillow undulation
            float endTaper = std::sin(t * 3.14159265f);
            float mound = 0.72f + 0.28f * std::sin(t * 17.0f + base.x * 0.02f);
            float h = thicknessPx * (0.25f + 0.75f * std::pow(endTaper, 0.45f)) * mound;
            ridge.push_back({base.x, base.y - h * 0.55f});
        }
        pushPolylineRibbon(bgRibbons, ridge, thicknessPx * 0.52f, col, false);
    }
};

class RendererGL {
public:
    int width = 1920;
    int height = 1080;

    bool init(int w, int h) {
        width = w;
        height = h;

        progPuppet_ = linkProgram("puppet", embedded_puppet_vert_str(), embedded_puppet_frag_str());
        progRibbon_ = linkProgram("ribbon", embedded_ribbon_vert_str(), embedded_ribbon_frag_str());
        progParticle_ = linkProgram("particle", embedded_particle_vert_str(), embedded_particle_frag_str());
        progBlackout_ = linkProgram("blackout", embedded_blackout_vert_str(), embedded_blackout_frag_str());
        progPattern_ = linkProgram("pattern", embedded_blackout_vert_str(), embedded_pattern_frag_str());

        if (!loadEmbeddedAtlases()) return false;
        setupGeometry();
        return true;
    }

    void uploadBlackoutMask(const ImageBuffer& mask) {
        if (texBlackout_ == 0) glGenTextures(1, &texBlackout_);
        glBindTexture(GL_TEXTURE_2D, texBlackout_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        if (mask.valid() && mask.channels == 1) {
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, mask.width, mask.height, 0,
                         GL_RED, GL_UNSIGNED_BYTE, mask.pixels.data());
        } else {
            uint8_t zero = 0;
            glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 1, 1, 0, GL_RED, GL_UNSIGNED_BYTE, &zero);
        }
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    void uploadDebugPbnImage(const ImageBuffer& img) {
        if (!img.valid() || img.channels != 3) return;
        if (texDebugPbn_ == 0) glGenTextures(1, &texDebugPbn_);
        glBindTexture(GL_TEXTURE_2D, texDebugPbn_);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, img.width, img.height, 0,
                     GL_RGB, GL_UNSIGNED_BYTE, img.pixels.data());
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    // Render all 4 diorama passes in strict architectural order, ending with
    // MANDATORY Pass 4 #000000 window-glass & sky_void blackout!
    void renderFrame(const FrameDrawList& dl) {
        glViewport(0, 0, width, height);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        // Pass 1: Architectural FX (snow pillows, gravity-vertical icicles, garlands)
        drawRibbons(dl.bgRibbons);

        // Pass 2: Instanced 2.5D Illustrated Storybook Puppets & Props
        drawPuppets(dl.puppets);

        // Pass 3a: Foreground Verlet Ropes, Grappling Lines & Ribbons
        drawRibbons(dl.fgRibbons);

        // Pass 3b: Soft Additive/Premultiplied Snowflakes, Warm Fairy Bulbs & Sparkles
        glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        drawParticles(dl.particles);

        // Pass 4: MANDATORY FINAL #000000 BLACKOUT MASK (window_pane + sky_void)
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        drawBlackoutPass();

        glDisable(GL_BLEND);
    }

    // GPU Gray-Code stripe or solid dark/lit pattern pass for live scanning
    void renderScanPattern(int mode, int bitIdx, int invert) {
        glViewport(0, 0, width, height);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glUseProgram(progPattern_);
        glUniform1i(glGetUniformLocation(progPattern_, "u_mode"), mode);
        glUniform1i(glGetUniformLocation(progPattern_, "u_bit"), bitIdx);
        glUniform1i(glGetUniformLocation(progPattern_, "u_invert"), invert);
        glUniform2f(glGetUniformLocation(progPattern_, "u_resolution"), float(width), float(height));
        glBindVertexArray(vaoFullscreen_);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindVertexArray(0);
    }

    // Render a single black-bordered AprilTag bitmap (copied from butterfly's overlay pattern)
    void renderSolidColor(float r, float g, float b) {
        glViewport(0, 0, width, height);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);
        glClearColor(r, g, b, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
    }

    void destroy() {
        if (texAtlases_) glDeleteTextures(1, &texAtlases_);
        if (texBlackout_) glDeleteTextures(1, &texBlackout_);
        if (texDebugPbn_) glDeleteTextures(1, &texDebugPbn_);
        if (progPuppet_) glDeleteProgram(progPuppet_);
        if (progRibbon_) glDeleteProgram(progRibbon_);
        if (progParticle_) glDeleteProgram(progParticle_);
        if (progBlackout_) glDeleteProgram(progBlackout_);
        if (progPattern_) glDeleteProgram(progPattern_);
    }

private:
    GLuint progPuppet_ = 0;
    GLuint progRibbon_ = 0;
    GLuint progParticle_ = 0;
    GLuint progBlackout_ = 0;
    GLuint progPattern_ = 0;

    GLuint texAtlases_ = 0;
    GLuint texBlackout_ = 0;
    GLuint texDebugPbn_ = 0;

    GLuint vaoQuad_ = 0, vboQuad_ = 0;
    GLuint vaoPuppet_ = 0, vboPuppetInst_ = 0;
    GLuint vaoParticle_ = 0, vboParticleInst_ = 0;
    GLuint vaoRibbon_ = 0, vboRibbon_ = 0;
    GLuint vaoFullscreen_ = 0, vboFullscreen_ = 0;

    size_t capPuppet_ = 0;
    size_t capParticle_ = 0;
    size_t capRibbon_ = 0;

    static GLuint compileShader(GLenum type, const char* label, std::string_view src) {
        std::string s(src);
        const char* c = s.c_str();
        GLuint sh = glCreateShader(type);
        glShaderSource(sh, 1, &c, nullptr);
        glCompileShader(sh);
        GLint ok = GL_FALSE;
        glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
        if (ok != GL_TRUE) {
            char log[2048];
            glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
            std::fprintf(stderr, "[GLES3] Shader compile error (%s):\n%s\n", label, log);
            std::exit(EXIT_FAILURE);
        }
        return sh;
    }

    static GLuint linkProgram(const char* name, std::string_view vsSrc, std::string_view fsSrc) {
        GLuint vs = compileShader(GL_VERTEX_SHADER, name, vsSrc);
        GLuint fs = compileShader(GL_FRAGMENT_SHADER, name, fsSrc);
        GLuint p = glCreateProgram();
        glAttachShader(p, vs);
        glAttachShader(p, fs);
        glLinkProgram(p);
        GLint ok = GL_FALSE;
        glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (ok != GL_TRUE) {
            char log[2048];
            glGetProgramInfoLog(p, sizeof(log), nullptr, log);
            std::fprintf(stderr, "[GLES3] Program link error (%s):\n%s\n", name, log);
            std::exit(EXIT_FAILURE);
        }
        glDeleteShader(vs);
        glDeleteShader(fs);
        return p;
    }

    bool loadEmbeddedAtlases() {
        const std::span<const uint8_t> blobs[ATLAS_COUNT] = {
            embedded_atlas_elves_png(),
            embedded_atlas_gnomes_png(),
            embedded_atlas_wildlife_png(),
            embedded_atlas_icons_png(),
            embedded_atlas_props_png(),
        };

        glGenTextures(1, &texAtlases_);
        glBindTexture(GL_TEXTURE_2D_ARRAY, texAtlases_);
        glTexStorage3D(GL_TEXTURE_2D_ARRAY, 5, GL_RGBA8, 1024, 1024, ATLAS_COUNT);

        for (uint32_t layer = 0; layer < ATLAS_COUNT; ++layer) {
            ImageBuffer img;
            if (!decodePngRgbaFromMemory(blobs[layer], img) || img.width != 1024 || img.height != 1024) {
                std::fprintf(stderr, "[Renderer] Failed to decode embedded atlas layer %u\n", layer);
                return false;
            }
            glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, 0, static_cast<GLint>(layer),
                            1024, 1024, 1, GL_RGBA, GL_UNSIGNED_BYTE, img.pixels.data());
        }
        glGenerateMipmap(GL_TEXTURE_2D_ARRAY);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glBindTexture(GL_TEXTURE_2D_ARRAY, 0);
        return true;
    }

    void setupGeometry() {
        const float unitQuad[12] = {
            -0.5f, -0.5f,  0.5f, -0.5f,  0.5f,  0.5f,
            -0.5f, -0.5f,  0.5f,  0.5f, -0.5f,  0.5f,
        };
        glGenBuffers(1, &vboQuad_);
        glBindBuffer(GL_ARRAY_BUFFER, vboQuad_);
        glBufferData(GL_ARRAY_BUFFER, sizeof(unitQuad), unitQuad, GL_STATIC_DRAW);

        // Puppet instanced VAO
        glGenVertexArrays(1, &vaoPuppet_);
        glGenBuffers(1, &vboPuppetInst_);
        glBindVertexArray(vaoPuppet_);
        glBindBuffer(GL_ARRAY_BUFFER, vboQuad_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

        glBindBuffer(GL_ARRAY_BUFFER, vboPuppetInst_);
        const GLsizei ps = static_cast<GLsizei>(sizeof(PuppetInstance));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, ps, reinterpret_cast<void*>(offsetof(PuppetInstance, pos)));
        glVertexAttribDivisor(1, 1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, ps, reinterpret_cast<void*>(offsetof(PuppetInstance, size)));
        glVertexAttribDivisor(2, 1);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, ps, reinterpret_cast<void*>(offsetof(PuppetInstance, angle)));
        glVertexAttribDivisor(3, 1);
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, ps, reinterpret_cast<void*>(offsetof(PuppetInstance, uvRect)));
        glVertexAttribDivisor(4, 1);
        glEnableVertexAttribArray(5);
        glVertexAttribPointer(5, 4, GL_FLOAT, GL_FALSE, ps, reinterpret_cast<void*>(offsetof(PuppetInstance, tint)));
        glVertexAttribDivisor(5, 1);
        glEnableVertexAttribArray(6);
        glVertexAttribIPointer(6, 1, GL_UNSIGNED_INT, ps, reinterpret_cast<void*>(offsetof(PuppetInstance, layer)));
        glVertexAttribDivisor(6, 1);
        glEnableVertexAttribArray(7);
        glVertexAttribPointer(7, 1, GL_FLOAT, GL_FALSE, ps, reinterpret_cast<void*>(offsetof(PuppetInstance, rim)));
        glVertexAttribDivisor(7, 1);

        // Particle instanced VAO
        glGenVertexArrays(1, &vaoParticle_);
        glGenBuffers(1, &vboParticleInst_);
        glBindVertexArray(vaoParticle_);
        glBindBuffer(GL_ARRAY_BUFFER, vboQuad_);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

        glBindBuffer(GL_ARRAY_BUFFER, vboParticleInst_);
        const GLsizei pcs = static_cast<GLsizei>(sizeof(ParticleInstance));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, pcs, reinterpret_cast<void*>(offsetof(ParticleInstance, pos)));
        glVertexAttribDivisor(1, 1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, pcs, reinterpret_cast<void*>(offsetof(ParticleInstance, radius)));
        glVertexAttribDivisor(2, 1);
        glEnableVertexAttribArray(3);
        glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, pcs, reinterpret_cast<void*>(offsetof(ParticleInstance, color)));
        glVertexAttribDivisor(3, 1);
        glEnableVertexAttribArray(4);
        glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, pcs, reinterpret_cast<void*>(offsetof(ParticleInstance, kind)));
        glVertexAttribDivisor(4, 1);

        // Ribbon VAO
        glGenVertexArrays(1, &vaoRibbon_);
        glGenBuffers(1, &vboRibbon_);
        glBindVertexArray(vaoRibbon_);
        glBindBuffer(GL_ARRAY_BUFFER, vboRibbon_);
        const GLsizei rs = static_cast<GLsizei>(sizeof(RibbonVertex));
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, rs, reinterpret_cast<void*>(offsetof(RibbonVertex, pos)));
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, rs, reinterpret_cast<void*>(offsetof(RibbonVertex, color)));
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, rs, reinterpret_cast<void*>(offsetof(RibbonVertex, uv)));

        // Fullscreen NDC quad VAO (blackout & scan pattern passes)
        const float fsQuad[12] = {
            -1.0f, -1.0f,  1.0f, -1.0f,  1.0f,  1.0f,
            -1.0f, -1.0f,  1.0f,  1.0f, -1.0f,  1.0f,
        };
        glGenVertexArrays(1, &vaoFullscreen_);
        glGenBuffers(1, &vboFullscreen_);
        glBindVertexArray(vaoFullscreen_);
        glBindBuffer(GL_ARRAY_BUFFER, vboFullscreen_);
        glBufferData(GL_ARRAY_BUFFER, sizeof(fsQuad), fsQuad, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);

        glBindVertexArray(0);
    }

    void drawRibbons(const std::vector<RibbonVertex>& verts) {
        if (verts.empty()) return;
        glUseProgram(progRibbon_);
        glUniform2f(glGetUniformLocation(progRibbon_, "u_resolution"), float(width), float(height));
        glBindVertexArray(vaoRibbon_);
        glBindBuffer(GL_ARRAY_BUFFER, vboRibbon_);
        if (verts.size() > capRibbon_) {
            capRibbon_ = std::max(verts.size(), capRibbon_ * 2 + 256);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capRibbon_ * sizeof(RibbonVertex)), nullptr, GL_DYNAMIC_DRAW);
        }
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(verts.size() * sizeof(RibbonVertex)), verts.data());
        glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(verts.size()));
        glBindVertexArray(0);
    }

    void drawPuppets(const std::vector<PuppetInstance>& inst) {
        if (inst.empty()) return;
        glUseProgram(progPuppet_);
        glUniform2f(glGetUniformLocation(progPuppet_, "u_resolution"), float(width), float(height));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D_ARRAY, texAtlases_);
        glUniform1i(glGetUniformLocation(progPuppet_, "u_atlases"), 0);

        glBindVertexArray(vaoPuppet_);
        glBindBuffer(GL_ARRAY_BUFFER, vboPuppetInst_);
        if (inst.size() > capPuppet_) {
            capPuppet_ = std::max(inst.size(), capPuppet_ * 2 + 128);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capPuppet_ * sizeof(PuppetInstance)), nullptr, GL_DYNAMIC_DRAW);
        }
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(inst.size() * sizeof(PuppetInstance)), inst.data());
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(inst.size()));
        glBindVertexArray(0);
    }

    void drawParticles(const std::vector<ParticleInstance>& inst) {
        if (inst.empty()) return;
        glUseProgram(progParticle_);
        glUniform2f(glGetUniformLocation(progParticle_, "u_resolution"), float(width), float(height));
        glBindVertexArray(vaoParticle_);
        glBindBuffer(GL_ARRAY_BUFFER, vboParticleInst_);
        if (inst.size() > capParticle_) {
            capParticle_ = std::max(inst.size(), capParticle_ * 2 + 256);
            glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capParticle_ * sizeof(ParticleInstance)), nullptr, GL_DYNAMIC_DRAW);
        }
        glBufferSubData(GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr>(inst.size() * sizeof(ParticleInstance)), inst.data());
        glDrawArraysInstanced(GL_TRIANGLES, 0, 6, static_cast<GLsizei>(inst.size()));
        glBindVertexArray(0);
    }

    void drawBlackoutPass() {
        if (texBlackout_ == 0) return;
        glUseProgram(progBlackout_);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, texBlackout_);
        glUniform1i(glGetUniformLocation(progBlackout_, "u_blackout_mask"), 0);
        glBindVertexArray(vaoFullscreen_);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindVertexArray(0);
    }
};

} // namespace lm
