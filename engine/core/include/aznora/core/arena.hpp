#pragma once

#include <cstddef>
#include <cstdint>
#include <new>
#include <utility>
#include <vector>

namespace aznora::core {

/// Linear bump arena ensuring zero heap allocation inside hot simulation ticks.
class FrameArena {
public:
    explicit FrameArena(std::size_t capacity_bytes) : buffer_(capacity_bytes) {}

    [[nodiscard]] void* allocate(std::size_t size, std::size_t alignment = alignof(std::max_align_t)) {
        const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(buffer_.data());
        const std::uintptr_t current = base + offset_;
        const std::uintptr_t aligned = (current + (alignment - 1)) & ~(alignment - 1);
        const std::size_t new_offset = static_cast<std::size_t>(aligned - base) + size;
        if (new_offset > buffer_.size()) {
            throw std::bad_alloc();
        }
        offset_ = new_offset;
        return reinterpret_cast<void*>(aligned);
    }

    template <typename T, typename... Args>
    [[nodiscard]] T* emplace(Args&&... args) {
        void* mem = allocate(sizeof(T), alignof(T));
        return ::new (mem) T(std::forward<Args>(args)...);
    }

    void reset() noexcept { offset_ = 0; }

    [[nodiscard]] std::size_t used_bytes() const noexcept { return offset_; }
    [[nodiscard]] std::size_t capacity_bytes() const noexcept { return buffer_.size(); }

private:
    std::vector<std::byte> buffer_;
    std::size_t offset_ = 0;
};

}  // namespace aznora::core
