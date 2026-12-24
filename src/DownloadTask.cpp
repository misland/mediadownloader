#include "DownloadTask.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cwctype>
#include <set>
#include <system_error>

namespace md {
namespace {

// native() 在 Windows 上是 wstring，在 POSIX 上是 string；这里按平台取对应类型。
using NativeString = std::filesystem::path::string_type;

NativeString FoldForComparison(NativeString value) {
#ifdef _WIN32
    std::transform(value.begin(), value.end(), value.begin(), [](wchar_t c) {
        return static_cast<wchar_t>(std::towlower(c));
    });
#else
    // POSIX 文件系统区分大小写，按原样比较即可。
    (void)value;
#endif
    return value;
}

NativeString DirectoryKey(const std::filesystem::path& directory) {
    std::error_code ec;
    auto absolute = std::filesystem::absolute(directory, ec);
    if (ec) {
        absolute = directory;
    }
    return FoldForComparison(absolute.lexically_normal().native());
}

bool BaseNameExistsOnDisk(const std::filesystem::path& directory, const NativeString& candidate) {
    std::error_code ec;
    const NativeString prefix =
        FoldForComparison(candidate) + static_cast<NativeString::value_type>('.');
    for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        const auto fileName = FoldForComparison(it->path().filename().native());
        if (fileName.compare(0, prefix.size(), prefix) == 0) {
            return true;
        }
    }
    return false;
}

} // namespace

bool IsTerminalStatus(DownloadStatus status) {
    return status == DownloadStatus::Completed || status == DownloadStatus::Failed ||
           status == DownloadStatus::Cancelled;
}

bool IsRunningStatus(DownloadStatus status) {
    return status == DownloadStatus::Starting || status == DownloadStatus::Downloading ||
           status == DownloadStatus::PostProcessing || status == DownloadStatus::Cancelling;
}

std::int64_t NowEpochMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

bool ValidateRequestedFileName(const std::string& name, std::string& errorMessage) {
    errorMessage.clear();
    if (name.empty()) {
        errorMessage = "文件名不能为空。";
        return false;
    }
    if (name.back() == ' ' || name.back() == '.') {
        errorMessage = "文件名不能以空格或点结尾。";
        return false;
    }

    constexpr std::string_view illegal = "<>:\"/\\|?*";
    for (unsigned char c : name) {
        if (c < 32 || c == 127 || illegal.find(static_cast<char>(c)) != std::string_view::npos) {
            errorMessage = "文件名包含路径分隔符、控制字符或 Windows 非法字符。";
            return false;
        }
    }

    const auto dot = name.find('.');
    std::string deviceName = name.substr(0, dot);
    std::transform(deviceName.begin(), deviceName.end(), deviceName.begin(), [](unsigned char c) {
        return static_cast<char>(std::toupper(c));
    });
    static const std::set<std::string> reserved = {
        "CON", "PRN", "AUX", "NUL", "COM1", "COM2", "COM3", "COM4", "COM5",
        "COM6", "COM7", "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4",
        "LPT5", "LPT6", "LPT7", "LPT8", "LPT9"};
    if (reserved.count(deviceName) != 0) {
        errorMessage = "文件名不能使用 Windows 保留设备名。";
        return false;
    }
    return true;
}

std::string SanitizeFileName(const std::string& text, size_t maxLength) {
    constexpr std::string_view illegal = "<>:\"/\\|?*";
    std::string result;
    result.reserve(text.size());
    for (unsigned char c : text) {
        const bool replace = c < 32 || c == 127 || illegal.find(static_cast<char>(c)) != std::string_view::npos;
        if (replace) {
            if (!result.empty() && result.back() != ' ') {
                result.push_back(' ');
            }
            continue;
        }
        result.push_back(static_cast<char>(c));
    }

    // Collapse runs of spaces and trim the edges.
    std::string collapsed;
    collapsed.reserve(result.size());
    for (const char c : result) {
        if (c == ' ' && (collapsed.empty() || collapsed.back() == ' ')) {
            continue;
        }
        collapsed.push_back(c);
    }
    const auto first = collapsed.find_first_not_of(" .");
    if (first == std::string::npos) {
        return "video";
    }
    const auto last = collapsed.find_last_not_of(" .");
    result = collapsed.substr(first, last - first + 1);

    if (maxLength > 0 && result.size() > maxLength) {
        size_t cut = maxLength;
        // Never split a UTF-8 sequence.
        while (cut > 0 && (static_cast<unsigned char>(result[cut]) & 0xC0) == 0x80) {
            --cut;
        }
        result.resize(cut);
        const auto trimmed = result.find_last_not_of(" .");
        result = trimmed == std::string::npos ? std::string() : result.substr(0, trimmed + 1);
    }

    std::string errorMessage;
    if (result.empty() || !ValidateRequestedFileName(result, errorMessage)) {
        return "video";
    }
    return result;
}

std::string SelectAvailableBaseName(
    const std::filesystem::path& saveDirectory,
    const std::string& requestedBaseName,
    const std::vector<DownloadTaskSnapshot>& reservedTasks) {
    const auto directoryKey = DirectoryKey(saveDirectory);

    for (int suffix = 0;; ++suffix) {
        const std::string candidate = suffix == 0
            ? requestedBaseName
            : requestedBaseName + "-" + std::to_string(suffix);
        const auto candidateNative = FoldForComparison(std::filesystem::u8path(candidate).native());

        bool reserved = false;
        for (const auto& task : reservedTasks) {
            if (IsTerminalStatus(task.status) || DirectoryKey(std::filesystem::u8path(task.saveDirectory)) != directoryKey) {
                continue;
            }
            const auto& occupied = task.resolvedFileName.empty() ? task.requestedFileName : task.resolvedFileName;
            if (FoldForComparison(std::filesystem::u8path(occupied).native()) == candidateNative) {
                reserved = true;
                break;
            }
        }

        if (!reserved && !BaseNameExistsOnDisk(saveDirectory, std::filesystem::u8path(candidate).native())) {
            return candidate;
        }
    }
}

} // namespace md
