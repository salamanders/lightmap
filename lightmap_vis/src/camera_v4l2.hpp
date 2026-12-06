#pragma once
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace lm {

// =============================================================================
// Scan-Only USB V4L2 Camera Capture (Reused & Extended from butterfly/vision.hpp)
// NEVER opened during steady-state playback when cached scene_map.json exists!
// =============================================================================
class CameraV4L2 {
public:
    int width = 0;
    int height = 0;
    bool hasHwZoom = false;
    int zoomMin = 0, zoomMax = 0, zoomStep = 1, zoomCur = 0;

    ~CameraV4L2() { closeDevice(); }

    bool openFirstUsbCamera(int reqW = 1280, int reqH = 720) {
        namespace fs = std::filesystem;
        std::vector<std::string> candidates;
        for (const char* dir : {"/dev/v4l/by-id", "/dev/v4l/by-path"}) {
            std::error_code ec;
            if (!fs::exists(dir, ec)) continue;
            for (const auto& entry : fs::directory_iterator(dir, ec)) {
                std::string name = entry.path().filename().string();
                if (name.find("usb") != std::string::npos || name.find("USB") != std::string::npos) {
                    candidates.push_back(entry.path().string());
                }
            }
        }
        std::sort(candidates.begin(), candidates.end());

        for (const auto& devPath : candidates) {
            if (tryOpen(devPath, reqW, reqH)) {
                std::printf("[CameraV4L2] Opened USB webcam %s (%dx%d YUYV)\n", devPath.c_str(), width, height);
                return true;
            }
        }
        std::fprintf(stderr, "[CameraV4L2] No USB UVC webcam found in /dev/v4l/by-id.\n");
        return false;
    }

    bool setHwZoom(int val) {
        if (fd_ < 0 || !hasHwZoom) return false;
        val = std::clamp(val, zoomMin, zoomMax);
        v4l2_control ctrl{};
        ctrl.id = V4L2_CID_ZOOM_ABSOLUTE;
        ctrl.value = val;
        if (ioctl(fd_, VIDIOC_S_CTRL, &ctrl) == 0) {
            zoomCur = val;
            return true;
        }
        return false;
    }

    void lockManualExposureAndWB() {
        if (fd_ < 0) return;
        v4l2_control ctrl{};
        // Lock Auto White Balance
        ctrl.id = V4L2_CID_AUTO_WHITE_BALANCE;
        ctrl.value = 0;
        (void)ioctl(fd_, VIDIOC_S_CTRL, &ctrl);
        // Lock Auto Exposure (Manual Mode = 1)
        ctrl.id = V4L2_CID_EXPOSURE_AUTO;
        ctrl.value = V4L2_EXPOSURE_MANUAL;
        (void)ioctl(fd_, VIDIOC_S_CTRL, &ctrl);
    }

    // Flush `flushFrames` stale frames from V4L2 ring buffer, then capture a fresh RGB8 + Y8 frame
    bool captureFrame(std::vector<uint8_t>& outRgb, std::vector<uint8_t>& outGray, int flushFrames = 3) {
        if (fd_ < 0 || buffers_.empty()) return false;
        for (int f = 0; f <= flushFrames; ++f) {
            v4l2_buffer buf{};
            buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
            buf.memory = V4L2_MEMORY_MMAP;
            if (ioctl(fd_, VIDIOC_DQBUF, &buf) < 0) return false;

            if (f == flushFrames) {
                const uint8_t* yuyv = static_cast<const uint8_t*>(buffers_[buf.index].start);
                decodeYuyv(yuyv, outRgb, outGray);
            }
            if (ioctl(fd_, VIDIOC_QBUF, &buf) < 0) return false;
        }
        return true;
    }

    void closeDevice() {
        if (fd_ >= 0) {
            v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
            (void)ioctl(fd_, VIDIOC_STREAMOFF, &type);
            for (auto& b : buffers_) {
                if (b.start && b.start != MAP_FAILED) munmap(b.start, b.length);
            }
            buffers_.clear();
            close(fd_);
            fd_ = -1;
        }
    }

private:
    struct MmapBuf {
        void* start = nullptr;
        size_t length = 0;
    };
    int fd_ = -1;
    std::vector<MmapBuf> buffers_;

    bool tryOpen(const std::string& path, int reqW, int reqH) {
        int fd = open(path.c_str(), O_RDWR | O_CLOEXEC);
        if (fd < 0) return false;

        v4l2_capability cap{};
        if (ioctl(fd, VIDIOC_QUERYCAP, &cap) < 0) {
            close(fd);
            return false;
        }
        // Strictly filter for USB cameras (same rule as butterfly/vision.hpp)
        std::string bus(reinterpret_cast<const char*>(cap.bus_info));
        if (bus.rfind("usb-", 0) != 0 || !(cap.capabilities & V4L2_CAP_VIDEO_CAPTURE)) {
            close(fd);
            return false;
        }

        v4l2_format fmt{};
        fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        fmt.fmt.pix.width = static_cast<uint32_t>(reqW);
        fmt.fmt.pix.height = static_cast<uint32_t>(reqH);
        fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_YUYV;
        fmt.fmt.pix.field = V4L2_FIELD_NONE;
        if (ioctl(fd, VIDIOC_S_FMT, &fmt) < 0 || fmt.fmt.pix.pixelformat != V4L2_PIX_FMT_YUYV) {
            close(fd);
            return false;
        }
        width = static_cast<int>(fmt.fmt.pix.width);
        height = static_cast<int>(fmt.fmt.pix.height);

        v4l2_requestbuffers req{};
        req.count = 4;
        req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        req.memory = V4L2_MEMORY_MMAP;
        if (ioctl(fd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
            close(fd);
            return false;
        }

        buffers_.resize(req.count);
        for (uint32_t i = 0; i < req.count; ++i) {
            v4l2_buffer buf{};
            buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
            buf.memory = V4L2_MEMORY_MMAP;
            buf.index = i;
            if (ioctl(fd, VIDIOC_QUERYBUF, &buf) < 0) {
                close(fd);
                return false;
            }
            buffers_[i].length = buf.length;
            buffers_[i].start = mmap(nullptr, buf.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd, buf.m.offset);
            if (buffers_[i].start == MAP_FAILED) {
                close(fd);
                return false;
            }
            if (ioctl(fd, VIDIOC_QBUF, &buf) < 0) {
                close(fd);
                return false;
            }
        }

        v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        if (ioctl(fd, VIDIOC_STREAMON, &type) < 0) {
            close(fd);
            return false;
        }

        fd_ = fd;
        v4l2_queryctrl qctrl{};
        qctrl.id = V4L2_CID_ZOOM_ABSOLUTE;
        if (ioctl(fd_, VIDIOC_QUERYCTRL, &qctrl) == 0 && !(qctrl.flags & V4L2_CTRL_FLAG_DISABLED)) {
            hasHwZoom = true;
            zoomMin = qctrl.minimum;
            zoomMax = qctrl.maximum;
            zoomStep = std::max(1, qctrl.step);
            zoomCur = qctrl.default_value;
        }
        return true;
    }

    void decodeYuyv(const uint8_t* src, std::vector<uint8_t>& rgb, std::vector<uint8_t>& gray) const {
        const size_t nPix = static_cast<size_t>(width) * height;
        rgb.resize(nPix * 3);
        gray.resize(nPix);
        auto clampU8 = [](int v) noexcept -> uint8_t {
            return static_cast<uint8_t>(std::clamp(v, 0, 255));
        };
        for (size_t i = 0, j = 0; i < nPix; i += 2, j += 4) {
            int y0 = src[j + 0];
            int u  = src[j + 1] - 128;
            int y1 = src[j + 2];
            int v  = src[j + 3] - 128;
            gray[i + 0] = static_cast<uint8_t>(y0);
            gray[i + 1] = static_cast<uint8_t>(y1);

            int rOff = (359 * v) >> 8;
            int gOff = (-88 * u - 183 * v) >> 8;
            int bOff = (454 * u) >> 8;

            rgb[(i + 0) * 3 + 0] = clampU8(y0 + rOff);
            rgb[(i + 0) * 3 + 1] = clampU8(y0 + gOff);
            rgb[(i + 0) * 3 + 2] = clampU8(y0 + bOff);
            rgb[(i + 1) * 3 + 0] = clampU8(y1 + rOff);
            rgb[(i + 1) * 3 + 1] = clampU8(y1 + gOff);
            rgb[(i + 1) * 3 + 2] = clampU8(y1 + bOff);
        }
    }
};

} // namespace lm
