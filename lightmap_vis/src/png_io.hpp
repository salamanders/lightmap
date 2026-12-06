#pragma once
#include <png.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace lm {

struct ImageBuffer {
    int width = 0;
    int height = 0;
    int channels = 0; // 1 (R8), 3 (RGB8), or 4 (RGBA8)
    std::vector<uint8_t> pixels;

    bool valid() const noexcept {
        return width > 0 && height > 0 && channels > 0 &&
               pixels.size() == static_cast<size_t>(width) * height * channels;
    }
};

inline bool decodePngRgbaFromMemory(std::span<const uint8_t> data, ImageBuffer& out) {
    if (data.size() < 8 || png_sig_cmp(data.data(), 0, 8) != 0) return false;
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png) return false;
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_read_struct(&png, nullptr, nullptr);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_read_struct(&png, &info, nullptr);
        return false;
    }

    struct MemReader {
        const uint8_t* ptr;
        size_t size;
        size_t offset;
    } reader{data.data(), data.size(), 0};

    png_set_read_fn(png, &reader, [](png_structp p, png_bytep dst, png_size_t len) {
        auto* r = static_cast<MemReader*>(png_get_io_ptr(p));
        if (r->offset + len > r->size) png_error(p, "EOF in memory PNG");
        std::memcpy(dst, r->ptr + r->offset, len);
        r->offset += len;
    });

    png_read_info(png, info);
    png_uint_32 w = png_get_image_width(png, info);
    png_uint_32 h = png_get_image_height(png, info);
    png_byte colorType = png_get_color_type(png, info);
    png_byte bitDepth = png_get_bit_depth(png, info);

    if (bitDepth == 16) png_set_strip_16(png);
    if (colorType == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (colorType == PNG_COLOR_TYPE_GRAY && bitDepth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (png_get_valid(png, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(png);
    if (colorType == PNG_COLOR_TYPE_RGB || colorType == PNG_COLOR_TYPE_GRAY ||
        colorType == PNG_COLOR_TYPE_PALETTE) {
        png_set_filler(png, 0xFF, PNG_FILLER_AFTER);
    }
    if (colorType == PNG_COLOR_TYPE_GRAY || colorType == PNG_COLOR_TYPE_GRAY_ALPHA) {
        png_set_gray_to_rgb(png);
    }
    png_read_update_info(png, info);

    out.width = static_cast<int>(w);
    out.height = static_cast<int>(h);
    out.channels = 4;
    out.pixels.resize(static_cast<size_t>(w) * h * 4);

    std::vector<png_bytep> rows(h);
    for (png_uint_32 y = 0; y < h; ++y) {
        rows[y] = out.pixels.data() + static_cast<size_t>(y) * w * 4;
    }
    png_read_image(png, rows.data());
    png_destroy_read_struct(&png, &info, nullptr);
    return true;
}

inline bool loadPngFile(const std::string& path, int desiredChannels, ImageBuffer& out) {
    FILE* fp = std::fopen(path.c_str(), "rb");
    if (!fp) return false;
    std::fseek(fp, 0, SEEK_END);
    long sz = std::ftell(fp);
    if (sz <= 8) {
        std::fclose(fp);
        return false;
    }
    std::fseek(fp, 0, SEEK_SET);
    std::vector<uint8_t> raw(static_cast<size_t>(sz));
    if (std::fread(raw.data(), 1, raw.size(), fp) != raw.size()) {
        std::fclose(fp);
        return false;
    }
    std::fclose(fp);

    ImageBuffer rgba;
    if (!decodePngRgbaFromMemory(raw, rgba)) return false;

    if (desiredChannels == 4) {
        out = std::move(rgba);
        return true;
    }
    out.width = rgba.width;
    out.height = rgba.height;
    out.channels = desiredChannels;
    const size_t n = static_cast<size_t>(rgba.width) * rgba.height;
    out.pixels.resize(n * desiredChannels);
    if (desiredChannels == 1) {
        for (size_t i = 0; i < n; ++i) {
            out.pixels[i] = rgba.pixels[i * 4]; // R channel (identical for grayscale PNGs)
        }
    } else if (desiredChannels == 3) {
        for (size_t i = 0; i < n; ++i) {
            out.pixels[i * 3 + 0] = rgba.pixels[i * 4 + 0];
            out.pixels[i * 3 + 1] = rgba.pixels[i * 4 + 1];
            out.pixels[i * 3 + 2] = rgba.pixels[i * 4 + 2];
        }
    }
    return true;
}

inline bool savePngFile(const std::string& path, int w, int h, int channels, const uint8_t* pixels, bool flipY = false) {
    FILE* fp = std::fopen(path.c_str(), "wb");
    if (!fp) return false;
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    if (!png) {
        std::fclose(fp);
        return false;
    }
    png_infop info = png_create_info_struct(png);
    if (!info) {
        png_destroy_write_struct(&png, nullptr);
        std::fclose(fp);
        return false;
    }
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        std::fclose(fp);
        return false;
    }

    png_init_io(png, fp);
    int ctype = (channels == 1) ? PNG_COLOR_TYPE_GRAY
              : (channels == 3) ? PNG_COLOR_TYPE_RGB
                                : PNG_COLOR_TYPE_RGBA;
    png_set_IHDR(png, info, static_cast<png_uint_32>(w), static_cast<png_uint_32>(h),
                 8, ctype, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);

    std::vector<png_bytep> rows(static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) {
        int srcY = flipY ? (h - 1 - y) : y;
        rows[static_cast<size_t>(y)] = const_cast<png_bytep>(pixels + static_cast<size_t>(srcY) * w * channels);
    }
    png_write_image(png, rows.data());
    png_write_end(png, nullptr);
    png_destroy_write_struct(&png, &info);
    std::fclose(fp);
    return true;
}

} // namespace lm
