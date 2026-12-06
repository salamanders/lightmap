#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <fcntl.h>
#include <gbm.h>
#include <unistd.h>

#ifdef LIGHTMAP_USE_RAYLIB_DRM
#include <raylib.h>
#endif

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "director.hpp"
#include "png_io.hpp"
#include "renderer_gl.hpp"
#include "scanner.hpp"
#include "scene_map.hpp"
#include "themes/christmas/christmas_theme.hpp"

namespace {

volatile std::sig_atomic_t g_keepRunning = 1;

void handleSignal(int) { g_keepRunning = 0; }

// Headless EGL/GLES3 context: tries DRM/GBM render node first (Pi 4B hardware),
// then falls back seamlessly to EGL_PLATFORM_SURFACELESS_MESA + 1920x1080 FBO
// (for x86_64 CI / headless software llvmpipe verification).
struct HeadlessEglContext {
    int drmFd = -1;
    gbm_device* gbmDev = nullptr;
    gbm_surface* gbmSurf = nullptr;
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLContext context = EGL_NO_CONTEXT;
    EGLSurface surface = EGL_NO_SURFACE;
    GLuint fbo = 0;
    GLuint colorTex = 0;
    bool usingFbo = false;

    bool init(int width, int height) {
        if (initGbm(width, height)) return true;
        return initSurfaceless(width, height);
    }

    bool initGbm(int width, int height) {
        const char* nodes[] = {"/dev/dri/renderD128", "/dev/dri/card0", "/dev/dri/card1"};
        for (const char* p : nodes) {
            drmFd = open(p, O_RDWR | O_CLOEXEC);
            if (drmFd >= 0) {
                gbmDev = gbm_create_device(drmFd);
                if (gbmDev) {
                    std::printf("[Headless] Opened DRM render node: %s\n", p);
                    break;
                }
                close(drmFd);
                drmFd = -1;
            }
        }
        if (!gbmDev) return false;

        gbmSurf = gbm_surface_create(gbmDev, static_cast<uint32_t>(width), static_cast<uint32_t>(height),
                                     GBM_FORMAT_ARGB8888, GBM_BO_USE_RENDERING);
        if (!gbmSurf) return false;

        display = eglGetDisplay(reinterpret_cast<EGLNativeDisplayType>(gbmDev));
        if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr)) return false;
        eglBindAPI(EGL_OPENGL_ES_API);

        const EGLint cfgAttribs[] = {
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
            EGL_NONE
        };
        EGLConfig cfg = nullptr;
        EGLint numCfgs = 0;
        if (!eglChooseConfig(display, cfgAttribs, &cfg, 1, &numCfgs) || numCfgs == 0) return false;

        const EGLint ctxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context = eglCreateContext(display, cfg, EGL_NO_CONTEXT, ctxAttribs);
        if (context == EGL_NO_CONTEXT) return false;

        surface = eglCreateWindowSurface(display, cfg, reinterpret_cast<EGLNativeWindowType>(gbmSurf), nullptr);
        if (surface == EGL_NO_SURFACE) return false;
        return eglMakeCurrent(display, surface, surface, context) == EGL_TRUE;
    }

    bool initSurfaceless(int width, int height) {
        auto getPlatformDisplay = reinterpret_cast<PFNEGLGETPLATFORMDISPLAYEXTPROC>(
            eglGetProcAddress("eglGetPlatformDisplayEXT"));
        if (getPlatformDisplay) {
            display = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, nullptr);
        }
        if (display == EGL_NO_DISPLAY) {
            display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        }
        if (display == EGL_NO_DISPLAY || !eglInitialize(display, nullptr, nullptr)) return false;
        eglBindAPI(EGL_OPENGL_ES_API);

        const EGLint cfgAttribs[] = {
            EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
            EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT,
            EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
            EGL_NONE
        };
        EGLConfig cfg = nullptr;
        EGLint numCfgs = 0;
        if (!eglChooseConfig(display, cfgAttribs, &cfg, 1, &numCfgs) || numCfgs == 0) {
            std::fprintf(stderr, "[Headless] eglChooseConfig failed (err=0x%x)\n", eglGetError());
            return false;
        }

        const EGLint ctxAttribs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        context = eglCreateContext(display, cfg, EGL_NO_CONTEXT, ctxAttribs);
        if (context == EGL_NO_CONTEXT) {
            std::fprintf(stderr, "[Headless] eglCreateContext failed (err=0x%x)\n", eglGetError());
            return false;
        }

        const EGLint pbAttribs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
        surface = eglCreatePbufferSurface(display, cfg, pbAttribs);
        if (eglMakeCurrent(display, surface, surface, context) != EGL_TRUE) {
            // Fallback for drivers supporting KHR_surfaceless_context directly
            if (eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, context) != EGL_TRUE) {
                std::fprintf(stderr, "[Headless] eglMakeCurrent failed (err=0x%x)\n", eglGetError());
                return false;
            }
        }

        // Create offscreen 1920x1080 RGBA8 FBO
        glGenTextures(1, &colorTex);
        glBindTexture(GL_TEXTURE_2D, colorTex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);

        glGenFramebuffers(1, &fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTex, 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            std::fprintf(stderr, "[Headless] Offscreen FBO incomplete.\n");
            return false;
        }
        usingFbo = true;
        std::printf("[Headless] Initialized EGL Surfaceless GLES 3.0 FBO (%dx%d, renderer=%s)\n",
                    width, height, reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
        return true;
    }

    void swap() {
        if (usingFbo) {
            glFinish();
        } else if (display != EGL_NO_DISPLAY && surface != EGL_NO_SURFACE) {
            eglSwapBuffers(display, surface);
            if (gbmSurf) {
                gbm_bo* bo = gbm_surface_lock_front_buffer(gbmSurf);
                if (bo) gbm_surface_release_buffer(gbmSurf, bo);
            }
        }
    }

    void destroy() {
        if (fbo) glDeleteFramebuffers(1, &fbo);
        if (colorTex) glDeleteTextures(1, &colorTex);
        if (display != EGL_NO_DISPLAY) {
            eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
            if (surface != EGL_NO_SURFACE) eglDestroySurface(display, surface);
            if (context != EGL_NO_CONTEXT) eglDestroyContext(display, context);
            eglTerminate(display);
        }
        if (gbmSurf) gbm_surface_destroy(gbmSurf);
        if (gbmDev) gbm_device_destroy(gbmDev);
        if (drmFd >= 0) close(drmFd);
    }
};

bool hasConnectedDrmDisplay(std::string* outPath = nullptr) {
    const char* paths[] = {
        "/sys/class/drm/card0-HDMI-A-1/status", "/sys/class/drm/card0-HDMI-A-2/status",
        "/sys/class/drm/card1-HDMI-A-1/status", "/sys/class/drm/card1-HDMI-A-2/status",
        "/sys/class/drm/card2-HDMI-A-1/status", "/sys/class/drm/card2-HDMI-A-2/status",
    };
    for (const char* p : paths) {
        std::ifstream ifs(p);
        std::string s;
        if (ifs && (ifs >> s) && s == "connected") {
            if (outPath) *outPath = p;
            return true;
        }
    }
    return false;
}

std::string defaultCacheDir() {
    const char* home = std::getenv("HOME");
    if (home && home[0] != '\0') return std::string(home) + "/.local/share/lightmap/cache";
    return "/tmp/lightmap_cache";
}

std::string resolveAnalyzerScript(const char* argv0) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path exeDir = fs::weakly_canonical(fs::path(argv0), ec).parent_path();
    const fs::path candidates[] = {
        exeDir / ".." / "analyzer" / "analyze_scan.py",
        fs::current_path() / "analyzer" / "analyze_scan.py",
        fs::current_path() / ".." / "analyzer" / "analyze_scan.py",
    };
    for (const auto& c : candidates) {
        if (fs::exists(c, ec)) return fs::weakly_canonical(c, ec).string();
    }
    return "../analyzer/analyze_scan.py";
}

} // namespace

int main(int argc, char** argv) {
    std::string themeName = "christmas";
    std::string cacheDir = defaultCacheDir();
    std::string simHousePreset;
    std::string screenshotPath;
    std::string dumpSeqDir;
    int dumpStride = 6;
    bool forceRescan = false;
    bool offlineScan = false;
    bool forceHeadless = false;
    bool waitHardware = false;
    int maxFrames = 0;

    for (int i = 1; i < argc; ++i) {
        std::string_view arg{argv[i]};
        if (arg == "--theme" && i + 1 < argc) {
            themeName = argv[++i];
        } else if (arg == "--cache-dir" && i + 1 < argc) {
            cacheDir = argv[++i];
        } else if (arg == "--sim-house" && i + 1 < argc) {
            simHousePreset = argv[++i];
        } else if (arg == "--rescan") {
            forceRescan = true;
        } else if (arg == "--offline-scan") {
            offlineScan = true;
        } else if (arg == "--headless") {
            forceHeadless = true;
        } else if (arg == "--wait-hardware") {
            waitHardware = true;
        } else if (arg == "--frames" && i + 1 < argc) {
            maxFrames = std::atoi(argv[++i]);
        } else if (arg == "--screenshot" && i + 1 < argc) {
            screenshotPath = argv[++i];
        } else if (arg == "--dump-seq" && i + 1 < argc) {
            dumpSeqDir = argv[++i];
        } else if (arg == "--dump-stride" && i + 1 < argc) {
            dumpStride = std::max(1, std::atoi(argv[++i]));
        }
    }

    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    int renderW = 1920;
    int renderH = 1080;
    bool usingHeadless = false;
    HeadlessEglContext headlessCtx;

    if (waitHardware && !forceHeadless) {
        std::string drmPath;
        bool printed = false;
        while (g_keepRunning && !hasConnectedDrmDisplay(&drmPath)) {
            if (!printed) {
                std::printf("[Boot] Waiting for projector on HDMI-A-1 / HDMI-A-2...\n");
                std::fflush(stdout);
                printed = true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
    }

#ifdef LIGHTMAP_USE_RAYLIB_DRM
    bool drmConnected = (!forceHeadless) && hasConnectedDrmDisplay();
    if (drmConnected) {
        SetTraceLogLevel(LOG_WARNING);
        SetConfigFlags(FLAG_VSYNC_HINT);
        InitWindow(1920, 1080, "lightmap Holiday Projection Diorama");
        if (IsWindowReady()) {
            HideCursor();
            renderW = GetRenderWidth() > 0 ? GetRenderWidth() : 1920;
            renderH = GetRenderHeight() > 0 ? GetRenderHeight() : 1080;
        } else {
            drmConnected = false;
        }
    }
    if (!drmConnected) {
        if (!headlessCtx.init(renderW, renderH)) {
            std::fprintf(stderr, "[ERROR] Failed to initialize headless EGL/GLES3 context.\n");
            return EXIT_FAILURE;
        }
        usingHeadless = true;
    }
#else
    if (!headlessCtx.init(renderW, renderH)) {
        std::fprintf(stderr, "[ERROR] Failed to initialize headless EGL/GLES3 context.\n");
        return EXIT_FAILURE;
    }
    usingHeadless = true;
#endif

    auto swapDisplay = [&]() {
        if (usingHeadless) {
            headlessCtx.swap();
        } else {
#ifdef LIGHTMAP_USE_RAYLIB_DRM
            EndDrawing();
            BeginDrawing();
#endif
        }
    };

    lm::RendererGL renderer;
    if (!renderer.init(renderW, renderH)) {
        std::fprintf(stderr, "[ERROR] Failed to initialize GLES 3.0 RendererGL.\n");
        return EXIT_FAILURE;
    }

    // -------------------------------------------------------------------------
    // Phase A vs Phase B Cache-First Boot Rule:
    // - If --sim-house is passed: run virtual 3D house scan into cacheDir.
    // - Else if cache exists and NOT --rescan: load immediately (ZERO webcam!).
    // - Else: run one-time live webcam Gray-Code + Gemini scan into cacheDir.
    // -------------------------------------------------------------------------
    const std::string analyzerPath = resolveAnalyzerScript(argv[0]);
    lm::SceneMap sceneMap;
    bool hasCache = std::filesystem::exists(std::filesystem::path(cacheDir) / "scene_map.json");

    if (!simHousePreset.empty()) {
        if (!hasCache || forceRescan) {
            if (!lm::runSimHouseScan(simHousePreset, cacheDir, analyzerPath, offlineScan)) {
                std::fprintf(stderr, "[ERROR] Virtual house scan failed.\n");
                return EXIT_FAILURE;
            }
        }
    } else if (!hasCache || forceRescan) {
        std::printf("[Boot] %s; starting one-time autonomous house scan...\n",
                    forceRescan ? "--rescan requested" : "No cached house map found");
        if (!lm::runLiveHouseScan(renderer, cacheDir, analyzerPath, offlineScan, swapDisplay)) {
            std::fprintf(stderr, "[ERROR] Live house scan failed.\n");
            return EXIT_FAILURE;
        }
    } else {
        std::printf("[Boot] Cached house map found in %s — launching show immediately (webcam unplugged mode).\n",
                    cacheDir.c_str());
    }

    if (!sceneMap.loadFromCacheDir(cacheDir)) {
        std::fprintf(stderr, "[ERROR] Failed to load scene_map.json from %s.\n", cacheDir.c_str());
        return EXIT_FAILURE;
    }

    renderer.uploadBlackoutMask(sceneMap.blackoutMask);
    if (sceneMap.previewPbn.valid()) renderer.uploadDebugPbnImage(sceneMap.previewPbn);

    // Instantiate pluggable Holiday Theme
    std::unique_ptr<lm::HolidayTheme> theme;
    if (themeName == "christmas") {
        theme = std::make_unique<lm::christmas::ChristmasTheme>();
    } else {
        std::fprintf(stderr, "[WARN] Unknown theme '%s'; defaulting to 'christmas'.\n", themeName.c_str());
        theme = std::make_unique<lm::christmas::ChristmasTheme>();
    }

    lm::VignetteDirector director;
    director.init(std::move(theme), sceneMap);

    lm::FrameDrawList drawList;
    const float fixedDt = 1.0f / 60.0f;
    float simTime = 0.0f;
    int frame = 0;

    std::vector<uint8_t> seqBuf;
    int dumpedIdx = 0;
    if (!dumpSeqDir.empty()) {
        std::filesystem::create_directories(dumpSeqDir);
        seqBuf.resize(static_cast<size_t>(renderW) * renderH * 4);
    }

    auto tStart = std::chrono::steady_clock::now();
    while (g_keepRunning && (maxFrames == 0 || frame < maxFrames)) {
#ifdef LIGHTMAP_USE_RAYLIB_DRM
        if (!usingHeadless && WindowShouldClose()) break;
        if (!usingHeadless) BeginDrawing();
#endif
        simTime += fixedDt;
        director.update(fixedDt, simTime, sceneMap);

        drawList.clear();
        director.draw(drawList, simTime, sceneMap);
        renderer.renderFrame(drawList);

        if (!dumpSeqDir.empty() && (frame % dumpStride) == 0) {
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadPixels(0, 0, renderW, renderH, GL_RGBA, GL_UNSIGNED_BYTE, seqBuf.data());
            char fname[64];
            std::snprintf(fname, sizeof(fname), "frame_%04d.png", dumpedIdx++);
            lm::savePngFile((std::filesystem::path(dumpSeqDir) / fname).string(),
                            renderW, renderH, 4, seqBuf.data(), true);
        }

        if (!usingHeadless) {
#ifdef LIGHTMAP_USE_RAYLIB_DRM
            EndDrawing();
#endif
        } else {
            headlessCtx.swap();
        }
        ++frame;
    }
    auto tEnd = std::chrono::steady_clock::now();
    double elapsedSec = std::chrono::duration<double>(tEnd - tStart).count();
    std::printf("[Show] Rendered %d frames in %.2fs (%.1f FPS) | active_stations=%zu | tokens=%zu | puppets=%zu | particles=%zu\n",
                frame, elapsedSec, elapsedSec > 0.0 ? frame / elapsedSec : 0.0,
                director.activeCount(), director.tokenCount(), drawList.puppets.size(), drawList.particles.size());

    if (!screenshotPath.empty()) {
        std::vector<uint8_t> rgba(static_cast<size_t>(renderW) * renderH * 4);
        glPixelStorei(GL_PACK_ALIGNMENT, 1);
        glReadPixels(0, 0, renderW, renderH, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        if (lm::savePngFile(screenshotPath, renderW, renderH, 4, rgba.data(), true)) {
            std::printf("[Screenshot] Saved %dx%d frame -> %s\n", renderW, renderH, screenshotPath.c_str());
        } else {
            std::fprintf(stderr, "[Screenshot] Failed to save %s\n", screenshotPath.c_str());
        }
    }

    renderer.destroy();
    if (usingHeadless) {
        headlessCtx.destroy();
    } else {
#ifdef LIGHTMAP_USE_RAYLIB_DRM
        CloseWindow();
#endif
    }
    return EXIT_SUCCESS;
}
