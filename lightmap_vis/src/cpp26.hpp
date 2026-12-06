#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace lm {

// =============================================================================
// Compile-Time Binary Asset Embedding (.incbin -> std::span<const uint8_t>)
// Directly adapted from salamanders/butterfly (BF_EMBED_BINARY -> LM_EMBED_BINARY)
// =============================================================================
#define LM_EMBED_BINARY(name, filepath)                                         \
    extern "C" const uint8_t lm_embed_##name##_start[];                         \
    extern "C" const uint8_t lm_embed_##name##_end[];                           \
    __asm__(                                                                    \
        ".section .rodata\n"                                                    \
        ".balign 16\n"                                                          \
        ".global lm_embed_" #name "_start\n"                                    \
        "lm_embed_" #name "_start:\n"                                           \
        ".incbin \"" filepath "\"\n"                                            \
        ".global lm_embed_" #name "_end\n"                                      \
        "lm_embed_" #name "_end:\n"                                             \
        ".byte 0\n"                                                             \
        ".previous\n"                                                           \
    );                                                                          \
    inline std::span<const uint8_t> embedded_##name() noexcept {                \
        return {lm_embed_##name##_start,                                        \
                static_cast<size_t>(lm_embed_##name##_end - lm_embed_##name##_start)}; \
    }                                                                           \
    inline std::string_view embedded_##name##_str() noexcept {                  \
        return {reinterpret_cast<const char*>(lm_embed_##name##_start),         \
                static_cast<size_t>(lm_embed_##name##_end - lm_embed_##name##_start)}; \
    }

} // namespace lm
