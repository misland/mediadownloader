#include "ToolLocator.h"

#include "ProcessCapture.h"

#include <cstdlib>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <limits.h>
#include <unistd.h>
#endif

namespace md {
namespace {

bool IsFile(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

#ifndef _WIN32
// 程序目录下没有的工具，退回到 PATH 里的同名可执行文件（Linux/macOS 的常见装法）。
std::filesystem::path FindOnPath(const char* name) {
    const char* pathEnvironment = std::getenv("PATH");
    if (pathEnvironment == nullptr) {
        return {};
    }
    const std::string entries(pathEnvironment);
    size_t start = 0;
    while (start <= entries.size()) {
        const size_t end = entries.find(':', start);
        const std::string directory =
            entries.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!directory.empty()) {
            std::error_code ec;
            const auto candidate = std::filesystem::path(directory) / name;
            if (std::filesystem::is_regular_file(candidate, ec) && ::access(candidate.c_str(), X_OK) == 0) {
                return candidate;
            }
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return {};
}
#endif

} // namespace

bool ToolPaths::HasYtDlp() const { return IsFile(ytDlp); }
bool ToolPaths::HasFfmpeg() const { return IsFile(ffmpeg); }
bool ToolPaths::HasFfprobe() const { return IsFile(ffprobe); }
std::filesystem::path ToolPaths::FfmpegDirectory() const { return ffmpeg.parent_path(); }

std::filesystem::path ToolLocator::GetExecutablePath() {
#ifdef _WIN32
    std::wstring buffer(1024, L'\0');
    while (true) {
        const auto length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            return std::filesystem::current_path();
        }
        if (length < buffer.size() - 1) {
            buffer.resize(length);
            return std::filesystem::path(buffer);
        }
        buffer.resize(buffer.size() * 2);
    }
#else
    std::string buffer(PATH_MAX, '\0');
    const auto length = readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
    if (length > 0) {
        buffer.resize(static_cast<size_t>(length));
        return std::filesystem::path(buffer);
    }
    return std::filesystem::current_path();
#endif
}

ToolPaths ToolLocator::Locate() {
    ToolPaths paths = LocateInDirectory(GetExecutablePath().parent_path());
#ifndef _WIN32
    if (!paths.HasYtDlp()) {
        paths.ytDlp = FindOnPath("yt-dlp");
    }
    if (!paths.HasFfmpeg()) {
        paths.ffmpeg = FindOnPath("ffmpeg");
    }
    if (!paths.HasFfprobe()) {
        paths.ffprobe = FindOnPath("ffprobe");
    }
#endif
    return paths;
}

ToolPaths ToolLocator::LocateInDirectory(const std::filesystem::path& applicationDirectory) {
    ToolPaths paths;
    paths.applicationDirectory = applicationDirectory;
#ifdef _WIN32
    paths.ytDlp = applicationDirectory / "yt-dlp.exe";
    paths.ffmpeg = applicationDirectory / "ffmpeg.exe";
    paths.ffprobe = applicationDirectory / "ffprobe.exe";
#elif defined(__APPLE__)
    const auto helpers = applicationDirectory / ".." / "Helpers";
    paths.ytDlp = helpers.lexically_normal() / "yt-dlp";
    paths.ffmpeg = helpers.lexically_normal() / "ffmpeg";
    paths.ffprobe = helpers.lexically_normal() / "ffprobe";
#else
    paths.ytDlp = applicationDirectory / "yt-dlp";
    paths.ffmpeg = applicationDirectory / "ffmpeg";
    paths.ffprobe = applicationDirectory / "ffprobe";
#endif
    return paths;
}

std::string ToolLocator::QueryYtDlpVersion(const std::filesystem::path& ytDlpPath) {
    if (!IsFile(ytDlpPath)) {
        return {};
    }
    // 用项目自己的进程捕获（两个平台同一套实现），避免命令行拼接与引号问题。
    const std::vector<std::string> arguments{ytDlpPath.u8string(), "--version"};
    const auto capture = RunProcessCapture(ytDlpPath, arguments, ytDlpPath.parent_path(), 20000);
    if (!capture.started || capture.exitCode != 0) {
        return {};
    }
    const std::string& text = capture.standardOutput.empty() ? capture.standardError : capture.standardOutput;
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = text.find_first_of("\r\n", first);
    return text.substr(first, last == std::string::npos ? std::string::npos : last - first);
}

} // namespace md
