#pragma once

#include <cstdint>
#include <limits>

namespace aznora::core {

/// Portable SplitMix64 mixer used to expand 64-bit seeds into clean RNG states.
[[nodiscard]] constexpr std::uint64_t splitmix64(std::uint64_t& state) noexcept {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

/// Deterministic, cross-platform PCG-style 64-bit generator (Xoshiro256** engine core).
/// Identical sequences across MSVC (Windows), GCC (Linux), and Clang (macOS/Steam Deck).
class DeterministicRng {
public:
    explicit constexpr DeterministicRng(std::uint64_t seed = 0xA204A2026ULL) noexcept {
        reseed(seed);
    }

    constexpr void reseed(std::uint64_t seed) noexcept {
        std::uint64_t s = seed;
        s_[0] = splitmix64(s);
        s_[1] = splitmix64(s);
        s_[2] = splitmix64(s);
        s_[3] = splitmix64(s);
    }

    [[nodiscard]] constexpr std::uint64_t next_u64() noexcept {
        const std::uint64_t result = rotl(s_[1] * 5ULL, 7) * 9ULL;
        const std::uint64_t t = s_[1] << 17;

        s_[2] ^= s_[0];
        s_[3] ^= s_[1];
        s_[1] ^= s_[2];
        s_[0] ^= s_[3];

        s_[2] ^= t;
        s_[3] = rotl(s_[3], 45);
        return result;
    }

    /// Returns uniform double in [0.0, 1.0) with full 53-bit mantissa precision.
    [[nodiscard]] constexpr double next_unit_double() noexcept {
        return static_cast<double>(next_u64() >> 11) * (1.0 / 9007199254740992.0);
    }

    /// Unbiased bounded integer in [0, bound) using rejection sampling.
    [[nodiscard]] std::uint64_t next_bounded(std::uint64_t bound) noexcept {
        if (bound <= 1) return 0;
        const std::uint64_t threshold = (0ULL - bound) % bound;
        for (;;) {
            const std::uint64_t r = next_u64();
            if (r >= threshold) {
                return r % bound;
            }
        }
    }

private:
    [[nodiscard]] static constexpr std::uint64_t rotl(std::uint64_t x, int k) noexcept {
        return (x << k) | (x >> (64 - k));
    }

    std::uint64_t s_[4]{};
};

}  // namespace aznora::core
