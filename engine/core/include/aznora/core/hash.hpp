#pragma once

#include <cstdint>
#include <string_view>

namespace aznora::core {

/// 64-bit FNV-1a hash used for compile-time & runtime StringIds across cooked packs and ECS.
[[nodiscard]] constexpr std::uint64_t fnv1a_64(std::string_view text) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : text) {
        hash ^= static_cast<std::uint64_t>(c);
        hash *= 1099511628211ULL;
    }
    return hash;
}

using StringId = std::uint64_t;

[[nodiscard]] constexpr StringId make_string_id(std::string_view text) noexcept {
    return fnv1a_64(text);
}

}  // namespace aznora::core
