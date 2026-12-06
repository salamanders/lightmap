#pragma once
#include <apriltag/apriltag.h>
#include <apriltag/tag36h11.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "camera_v4l2.hpp"
#include "png_io.hpp"
#include "renderer_gl.hpp"

namespace lm {

// =============================================================================
// One-Time Autonomous House Scanner (ONLY invoked on --rescan or missing cache)
// 1. Opens scan-only USB V4L2 webcam (/dev/v4l/by-id)
// 2. Resets hardware zoom to widest angle and steps zoom inward while keeping
//    the projected 1920x1080 frustum safely inside the sensor frame
// 3. Locks manual exposure/WB on an all-white test frame
// 4. Captures dark.png, lit_white.png, and 10-bit H + 9-bit V Gray-Code pairs
// 5. Invokes analyzer/analyze_scan.py to produce cached scene_map.json + masks
// =============================================================================
template <typename SwapFn>
inline bool runLiveHouseScan(
    RendererGL& renderer,
    const std::string& cacheDir,
    const std::string& analyzerScriptPath,
    bool offlineScan,
    SwapFn&& swapDisplay)
{
    namespace fs = std::filesystem;
    fs::path rawDir = fs::path(cacheDir) / "raw_scan";
    fs::create_directories(rawDir);

    CameraV4L2 cam;
    if (!cam.openFirstUsbCamera(1280, 720)) {
        std::fprintf(stderr, "[Scanner] Cannot run live scan without a USB webcam plugged in.\n");
        return false;
    }

    // Start at widest hardware zoom (if camera supports V4L2_CID_ZOOM_ABSOLUTE)
    if (cam.hasHwZoom) {
        cam.setHwZoom(cam.zoomMin);
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }

    // Stabilize exposure on all-white frame, then lock exposure & white balance
    std::printf("[Scanner] Stabilizing exposure on lit frame...\n");
    for (int i = 0; i < 6; ++i) {
        renderer.renderScanPattern(0, 0, 1);
        swapDisplay();
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(350));
    cam.lockManualExposureAndWB();

    std::vector<uint8_t> rgb, gray;

    // 1. Capture dark reference frame (#000000)
    renderer.renderScanPattern(0, 0, 0);
    swapDisplay();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (!cam.captureFrame(rgb, gray, 3)) return false;
    savePngFile((rawDir / "dark.png").string(), cam.width, cam.height, 3, rgb.data());

    // 2. Capture lit white reference frame (#FFFFFF)
    renderer.renderScanPattern(0, 0, 1);
    swapDisplay();
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (!cam.captureFrame(rgb, gray, 3)) return false;
    savePngFile((rawDir / "lit_white.png").string(), cam.width, cam.height, 3, rgb.data());

    // 3. Sweep 10-bit Horizontal + 9-bit Vertical Gray-Code pairs (positive + inverse)
    auto captureBitPair = [&](int mode, const char* axisName, int b) -> bool {
        char fname[64];
        for (int inv = 0; inv < 2; ++inv) {
            renderer.renderScanPattern(mode, b, inv);
            swapDisplay();
            std::this_thread::sleep_for(std::chrono::milliseconds(70));
            if (!cam.captureFrame(rgb, gray, 2)) return false;
            std::snprintf(fname, sizeof(fname), "gc_%s_%02d_%s.png", axisName, b, inv ? "neg" : "pos");
            savePngFile((rawDir / fname).string(), cam.width, cam.height, 1, gray.data());
        }
        return true;
    };

    std::printf("[Scanner] Sweeping 10-bit H + 9-bit V Gray-Code structured-light patterns...\n");
    for (int b = 0; b < 10; ++b) if (!captureBitPair(1, "x", b)) return false;
    for (int b = 0; b < 9; ++b)  if (!captureBitPair(2, "y", b)) return false;

    // Clear projector back to pure #000000 while Python analyzes the scan
    renderer.renderSolidColor(0.0f, 0.0f, 0.0f);
    swapDisplay();
    cam.closeDevice();

    // 4. Invoke one-time Python analyzer -> scene_map.json + blackout/label/depth masks
    std::string pyBin = std::filesystem::exists("/usr/bin/python3") ? "/usr/bin/python3" : "python3";
    std::string cmd = pyBin + " \"" + analyzerScriptPath + "\" --raw-dir \"" + rawDir.string() +
                      "\" --out-dir \"" + cacheDir + "\"";
    if (offlineScan) cmd += " --offline";
    std::printf("[Scanner] Running paint-by-numbers analyzer: %s\n", cmd.c_str());
    int rc = std::system(cmd.c_str());
    return rc == 0;
}

inline bool runSimHouseScan(
    const std::string& preset,
    const std::string& cacheDir,
    const std::string& analyzerScriptPath,
    bool offlineScan)
{
    namespace fs = std::filesystem;
    fs::path rawDir = fs::path(cacheDir) / "raw_scan";
    fs::create_directories(rawDir);

    std::string pyBin = std::filesystem::exists("/usr/bin/python3") ? "/usr/bin/python3" : "python3";
    std::string cmd = pyBin + " \"" + analyzerScriptPath + "\" --sim-house \"" + preset +
                      "\" --raw-dir \"" + rawDir.string() + "\" --out-dir \"" + cacheDir + "\"";
    if (offlineScan) cmd += " --offline";
    std::printf("[SimHouse] Running virtual 3D house scan ('%s'): %s\n", preset.c_str(), cmd.c_str());
    int rc = std::system(cmd.c_str());
    return rc == 0;
}

} // namespace lm
