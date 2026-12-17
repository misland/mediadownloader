#pragma once

#include "VideoProbe.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace md {

// Stores probe results on disk so reopening the dialog for the same URL reuses
// the previous list instead of calling yt-dlp again.
class ProbeCache {
public:
    ProbeCache(std::filesystem::path primaryPath, std::filesystem::path fallbackPath = {});

    // Both calls are best-effort: a missing or corrupt cache is treated as empty.
    bool Load();
    bool Save() const;

    const ProbeResult* Find(const std::string& url) const;
    std::int64_t GetCachedAtMs(const std::string& url) const;
    void Put(const std::string& url, const ProbeResult& result, std::int64_t cachedAtMs);
    void Remove(const std::string& url);
    void Clear();
    size_t Size() const { return entries_.size(); }

    static constexpr size_t kMaximumEntries = 20;

private:
    struct Entry {
        ProbeResult result;
        std::int64_t cachedAtMs{0};
    };

    std::filesystem::path primaryPath_;
    std::filesystem::path fallbackPath_;
    std::map<std::string, Entry> entries_;

    bool WriteTo(const std::filesystem::path& path) const;
};

} // namespace md
