#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <vector>

namespace aznora::core {

/// Cross-platform polling JSON hot-reloader using content FNV-1a hashes to prevent duplicate reloads.
class HotReloader {
public:
    using ReloadCallback = std::function<void(const std::filesystem::path&)>;

    void watch(const std::filesystem::path& path, ReloadCallback callback);

    /// Checks all watched files; invokes callbacks for files whose content hash changed.
    /// Returns number of reloaded files.
    std::size_t poll();

    [[nodiscard]] std::size_t watched_count() const noexcept { return entries_.size(); }

private:
    struct Entry {
        std::filesystem::path path;
        std::filesystem::file_time_type last_write{};
        std::uint64_t content_hash = 0;
        ReloadCallback callback;
    };

    std::vector<Entry> entries_;
};

}  // namespace aznora::core
