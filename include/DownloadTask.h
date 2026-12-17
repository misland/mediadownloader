#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace md {

enum class DownloadStatus {
    Queued,
    Starting,
    Downloading,
    PostProcessing,
    Completed,
    Failed,
    Cancelling,
    Cancelled
};

struct DownloadTaskSnapshot {
    std::uint64_t id{};
    std::uint64_t eventSequence{};
    std::string url;
    std::string saveDirectory;
    std::string requestedFileName;
    std::string resolvedFileName;
    std::string outputFilePath;

    // Choices made in the probe dialog; empty means "let yt-dlp decide".
    std::string formatSelector;
    std::vector<std::string> subtitleLanguages;
    std::string proxy;
    std::string cookiesBrowser;
    std::string cookiesFile;

    DownloadStatus status{DownloadStatus::Queued};
    bool cancelRequested{false};
    bool timedOut{false};
    bool subtitlesAttempted{false};
    std::string warningMessage;
    std::vector<std::string> subtitleFiles;

    double progress{0.0};
    bool progressKnown{false};
    double speedBytesPerSecond{0.0};
    std::int64_t downloadedBytes{0};
    std::int64_t totalBytes{0};
    std::int64_t etaSeconds{-1};
    std::int64_t lastActivityEpochMs{0};

    long processId{-1};
    int exitCode{-1};
    std::string errorMessage;
};

struct DownloadTask : DownloadTaskSnapshot {
    std::int64_t lastProgressNotificationMs{0};
};

bool IsTerminalStatus(DownloadStatus status);
bool IsRunningStatus(DownloadStatus status);
std::int64_t NowEpochMs();

// Returns true when the name is valid on Windows. The error text is Chinese for UI display.
bool ValidateRequestedFileName(const std::string& name, std::string& errorMessage);

// Turns arbitrary text (for example a video title) into a valid Windows base name.
// Returns "video" when nothing usable remains.
std::string SanitizeFileName(const std::string& text, size_t maxLength = 100);

// Selects <base>, <base>-1, ... while checking both files and queued/running reservations.
std::string SelectAvailableBaseName(
    const std::filesystem::path& saveDirectory,
    const std::string& requestedBaseName,
    const std::vector<DownloadTaskSnapshot>& reservedTasks);

} // namespace md
