#pragma once

#include <string>
#include <vector>

namespace md {

// Per-task download choices made in the probe dialog.
struct DownloadOptions {
    std::string formatSelector;                  // empty means "let yt-dlp pick the best"
    std::vector<std::string> subtitleLanguages;  // empty means "no subtitles"
};

} // namespace md
