#include "aznora/core/hot_reloader.hpp"
#include "aznora/core/hash.hpp"

#include <fstream>
#include <sstream>

namespace aznora::core {

namespace {

bool hash_file(const std::filesystem::path& path, std::uint64_t& out_hash) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    out_hash = fnv1a_64(oss.str());
    return true;
}

}  // namespace

void HotReloader::watch(const std::filesystem::path& path, ReloadCallback callback) {
    Entry entry;
    entry.path = path;
    entry.callback = std::move(callback);
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) {
        entry.last_write = std::filesystem::last_write_time(path, ec);
        hash_file(path, entry.content_hash);
    }
    entries_.push_back(std::move(entry));
}

std::size_t HotReloader::poll() {
    std::size_t reloaded = 0;
    std::error_code ec;
    for (auto& e : entries_) {
        if (!std::filesystem::exists(e.path, ec)) continue;
        const auto mtime = std::filesystem::last_write_time(e.path, ec);
        if (ec) continue;
        std::uint64_t new_hash = 0;
        if (mtime != e.last_write || e.content_hash == 0) {
            if (!hash_file(e.path, new_hash)) continue;
            e.last_write = mtime;
            if (new_hash != e.content_hash) {
                e.content_hash = new_hash;
                if (e.callback) {
                    e.callback(e.path);
                }
                ++reloaded;
            }
        }
    }
    return reloaded;
}

}  // namespace aznora::core
