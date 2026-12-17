#include "DownloadManager.h"

#include "YtDlpRunner.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <system_error>

namespace md {
namespace {

std::string ErrorSummary(std::string text, int exitCode) {
    while (!text.empty() && (text.back() == '\r' || text.back() == '\n' || text.back() == ' ' || text.back() == '\t')) {
        text.pop_back();
    }
    if (text.empty()) {
        return "yt-dlp 启动或运行失败，退出码：" + std::to_string(exitCode) + "。";
    }
    const auto lastNewLine = text.find_last_of("\r\n");
    std::string summary = lastNewLine == std::string::npos ? text : text.substr(lastNewLine + 1);
    if (summary.empty()) {
        summary = text;
    }
    constexpr size_t kMaximumSummary = 600;
    if (summary.size() > kMaximumSummary) {
        summary = "…" + summary.substr(summary.size() - kMaximumSummary);
    }
    return summary;
}

} // namespace

DownloadManager::DownloadManager(ToolPaths tools, AppLogger* logger)
    : tools_(std::move(tools)), logger_(logger) {}

DownloadManager::~DownloadManager() {
    Shutdown();
}

void DownloadManager::SetEventSink(EventSink sink) {
    std::lock_guard<std::mutex> lock(mutex_);
    eventSink_ = std::move(sink);
}

std::uint64_t DownloadManager::AddTask(const DownloadRequest& request) {
    std::uint64_t id;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        DownloadTask task;
        task.id = nextId_++;
        task.url = request.url;
        task.saveDirectory = request.saveDirectory.u8string();
        task.requestedFileName = request.requestedFileName;
        task.formatSelector = request.options.formatSelector;
        task.subtitleLanguages = request.options.subtitleLanguages;
        task.proxy = request.network.proxy;
        task.cookiesBrowser = request.network.cookiesBrowser;
        task.cookiesFile = request.network.cookiesFile;
        task.lastActivityEpochMs = NowEpochMs();
        id = task.id;
        tasks_.emplace(id, std::move(task));
        EmitLocked(tasks_.at(id));
    }
    if (logger_) {
        logger_->Info("任务已加入队列，URL=" + request.url + " ，目录=" + request.saveDirectory.u8string() +
                      (request.options.formatSelector.empty()
                           ? std::string()
                           : " ，格式=" + request.options.formatSelector) +
                      (request.options.subtitleLanguages.empty()
                           ? std::string()
                           : " ，字幕=" + [&] {
                                 std::string joined;
                                 for (const auto& language : request.options.subtitleLanguages) {
                                     if (!joined.empty()) {
                                         joined += ",";
                                     }
                                     joined += language;
                                 }
                                 return joined;
                             }()),
                      id);
    }
    DrainEvents();
    return id;
}

bool DownloadManager::CancelTask(std::uint64_t taskId) {
    std::vector<std::shared_ptr<YtDlpRunner>> runners;
    bool found = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = tasks_.find(taskId);
        if (it == tasks_.end() || IsTerminalStatus(it->second.status)) {
            return false;
        }
        found = true;
        auto& task = it->second;
        task.cancelRequested = true;
        task.speedBytesPerSecond = 0.0;
        task.lastActivityEpochMs = NowEpochMs();
        if (task.status == DownloadStatus::Queued) {
            task.status = DownloadStatus::Cancelled;
        } else {
            task.status = DownloadStatus::Cancelling;
            const auto runnerIt = runners_.find(taskId);
            if (runnerIt != runners_.end()) {
                runners.push_back(runnerIt->second);
            }
            const auto subtitleIt = subtitleRunners_.find(taskId);
            if (subtitleIt != subtitleRunners_.end()) {
                runners.push_back(subtitleIt->second);
            }
        }
        EmitLocked(task);
    }
    for (const auto& runner : runners) {
        runner->Terminate();
    }
    if (logger_) {
        logger_->Info("用户请求取消任务。", taskId);
    }
    DrainEvents();
    return found;
}

void DownloadManager::Tick() {
    std::vector<std::shared_ptr<YtDlpRunner>> finishedRunners;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto it = runners_.begin(); it != runners_.end();) {
            if (it->second->IsFinished()) {
                finishedRunners.push_back(it->second);
                it = runners_.erase(it);
            } else {
                ++it;
            }
        }
        for (auto it = subtitleRunners_.begin(); it != subtitleRunners_.end();) {
            if (it->second->IsFinished()) {
                finishedRunners.push_back(it->second);
                it = subtitleRunners_.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (const auto& runner : finishedRunners) {
        runner->Join();
    }

    const auto now = NowEpochMs();
    std::vector<std::shared_ptr<YtDlpRunner>> terminate;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& [id, task] : tasks_) {
            const bool canTimeOut = task.status == DownloadStatus::Starting ||
                                    task.status == DownloadStatus::Downloading ||
                                    task.status == DownloadStatus::PostProcessing;
            const bool shouldForce = task.status == DownloadStatus::Cancelling &&
                                     now - task.lastActivityEpochMs >= 5000;
            if (!canTimeOut && !shouldForce) {
                continue;
            }
            if (canTimeOut && now - task.lastActivityEpochMs < 30000) {
                continue;
            }
            if (canTimeOut) {
                task.timedOut = true;
                task.status = DownloadStatus::Cancelling;
                task.errorMessage = "下载超时（30 秒无响应），正在终止任务。";
                task.speedBytesPerSecond = 0.0;
                EmitLocked(task);
                if (logger_) {
                    logger_->Warning("任务连续 30 秒无响应，终止进程树。", id);
                }
            }
            const auto runner = runners_.find(id);
            if (runner != runners_.end()) {
                terminate.push_back(runner->second);
            }
            const auto subtitleRunner = subtitleRunners_.find(id);
            if (subtitleRunner != subtitleRunners_.end()) {
                terminate.push_back(subtitleRunner->second);
            }
            task.lastActivityEpochMs = now;
        }
    }
    for (const auto& runner : terminate) {
        runner->Terminate();
    }

    while (true) {
        DownloadTaskSnapshot starting;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (shuttingDown_) {
                break;
            }
            const auto running = static_cast<size_t>(std::count_if(
                tasks_.begin(), tasks_.end(), [](const auto& entry) { return IsRunningStatus(entry.second.status); }));
            if (running >= 2) {
                break;
            }
            const auto next = std::find_if(tasks_.begin(), tasks_.end(), [](const auto& entry) {
                return entry.second.status == DownloadStatus::Queued;
            });
            if (next == tasks_.end()) {
                break;
            }
            auto& task = next->second;
            task.status = DownloadStatus::Starting;
            task.lastActivityEpochMs = NowEpochMs();
            task.errorMessage.clear();
            starting = task;
            EmitLocked(task);
        }

        if (!tools_.HasYtDlp()) {
            HandleExit(starting.id, -1, "未找到应用程序根目录下的 yt-dlp.exe，无法启动下载。");
            continue;
        }
        if (starting.formatSelector.find('+') != std::string::npos && !tools_.HasFfmpeg()) {
            HandleExit(starting.id, -1,
                       "所选格式需要 FFmpeg 合并音视频，但未找到 ffmpeg.exe。请改选带音轨的格式，或补齐 FFmpeg。");
            continue;
        }

        std::vector<DownloadTaskSnapshot> reservations;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& [id, task] : tasks_) {
                if (id != starting.id && !IsTerminalStatus(task.status)) {
                    reservations.push_back(task);
                }
            }
        }
        starting.resolvedFileName = SelectAvailableBaseName(
            std::filesystem::u8path(starting.saveDirectory), starting.requestedFileName, reservations);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto it = tasks_.find(starting.id);
            if (it == tasks_.end() || IsTerminalStatus(it->second.status)) {
                continue;
            }
            it->second.resolvedFileName = starting.resolvedFileName;
            starting = it->second;
            EmitLocked(it->second);
        }
        if (logger_) {
            logger_->Info("锁定输出基名：" + starting.resolvedFileName, starting.id);
        }

        auto runner = CreateRunner(starting, false);
        std::string startError;
        if (!runner->Start(startError)) {
            runner->Join();
            HandleExit(starting.id, -1, startError);
            continue;
        }
        {
            std::lock_guard<std::mutex> lock(mutex_);
            runners_[starting.id] = runner;
            const auto it = tasks_.find(starting.id);
            if (it != tasks_.end() && !IsTerminalStatus(it->second.status)) {
                it->second.processId = runner->GetProcessId();
                EmitLocked(it->second);
            }
        }
        if (logger_) {
            logger_->Info("yt-dlp 子进程已启动，PID=" + std::to_string(runner->GetProcessId()), starting.id);
        }
    }
    DrainEvents();
}

void DownloadManager::Shutdown() {
    std::vector<std::shared_ptr<YtDlpRunner>> runners;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shuttingDown_) {
            return;
        }
        shuttingDown_ = true;
        eventSink_ = {};
        pendingEvents_.clear();
        for (auto& [id, task] : tasks_) {
            if (IsTerminalStatus(task.status)) {
                continue;
            }
            task.cancelRequested = true;
            if (task.status == DownloadStatus::Queued) {
                task.status = DownloadStatus::Cancelled;
            } else {
                task.status = DownloadStatus::Cancelling;
            }
        }
        for (const auto& [id, runner] : runners_) {
            runners.push_back(runner);
        }
        for (const auto& [id, runner] : subtitleRunners_) {
            runners.push_back(runner);
        }
    }
    for (const auto& runner : runners) {
        runner->Terminate();
    }
    for (const auto& runner : runners) {
        runner->Join();
    }
    std::lock_guard<std::mutex> lock(mutex_);
    runners_.clear();
    subtitleRunners_.clear();
    pendingEvents_.clear();
}

std::vector<DownloadTaskSnapshot> DownloadManager::GetTasks() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<DownloadTaskSnapshot> result;
    result.reserve(tasks_.size());
    for (const auto& [id, task] : tasks_) {
        result.push_back(task);
    }
    return result;
}

std::optional<DownloadTaskSnapshot> DownloadManager::GetTask(std::uint64_t taskId) const {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = tasks_.find(taskId);
    if (it == tasks_.end()) {
        return std::nullopt;
    }
    return it->second;
}

void DownloadManager::EmitLocked(const DownloadTask& task) {
    DownloadTaskSnapshot snapshot = task;
    snapshot.eventSequence = nextEventSequence_++;
    pendingEvents_.push_back(std::move(snapshot));
}

void DownloadManager::DrainEvents() {
    std::vector<DownloadTaskSnapshot> events;
    EventSink sink;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        events.swap(pendingEvents_);
        sink = eventSink_;
    }
    if (sink) {
        for (const auto& event : events) {
            sink(event);
        }
    }
}

void DownloadManager::Notify(const DownloadTaskSnapshot& snapshot) {
    EventSink sink;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        sink = eventSink_;
    }
    if (sink) {
        sink(snapshot);
    }
}

void DownloadManager::HandleActivity(std::uint64_t taskId) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = tasks_.find(taskId);
    if (it != tasks_.end() && !IsTerminalStatus(it->second.status)) {
        it->second.lastActivityEpochMs = NowEpochMs();
    }
}

void DownloadManager::HandleProgress(std::uint64_t taskId, const ProgressInfo& progress) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = tasks_.find(taskId);
        if (it == tasks_.end() || IsTerminalStatus(it->second.status)) {
            return;
        }
        auto& task = it->second;
        const auto now = NowEpochMs();
        task.lastActivityEpochMs = now;
        task.downloadedBytes = progress.downloadedBytes;
        task.speedBytesPerSecond = progress.speedBytesPerSecond;
        task.etaSeconds = progress.etaSeconds;
        task.progressKnown = progress.totalKnown;
        task.totalBytes = progress.totalKnown ? progress.totalBytes : 0;
        if (progress.totalKnown) {
            task.progress = std::clamp(100.0 * static_cast<double>(progress.downloadedBytes) /
                                           static_cast<double>(progress.totalBytes),
                                       0.0, 100.0);
        }
        bool statusChanged = false;
        if (task.status != DownloadStatus::Cancelling) {
            const auto newStatus = progress.status == "finished" ? DownloadStatus::PostProcessing
                                                                 : DownloadStatus::Downloading;
            statusChanged = task.status != newStatus;
            task.status = newStatus;
            if (newStatus == DownloadStatus::PostProcessing && progress.totalKnown) {
                task.progress = 100.0;
            }
        }
        if (statusChanged || now - task.lastProgressNotificationMs >= 100) {
            task.lastProgressNotificationMs = now;
            EmitLocked(task);
        }
    }
    DrainEvents();
}

void DownloadManager::HandleFile(std::uint64_t taskId, const std::string& filePath) {
    std::int64_t finalFileSize = -1;
    try {
        std::error_code sizeError;
        const auto size = std::filesystem::file_size(std::filesystem::u8path(filePath), sizeError);
        if (!sizeError && size <= static_cast<std::uintmax_t>(INT64_MAX)) {
            finalFileSize = static_cast<std::int64_t>(size);
        }
    } catch (const std::exception&) {
        // A malformed child-output path must not terminate a worker thread or the GUI.
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = tasks_.find(taskId);
        if (it == tasks_.end() || IsTerminalStatus(it->second.status)) {
            return;
        }
        auto& task = it->second;
        task.outputFilePath = filePath;
        task.lastActivityEpochMs = NowEpochMs();
        if (finalFileSize >= 0) {
            task.downloadedBytes = finalFileSize;
            task.totalBytes = finalFileSize;
            task.progressKnown = true;
            task.progress = 100.0;
        }
        if (task.status != DownloadStatus::Cancelling) {
            task.status = DownloadStatus::PostProcessing;
        }
        EmitLocked(task);
    }
    if (logger_) {
        logger_->Info("最终文件路径：" + filePath, taskId);
    }
    DrainEvents();
}

void DownloadManager::HandleSubtitleFile(std::uint64_t taskId, const std::string& filePath) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = tasks_.find(taskId);
        if (it == tasks_.end() || IsTerminalStatus(it->second.status)) {
            return;
        }
        auto& task = it->second;
        task.lastActivityEpochMs = NowEpochMs();
        task.subtitleFiles.push_back(filePath);
        EmitLocked(task);
    }
    if (logger_) {
        logger_->Info("字幕文件路径：" + filePath, taskId);
    }
    DrainEvents();
}

void DownloadManager::HandlePostProcessing(std::uint64_t taskId) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = tasks_.find(taskId);
        if (it == tasks_.end() || IsTerminalStatus(it->second.status) ||
            it->second.status == DownloadStatus::Cancelling) {
            return;
        }
        auto& task = it->second;
        task.lastActivityEpochMs = NowEpochMs();
        if (task.status != DownloadStatus::PostProcessing) {
            task.status = DownloadStatus::PostProcessing;
            EmitLocked(task);
        }
    }
    DrainEvents();
}

void DownloadManager::HandleLog(std::uint64_t taskId, const std::string& line, bool isStderr) {
    if (logger_) {
        if (isStderr) {
            logger_->Warning(line, taskId);
        } else {
            logger_->Info(line, taskId);
        }
    }
}

void DownloadManager::HandleExit(std::uint64_t taskId, int exitCode, const std::string& stderrTail) {
    DownloadTaskSnapshot completed;
    bool cleanup = false;
    bool startSubtitles = false;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = tasks_.find(taskId);
        if (it == tasks_.end()) {
            return;
        }
        auto& task = it->second;
        task.exitCode = exitCode;
        task.speedBytesPerSecond = 0.0;
        task.lastActivityEpochMs = NowEpochMs();
        if (task.timedOut) {
            task.status = DownloadStatus::Failed;
            task.errorMessage = "下载超时（30 秒无响应），yt-dlp 及其子进程已终止。";
            cleanup = true;
        } else if (task.cancelRequested) {
            task.status = DownloadStatus::Cancelled;
            task.errorMessage.clear();
            cleanup = true;
        } else if (exitCode == 0) {
            if (!task.subtitleLanguages.empty() && !task.subtitlesAttempted) {
                // Subtitles run as a separate stage: a subtitle failure must never
                // discard a video that has already been downloaded.
                task.subtitlesAttempted = true;
                task.status = DownloadStatus::PostProcessing;
                task.progress = 100.0;
                task.progressKnown = true;
                task.errorMessage.clear();
                startSubtitles = true;
            } else {
                task.status = DownloadStatus::Completed;
                task.errorMessage.clear();
                task.progress = 100.0;
                task.progressKnown = true;
            }
        } else {
            task.status = DownloadStatus::Failed;
            task.errorMessage = ErrorSummary(stderrTail, exitCode);
            cleanup = true;
        }
        completed = task;
        EmitLocked(task);
    }
    if (cleanup) {
        CleanupTemporaryFiles(completed);
    }
    if (startSubtitles) {
        if (logger_) {
            logger_->Info("视频阶段完成，开始下载字幕。", taskId);
        }
        StartSubtitleStage(completed);
    }
    if (logger_) {
        if (completed.status == DownloadStatus::Completed) {
            logger_->Info("任务完成。", taskId);
        } else if (completed.status == DownloadStatus::Cancelled) {
            logger_->Info("任务已取消。", taskId);
        } else if (completed.status == DownloadStatus::Failed) {
            logger_->Error(completed.errorMessage + "（退出码 " + std::to_string(exitCode) + "）", taskId);
        }
    }
    DrainEvents();
}

void DownloadManager::HandleSubtitleExit(std::uint64_t taskId, int exitCode, const std::string& stderrTail) {
    DownloadTaskSnapshot completed;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = tasks_.find(taskId);
        if (it == tasks_.end()) {
            return;
        }
        auto& task = it->second;
        task.speedBytesPerSecond = 0.0;
        task.lastActivityEpochMs = NowEpochMs();
        if (task.cancelRequested) {
            task.status = DownloadStatus::Cancelled;
            task.errorMessage.clear();
        } else {
            // The video file is already on disk, so subtitle problems are warnings only.
            task.status = DownloadStatus::Completed;
            task.errorMessage.clear();
            task.progress = 100.0;
            task.progressKnown = true;
            if (task.timedOut) {
                task.warningMessage = "字幕下载超时（30 秒无响应），视频文件已保留。";
            } else if (exitCode != 0) {
                task.warningMessage = "字幕下载失败（视频已保留）：" + ErrorSummary(stderrTail, exitCode);
            } else {
                task.warningMessage.clear();
            }
        }
        completed = task;
        EmitLocked(task);
    }
    if (logger_) {
        if (completed.warningMessage.empty()) {
            logger_->Info("字幕阶段完成，任务成功。", taskId);
        } else {
            logger_->Warning(completed.warningMessage, taskId);
        }
    }
    DrainEvents();
}

void DownloadManager::StartSubtitleStage(const DownloadTaskSnapshot& task) {
    if (!tools_.HasYtDlp()) {
        HandleSubtitleExit(task.id, -1, "未找到应用程序根目录下的 yt-dlp.exe。");
        return;
    }
    auto runner = CreateRunner(task, true);
    std::string startError;
    if (!runner->Start(startError)) {
        runner->Join();
        HandleSubtitleExit(task.id, -1, startError);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        subtitleRunners_[task.id] = runner;
    }
    if (logger_) {
        logger_->Info("字幕子进程已启动，PID=" + std::to_string(runner->GetProcessId()), task.id);
    }
}

void DownloadManager::CleanupTemporaryFiles(const DownloadTaskSnapshot& task) {
    if (task.resolvedFileName.empty()) {
        return;
    }
    const auto directory = std::filesystem::u8path(task.saveDirectory);
    const auto prefix = std::filesystem::u8path(task.resolvedFileName).filename().native() +
                        std::filesystem::path::value_type('.');
    std::error_code ec;
    for (std::filesystem::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        const auto path = it->path();
        const auto name = path.filename().native();
        if (name.compare(0, prefix.size(), prefix) != 0) {
            continue;
        }
        auto extension = path.extension().native();
#ifdef _WIN32
        std::transform(extension.begin(), extension.end(), extension.begin(), [](wchar_t c) {
            return static_cast<wchar_t>(std::towlower(c));
        });
#else
        std::transform(extension.begin(), extension.end(), extension.begin(), [](char c) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        });
#endif
        const auto part = std::filesystem::path(".part").native();
        const auto ytdl = std::filesystem::path(".ytdl").native();
        if (extension == part || extension == ytdl) {
            std::filesystem::remove(path, ec);
            if (ec) {
                if (logger_) {
                    logger_->Warning("清理临时文件失败：" + path.u8string(), task.id);
                }
                ec.clear();
            }
        }
    }
}

std::vector<std::string> DownloadManager::BuildExtraArguments(const DownloadTaskSnapshot& task,
                                                              bool subtitleStage) const {
    std::vector<std::string> arguments;
    if (subtitleStage) {
        arguments.push_back("--skip-download");
        arguments.push_back("--write-subs");
        arguments.push_back("--write-auto-subs");
        std::string languages;
        for (const auto& language : task.subtitleLanguages) {
            if (!languages.empty()) {
                languages += ",";
            }
            languages += language;
        }
        arguments.push_back("--sub-langs");
        arguments.push_back(languages);
        arguments.push_back("--sub-format");
        arguments.push_back("srt");
    } else if (!task.formatSelector.empty()) {
        arguments.push_back("-f");
        arguments.push_back(task.formatSelector);
        if (task.formatSelector.find('+') != std::string::npos) {
            arguments.push_back("--merge-output-format");
            arguments.push_back("mp4");
        }
    }

    NetworkOptions network;
    network.proxy = task.proxy;
    network.cookiesBrowser = task.cookiesBrowser;
    network.cookiesFile = task.cookiesFile;
    const auto networkArguments = BuildNetworkArguments(network);
    arguments.insert(arguments.end(), networkArguments.begin(), networkArguments.end());
    return arguments;
}

std::shared_ptr<YtDlpRunner> DownloadManager::CreateRunner(const DownloadTaskSnapshot& task,
                                                          bool subtitleStage) {
    YtDlpRunner::Callbacks callbacks;
    const auto id = task.id;
    callbacks.onActivity = [this, id] { HandleActivity(id); };
    callbacks.onProgress = [this, id, subtitleStage](const ProgressInfo& progress) {
        if (!subtitleStage) {
            HandleProgress(id, progress);
        }
    };
    callbacks.onFile = [this, id, subtitleStage](const std::string& file) {
        if (subtitleStage) {
            HandleSubtitleFile(id, file);
        } else {
            HandleFile(id, file);
        }
    };
    callbacks.onPostProcessing = [this, id] { HandlePostProcessing(id); };
    callbacks.onLog = [this, id](const std::string& line, bool isErrorOutput) {
        HandleLog(id, line, isErrorOutput);
    };
    callbacks.onExit = [this, id, subtitleStage](int exitCode, const std::string& error) {
        if (subtitleStage) {
            HandleSubtitleExit(id, exitCode, error);
        } else {
            HandleExit(id, exitCode, error);
        }
    };
    return std::make_shared<YtDlpRunner>(tools_, std::filesystem::u8path(task.saveDirectory),
                                         task.resolvedFileName, task.url,
                                         BuildExtraArguments(task, subtitleStage), std::move(callbacks));
}

} // namespace md
