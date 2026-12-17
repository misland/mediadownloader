#pragma once

#include "ProgressParser.h"
#include "ToolLocator.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace md {

class YtDlpRunner {
public:
    struct Callbacks {
        std::function<void()> onActivity;
        std::function<void(const ProgressInfo&)> onProgress;
        std::function<void(const std::string&)> onFile;
        std::function<void()> onPostProcessing;
        std::function<void(const std::string&, bool)> onLog;
        std::function<void(int, const std::string&)> onExit;
    };

    // extraArguments carries format selectors, network options and subtitle flags.
    YtDlpRunner(
        ToolPaths tools,
        std::filesystem::path saveDirectory,
        std::string outputBaseName,
        std::string url,
        std::vector<std::string> extraArguments,
        Callbacks callbacks);
    ~YtDlpRunner();

    YtDlpRunner(const YtDlpRunner&) = delete;
    YtDlpRunner& operator=(const YtDlpRunner&) = delete;

    bool Start(std::string& errorMessage);
    void Terminate();
    void Join();
    bool IsFinished() const { return finished_.load(); }
    long GetProcessId() const { return static_cast<long>(processId_.load()); }

private:
    struct Impl;
    Impl* impl_;

    ToolPaths tools_;
    std::filesystem::path saveDirectory_;
    std::string outputBaseName_;
    std::string url_;
    std::vector<std::string> extraArguments_;
    Callbacks callbacks_;
    ProgressParser stdoutParser_;
    std::string recentStderr_;
    mutable std::mutex stderrMutex_;
    std::atomic<bool> finished_{false};
    std::atomic<std::uint32_t> processId_{0};

    void ReadStdout();
    void ReadStderr();
    void WaitForProcess();
    void ConsumeStdout(const std::string& chunk);
    void AppendStderr(const std::string& chunk);
    std::string GetRecentStderr() const;
};

} // namespace md
