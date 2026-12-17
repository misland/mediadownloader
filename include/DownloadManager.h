#pragma once

#include "AppLogger.h"
#include "DownloadOptions.h"
#include "DownloadTask.h"
#include "NetworkOptions.h"
#include "ProgressParser.h"
#include "ToolLocator.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace md {

class YtDlpRunner;

struct DownloadRequest {
    std::string url;
    std::filesystem::path saveDirectory;
    std::string requestedFileName;
    DownloadOptions options;
    NetworkOptions network;
};

class DownloadManager {
public:
    using EventSink = std::function<void(const DownloadTaskSnapshot&)>;

    DownloadManager(ToolPaths tools, AppLogger* logger);
    ~DownloadManager();

    DownloadManager(const DownloadManager&) = delete;
    DownloadManager& operator=(const DownloadManager&) = delete;

    std::uint64_t AddTask(const DownloadRequest& request);
    bool CancelTask(std::uint64_t taskId);
    void Tick();
    void Shutdown();
    void SetEventSink(EventSink sink);

    std::vector<DownloadTaskSnapshot> GetTasks() const;
    std::optional<DownloadTaskSnapshot> GetTask(std::uint64_t taskId) const;

private:
    mutable std::mutex mutex_;
    std::map<std::uint64_t, DownloadTask> tasks_;
    std::map<std::uint64_t, std::shared_ptr<YtDlpRunner>> runners_;
    std::map<std::uint64_t, std::shared_ptr<YtDlpRunner>> subtitleRunners_;
    std::uint64_t nextId_{1};
    std::uint64_t nextEventSequence_{1};
    ToolPaths tools_;
    AppLogger* logger_;
    EventSink eventSink_;
    std::vector<DownloadTaskSnapshot> pendingEvents_;
    bool shuttingDown_{false};

    void EmitLocked(const DownloadTask& task);
    void DrainEvents();
    void Notify(const DownloadTaskSnapshot& snapshot);
    void HandleActivity(std::uint64_t taskId);
    void HandleProgress(std::uint64_t taskId, const ProgressInfo& progress);
    void HandleFile(std::uint64_t taskId, const std::string& filePath);
    void HandleSubtitleFile(std::uint64_t taskId, const std::string& filePath);
    void HandlePostProcessing(std::uint64_t taskId);
    void HandleLog(std::uint64_t taskId, const std::string& line, bool isStderr);
    void HandleExit(std::uint64_t taskId, int exitCode, const std::string& stderrTail);
    void HandleSubtitleExit(std::uint64_t taskId, int exitCode, const std::string& stderrTail);
    void StartSubtitleStage(const DownloadTaskSnapshot& task);
    void CleanupTemporaryFiles(const DownloadTaskSnapshot& task);
    std::vector<std::string> BuildExtraArguments(const DownloadTaskSnapshot& task, bool subtitleStage) const;
    std::shared_ptr<YtDlpRunner> CreateRunner(const DownloadTaskSnapshot& task, bool subtitleStage);
};

} // namespace md
