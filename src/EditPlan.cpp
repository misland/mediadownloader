#include "EditPlan.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace md {
namespace {

std::string FormatSeconds(double seconds) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "%.3f", std::max(0.0, seconds));
    return buffer;
}

// concat 列表按 shell 风格解析：整体用单引号包裹，内部单引号写成 '\''。
std::string EscapeConcatPath(const std::string& path) {
    std::string escaped;
    for (const char character : path) {
        if (character == '\'') {
            escaped += "'\\''";
        } else {
            escaped.push_back(character);
        }
    }
    return escaped;
}

std::string LoweredExtension(const std::filesystem::path& source) {
    std::string extension = source.extension().u8string();
    std::transform(extension.begin(), extension.end(), extension.begin(), [](char character) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    });
    return extension;
}

} // namespace

SegmentTracker::ClickResult SegmentTracker::Click(double seconds) {
    const double time = std::max(0.0, seconds);
    if (!hasPending_) {
        pendingStart_ = time;
        hasPending_ = true;
        return ClickResult::StartMarked;
    }
    // 结束点必须晚于起点；等于或早于起点（含过近的点击）一律忽略。
    if (time <= pendingStart_ + kMinimumLength) {
        return ClickResult::Ignored;
    }
    segments_.push_back(EditSegment{pendingStart_, time});
    hasPending_ = false;
    return ClickResult::SegmentAdded;
}

bool SegmentTracker::CancelPending() {
    if (!hasPending_) {
        return false;
    }
    hasPending_ = false;
    return true;
}

bool SegmentTracker::Remove(std::size_t index) {
    if (index >= segments_.size()) {
        return false;
    }
    segments_.erase(segments_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

void SegmentTracker::Clear() {
    segments_.clear();
    hasPending_ = false;
}

bool IsSupportedEditSource(const std::filesystem::path& source) {
    return LoweredExtension(source) == ".mp4";
}

std::filesystem::path BuildEditOutputPath(const std::filesystem::path& source) {
    const std::string stem = source.stem().u8string();
    return source.parent_path() / std::filesystem::u8path(stem + "-edit.mp4");
}

std::vector<std::string> BuildTrimArguments(const std::filesystem::path& source,
                                            double start,
                                            double end,
                                            const std::filesystem::path& output,
                                            int videoStreamIndex,
                                            int audioStreamIndex) {
    std::vector<std::string> arguments{
        "-hide_banner",
        "-nostdin",
        "-y",
        "-ss", FormatSeconds(start),
        "-to", FormatSeconds(end),
        "-i", source.u8string(),
    };
    if (videoStreamIndex >= 0) {
        arguments.push_back("-map");
        arguments.push_back("0:" + std::to_string(videoStreamIndex));
    } else {
        arguments.push_back("-map");
        arguments.push_back("0:v:0");
    }
    if (audioStreamIndex >= 0) {
        arguments.push_back("-map");
        arguments.push_back("0:" + std::to_string(audioStreamIndex));
    } else {
        arguments.push_back("-map");
        arguments.push_back("0:a?");
    }
    arguments.push_back("-c:v");
    arguments.push_back("copy");
    arguments.push_back("-c:a");
    arguments.push_back("copy");
    arguments.push_back("-avoid_negative_ts");
    arguments.push_back("make_zero");
    arguments.push_back(output.u8string());
    return arguments;
}

std::string BuildConcatListContent(const std::vector<std::filesystem::path>& segments) {
    std::string content = "ffconcat version 1.0\n";
    for (const auto& segment : segments) {
        content += "file '" + EscapeConcatPath(segment.u8string()) + "'\n";
    }
    return content;
}

std::vector<std::string> BuildConcatArguments(const std::filesystem::path& listFile,
                                              const std::filesystem::path& output) {
    return {
        "-hide_banner",
        "-nostdin",
        "-y",
        "-f", "concat",
        "-safe", "0",
        "-i", listFile.u8string(),
        "-map", "0",
        "-c", "copy",
        "-movflags", "+faststart",
        output.u8string(),
    };
}

std::string FormatTimeLabel(double seconds) {
    const long long total = static_cast<long long>(std::llround(std::max(0.0, seconds)));
    const long long hours = total / 3600;
    const long long minutes = (total % 3600) / 60;
    const long long secs = total % 60;
    char buffer[32];
    if (hours > 0) {
        std::snprintf(buffer, sizeof(buffer), "%lld:%02lld:%02lld", hours, minutes, secs);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%02lld:%02lld", minutes, secs);
    }
    return buffer;
}

} // namespace md
