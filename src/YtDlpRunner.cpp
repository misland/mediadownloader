#include "YtDlpRunner.h"

#include "ProcessUtils.h"

#include <algorithm>
#include <cstring>
#include <cwchar>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace md {
namespace {

#ifdef _WIN32
void CloseHandleChecked(HANDLE& handle) {
    if (handle && handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
        handle = nullptr;
    }
}
#endif

bool ContainsPostProcessingMarker(const std::string& line) {
    return line.find("[Merger]") != std::string::npos ||
           line.find("[PostProcess]") != std::string::npos ||
           line.find("[VideoConvertor]") != std::string::npos ||
           line.find("[ExtractAudio]") != std::string::npos ||
           line.find("[Fixup") != std::string::npos;
}

} // namespace

struct YtDlpRunner::Impl {
    std::thread stdoutThread;
    std::thread stderrThread;
    std::thread waitThread;
#ifdef _WIN32
    HANDLE processHandle{nullptr};
    HANDLE jobHandle{nullptr};
    HANDLE stdoutRead{nullptr};
    HANDLE stderrRead{nullptr};
#endif
};

YtDlpRunner::YtDlpRunner(
    ToolPaths tools,
    std::filesystem::path saveDirectory,
    std::string outputBaseName,
    std::string url,
    std::vector<std::string> extraArguments,
    Callbacks callbacks)
    : impl_(new Impl()),
      tools_(std::move(tools)),
      saveDirectory_(std::move(saveDirectory)),
      outputBaseName_(std::move(outputBaseName)),
      url_(std::move(url)),
      extraArguments_(std::move(extraArguments)),
      callbacks_(std::move(callbacks)) {}

YtDlpRunner::~YtDlpRunner() {
    Terminate();
    Join();
    delete impl_;
}

bool YtDlpRunner::Start(std::string& errorMessage) {
#ifdef _WIN32
    if (!tools_.HasYtDlp()) {
        errorMessage = "未找到应用程序根目录下的 yt-dlp.exe。";
        return false;
    }

    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;

    HANDLE stdoutWrite = nullptr;
    HANDLE stderrWrite = nullptr;
    if (!CreatePipe(&impl_->stdoutRead, &stdoutWrite, &security, 0) ||
        !SetHandleInformation(impl_->stdoutRead, HANDLE_FLAG_INHERIT, 0)) {
        errorMessage = WindowsErrorText(GetLastError(), "创建 stdout 管道");
        CloseHandleChecked(impl_->stdoutRead);
        CloseHandleChecked(stdoutWrite);
        return false;
    }
    if (!CreatePipe(&impl_->stderrRead, &stderrWrite, &security, 0) ||
        !SetHandleInformation(impl_->stderrRead, HANDLE_FLAG_INHERIT, 0)) {
        errorMessage = WindowsErrorText(GetLastError(), "创建 stderr 管道");
        CloseHandleChecked(impl_->stdoutRead);
        CloseHandleChecked(stdoutWrite);
        CloseHandleChecked(impl_->stderrRead);
        CloseHandleChecked(stderrWrite);
        return false;
    }

    impl_->jobHandle = CreateJobObjectW(nullptr, nullptr);
    if (!impl_->jobHandle) {
        errorMessage = WindowsErrorText(GetLastError(), "创建 Windows Job Object");
        CloseHandleChecked(impl_->stdoutRead);
        CloseHandleChecked(impl_->stderrRead);
        CloseHandleChecked(stdoutWrite);
        CloseHandleChecked(stderrWrite);
        return false;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION jobInfo{};
    jobInfo.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(impl_->jobHandle, JobObjectExtendedLimitInformation, &jobInfo,
                                 sizeof(jobInfo))) {
        errorMessage = WindowsErrorText(GetLastError(), "配置 Windows Job Object");
        CloseHandleChecked(impl_->jobHandle);
        CloseHandleChecked(impl_->stdoutRead);
        CloseHandleChecked(impl_->stderrRead);
        CloseHandleChecked(stdoutWrite);
        CloseHandleChecked(stderrWrite);
        return false;
    }

    std::vector<std::string> arguments{
        tools_.ytDlp.u8string(),
        "--ignore-config",
        "--no-overwrites",
        "--newline",
        // yt-dlp disables progress for non-interactive stdout unless explicitly enabled.
        "--progress",
        "--progress-template",
        "download:__MD_PROGRESS__%(progress.status)s|%(progress.downloaded_bytes)s|"
        "%(progress.total_bytes)s|%(progress.total_bytes_estimate)s|%(progress.speed)s|%(progress.eta)s",
        "--print",
        "after_move:__MD_FILE__%(filepath)s",
        "-P",
        saveDirectory_.u8string(),
        "-o",
        outputBaseName_ + ".%(ext)s",
    };
    if (tools_.HasFfmpeg()) {
        arguments.push_back("--ffmpeg-location");
        arguments.push_back(tools_.FfmpegDirectory().u8string());
    }
    arguments.insert(arguments.end(), extraArguments_.begin(), extraArguments_.end());
    arguments.push_back(url_);

    std::wstring commandLine;
    for (const auto& argument : arguments) {
        if (!commandLine.empty()) {
            commandLine.push_back(L' ');
        }
        commandLine += QuoteWindowsArgument(Utf8ToWide(argument));
    }
    std::vector<wchar_t> mutableCommand(commandLine.begin(), commandLine.end());
    mutableCommand.push_back(L'\0');

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    startup.hStdOutput = stdoutWrite;
    startup.hStdError = stderrWrite;
    PROCESS_INFORMATION process{};

    const auto applicationName = tools_.ytDlp.native();
    const auto workingDirectory = tools_.applicationDirectory.native();
    auto environmentBlock = CreateUtf8EnvironmentBlock();
    const BOOL created = CreateProcessW(
        applicationName.c_str(), mutableCommand.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT, environmentBlock.data(),
        workingDirectory.empty() ? nullptr : workingDirectory.c_str(), &startup, &process);
    CloseHandleChecked(stdoutWrite);
    CloseHandleChecked(stderrWrite);
    if (!created) {
        errorMessage = WindowsErrorText(GetLastError(), "启动 yt-dlp.exe");
        CloseHandleChecked(impl_->jobHandle);
        CloseHandleChecked(impl_->stdoutRead);
        CloseHandleChecked(impl_->stderrRead);
        return false;
    }

    impl_->processHandle = process.hProcess;
    processId_.store(process.dwProcessId);
    if (!AssignProcessToJobObject(impl_->jobHandle, process.hProcess)) {
        errorMessage = WindowsErrorText(GetLastError(), "将 yt-dlp 关联到 Job Object");
        TerminateProcess(process.hProcess, 1);
        CloseHandle(process.hThread);
        CloseHandleChecked(impl_->processHandle);
        CloseHandleChecked(impl_->jobHandle);
        CloseHandleChecked(impl_->stdoutRead);
        CloseHandleChecked(impl_->stderrRead);
        processId_.store(0);
        return false;
    }
    ResumeThread(process.hThread);
    CloseHandle(process.hThread);

    try {
        impl_->stdoutThread = std::thread(&YtDlpRunner::ReadStdout, this);
        impl_->stderrThread = std::thread(&YtDlpRunner::ReadStderr, this);
        impl_->waitThread = std::thread(&YtDlpRunner::WaitForProcess, this);
    } catch (const std::exception& exception) {
        Terminate();
        Join();
        errorMessage = std::string("创建进程监控线程失败：") + exception.what();
        return false;
    }
    return true;
#else
    errorMessage = "当前构建仅实现了 Windows 进程后端。";
    return false;
#endif
}

void YtDlpRunner::ReadStdout() {
#ifdef _WIN32
    char buffer[8192];
    while (true) {
        DWORD read = 0;
        const BOOL ok = ReadFile(impl_->stdoutRead, buffer, static_cast<DWORD>(sizeof(buffer)), &read, nullptr);
        if (!ok || read == 0) {
            break;
        }
        if (callbacks_.onActivity) {
            callbacks_.onActivity();
        }
        ConsumeStdout(std::string(buffer, read));
    }
#endif
}

void YtDlpRunner::ReadStderr() {
#ifdef _WIN32
    ProgressParser lineParser;
    char buffer[4096];
    while (true) {
        DWORD read = 0;
        const BOOL ok = ReadFile(impl_->stderrRead, buffer, static_cast<DWORD>(sizeof(buffer)), &read, nullptr);
        if (!ok || read == 0) {
            break;
        }
        if (callbacks_.onActivity) {
            callbacks_.onActivity();
        }
        const std::string chunk(buffer, read);
        AppendStderr(chunk);
        lineParser.Consume(chunk, [&](const std::string& line) {
            if (!line.empty() && callbacks_.onLog) {
#ifdef _WIN32
                callbacks_.onLog(ChildTextToUtf8(line), true);
#else
                callbacks_.onLog(line, true);
#endif
            }
            if (ContainsPostProcessingMarker(line) && callbacks_.onPostProcessing) {
                callbacks_.onPostProcessing();
            }
        });
    }
#endif
}

void YtDlpRunner::ConsumeStdout(const std::string& chunk) {
    stdoutParser_.Consume(chunk, [&](const std::string& line) {
        if (const auto progress = ProgressParser::ParseProgressLine(line)) {
            if (callbacks_.onProgress) {
                callbacks_.onProgress(*progress);
            }
            return;
        }
        if (const auto file = ProgressParser::ParseFileLine(line)) {
            if (callbacks_.onFile) {
#ifdef _WIN32
                callbacks_.onFile(ChildTextToUtf8(*file));
#else
                callbacks_.onFile(*file);
#endif
            }
            return;
        }
        if (!line.empty() && callbacks_.onLog) {
#ifdef _WIN32
            callbacks_.onLog(ChildTextToUtf8(line), false);
#else
            callbacks_.onLog(line, false);
#endif
        }
        if (ContainsPostProcessingMarker(line) && callbacks_.onPostProcessing) {
            callbacks_.onPostProcessing();
        }
    });
}

void YtDlpRunner::AppendStderr(const std::string& chunk) {
    std::lock_guard<std::mutex> lock(stderrMutex_);
    recentStderr_ += chunk;
    constexpr size_t kTailLimit = 4096;
    if (recentStderr_.size() > kTailLimit) {
        recentStderr_.erase(0, recentStderr_.size() - kTailLimit);
    }
}

std::string YtDlpRunner::GetRecentStderr() const {
    std::lock_guard<std::mutex> lock(stderrMutex_);
    return recentStderr_;
}

void YtDlpRunner::WaitForProcess() {
#ifdef _WIN32
    WaitForSingleObject(impl_->processHandle, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(impl_->processHandle, &exitCode);
#endif
    if (impl_->stdoutThread.joinable()) {
        impl_->stdoutThread.join();
    }
    if (impl_->stderrThread.joinable()) {
        impl_->stderrThread.join();
    }
    stdoutParser_.Flush([&](const std::string& line) {
        if (const auto progress = ProgressParser::ParseProgressLine(line)) {
            if (callbacks_.onProgress) {
                callbacks_.onProgress(*progress);
            }
        } else if (const auto file = ProgressParser::ParseFileLine(line)) {
            if (callbacks_.onFile) {
#ifdef _WIN32
                callbacks_.onFile(ChildTextToUtf8(*file));
#else
                callbacks_.onFile(*file);
#endif
            }
        }
    });
#ifdef _WIN32
    CloseHandleChecked(impl_->stdoutRead);
    CloseHandleChecked(impl_->stderrRead);
    CloseHandleChecked(impl_->processHandle);
    CloseHandleChecked(impl_->jobHandle);
#endif
    if (callbacks_.onExit) {
#ifdef _WIN32
        callbacks_.onExit(static_cast<int>(exitCode), GetRecentStderr());
#else
        callbacks_.onExit(-1, GetRecentStderr());
#endif
    }
    finished_.store(true);
}

void YtDlpRunner::Terminate() {
#ifdef _WIN32
    if (impl_->jobHandle) {
        TerminateJobObject(impl_->jobHandle, 1);
    } else if (impl_->processHandle) {
        TerminateProcess(impl_->processHandle, 1);
    }
#endif
}

void YtDlpRunner::Join() {
    if (impl_->waitThread.joinable() && impl_->waitThread.get_id() != std::this_thread::get_id()) {
        impl_->waitThread.join();
    }
    if (impl_->stdoutThread.joinable() && impl_->stdoutThread.get_id() != std::this_thread::get_id()) {
        impl_->stdoutThread.join();
    }
    if (impl_->stderrThread.joinable() && impl_->stderrThread.get_id() != std::this_thread::get_id()) {
        impl_->stderrThread.join();
    }
#ifdef _WIN32
    CloseHandleChecked(impl_->stdoutRead);
    CloseHandleChecked(impl_->stderrRead);
    CloseHandleChecked(impl_->processHandle);
    CloseHandleChecked(impl_->jobHandle);
#endif
}

} // namespace md
