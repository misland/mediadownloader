#pragma once

#include <filesystem>
#include <string>

namespace md {

struct ToolPaths {
    std::filesystem::path applicationDirectory;
    std::filesystem::path ytDlp;
    std::filesystem::path ffmpeg;
    std::filesystem::path ffprobe;

    bool HasYtDlp() const;
    bool HasFfmpeg() const;
    bool HasFfprobe() const;
    std::filesystem::path FfmpegDirectory() const;
};

class ToolLocator {
public:
    static std::filesystem::path GetExecutablePath();
    static ToolPaths Locate();
    static ToolPaths LocateInDirectory(const std::filesystem::path& applicationDirectory);
    static std::string QueryYtDlpVersion(const std::filesystem::path& ytDlpPath);
};

} // namespace md
