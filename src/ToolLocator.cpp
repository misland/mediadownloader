#include "ToolLocator.h"

#include <wx/arrstr.h>
#include <wx/string.h>
#include <wx/utils.h>

#include <system_error>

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
    return LocateInDirectory(GetExecutablePath().parent_path());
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
    wxArrayString output;
    wxArrayString errors;
    std::wstring command = L"\"";
    command += ytDlpPath.native();
    command += L"\" --version";
    const long result = wxExecute(command, output, errors, wxEXEC_SYNC | wxEXEC_NODISABLE);
    if (result != 0 || output.IsEmpty()) {
        return {};
    }
    return std::string(output.front().ToUTF8());
}

} // namespace md
