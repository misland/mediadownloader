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
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;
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
#else
void CloseFd(int& fd) {
    if (fd >= 0) {
        close(fd);
        fd = -1;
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
#else
    int stdoutFd{-1};
    int stderrFd{-1};
    pid_t pid{-1};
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
    if (!tools_.HasYtDlp()) {
        errorMessage = "未找到应用程序根目录下的 yt-dlp.exe。";
        return false;
    }

    // 参数列表两个平台共用：第一个元素是可执行文件路径（子进程的 argv[0]）。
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

#ifdef _WIN32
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
    // POSIX：fork + execve，结构与 Windows 分支一致（两个读线程 + 一个等待线程）。
    int stdoutPipe[2] = {-1, -1};
    int stderrPipe[2] = {-1, -1};
    int statusPipe[2] = {-1, -1};
    auto closeAll = [&] {
        close(stdoutPipe[0]);
        close(stdoutPipe[1]);
        close(stderrPipe[0]);
        close(stderrPipe[1]);
        close(statusPipe[0]);
        close(statusPipe[1]);
        stdoutPipe[0] = stdoutPipe[1] = -1;
        stderrPipe[0] = stderrPipe[1] = -1;
        statusPipe[0] = statusPipe[1] = -1;
    };
    if (pipe(stdoutPipe) != 0 || pipe(stderrPipe) != 0 || pipe(statusPipe) != 0) {
        errorMessage = std::string("创建管道失败：") + std::strerror(errno);
        closeAll();
        return false;
    }
    // 状态管道写端带 CLOEXEC：execve 成功后自动关闭，父进程读到 EOF 即表示启动成功。
    fcntl(statusPipe[1], F_SETFD, FD_CLOEXEC);

    std::vector<char*> argv;
    argv.reserve(arguments.size() + 1);
    for (auto& value : arguments) {
        argv.push_back(value.data());
    }
    argv.push_back(nullptr);

    // 子进程环境：继承当前环境，并强制 Python 输出 UTF-8（与 Windows 分支一致）。
    std::vector<std::string> envStorage;
    for (char** entry = environ; entry != nullptr && *entry != nullptr; ++entry) {
        if (std::strncmp(*entry, "PYTHONIOENCODING=", 17) == 0 ||
            std::strncmp(*entry, "PYTHONUTF8=", 11) == 0) {
            continue;
        }
        envStorage.emplace_back(*entry);
    }
    envStorage.emplace_back("PYTHONIOENCODING=utf-8");
    envStorage.emplace_back("PYTHONUTF8=1");
    std::vector<char*> envp;
    envp.reserve(envStorage.size() + 1);
    for (auto& value : envStorage) {
        envp.push_back(value.data());
    }
    envp.push_back(nullptr);

    const std::string executablePath = tools_.ytDlp.u8string();
    const std::string workingDirectoryPath = tools_.applicationDirectory.u8string();

    const pid_t pid = fork();
    if (pid < 0) {
        errorMessage = std::string("启动 yt-dlp 失败：") + std::strerror(errno);
        closeAll();
        return false;
    }
    if (pid == 0) {
        // 子进程：放进独立进程组，取消任务时可以连同 ffmpeg 等孙进程一起终止。
        // 这里只能调用异步信号安全的函数。
        setpgid(0, 0);
        dup2(stdoutPipe[1], STDOUT_FILENO);
        dup2(stderrPipe[1], STDERR_FILENO);
        close(stdoutPipe[0]);
        close(stdoutPipe[1]);
        close(stderrPipe[0]);
        close(stderrPipe[1]);
        close(statusPipe[0]);
        if (!workingDirectoryPath.empty() && chdir(workingDirectoryPath.c_str()) != 0) {
            const int code = errno;
            const ssize_t ignored = write(statusPipe[1], &code, sizeof(code));
            (void)ignored;
            _exit(127);
        }
        execve(executablePath.c_str(), argv.data(), envp.data());
        const int code = errno;
        const ssize_t ignored = write(statusPipe[1], &code, sizeof(code));
        (void)ignored;
        _exit(127);
    }

    close(stdoutPipe[1]);
    stdoutPipe[1] = -1;
    close(stderrPipe[1]);
    stderrPipe[1] = -1;
    close(statusPipe[1]);
    statusPipe[1] = -1;

    int execError = 0;
    ssize_t statusRead = 0;
    while (true) {
        statusRead = read(statusPipe[0], &execError, sizeof(execError));
        if (statusRead >= 0 || errno != EINTR) {
            break;
        }
    }
    close(statusPipe[0]);
    statusPipe[0] = -1;

    if (statusRead != 0) {
        errorMessage = std::string("启动 yt-dlp 失败：") +
                       std::strerror(execError != 0 ? execError : ENOENT);
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        close(stdoutPipe[0]);
        close(stderrPipe[0]);
        return false;
    }

    impl_->stdoutFd = stdoutPipe[0];
    impl_->stderrFd = stderrPipe[0];
    impl_->pid = pid;
    processId_.store(static_cast<std::uint32_t>(pid));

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
#else
    char buffer[8192];
    while (true) {
        const ssize_t read = ::read(impl_->stdoutFd, buffer, sizeof(buffer));
        if (read > 0) {
            if (callbacks_.onActivity) {
                callbacks_.onActivity();
            }
            ConsumeStdout(std::string(buffer, static_cast<size_t>(read)));
            continue;
        }
        if (read == 0) {
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        break;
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
#else
    ProgressParser lineParser;
    char buffer[4096];
    while (true) {
        const ssize_t read = ::read(impl_->stderrFd, buffer, sizeof(buffer));
        if (read > 0) {
            if (callbacks_.onActivity) {
                callbacks_.onActivity();
            }
            const std::string chunk(buffer, static_cast<size_t>(read));
            AppendStderr(chunk);
            lineParser.Consume(chunk, [&](const std::string& line) {
                if (!line.empty() && callbacks_.onLog) {
                    callbacks_.onLog(line, true);
                }
                if (ContainsPostProcessingMarker(line) && callbacks_.onPostProcessing) {
                    callbacks_.onPostProcessing();
                }
            });
            continue;
        }
        if (read == 0) {
            break;
        }
        if (errno == EINTR) {
            continue;
        }
        break;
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
    int exitCode = 1;
#ifdef _WIN32
    WaitForSingleObject(impl_->processHandle, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(impl_->processHandle, &code);
    exitCode = static_cast<int>(code);
#else
    int status = 0;
    while (true) {
        const pid_t waited = waitpid(impl_->pid, &status, 0);
        if (waited == impl_->pid) {
            break;
        }
        if (waited < 0 && errno != EINTR) {
            break;
        }
    }
    if (WIFEXITED(status)) {
        exitCode = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        exitCode = 128 + WTERMSIG(status);
    }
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
#else
    CloseFd(impl_->stdoutFd);
    CloseFd(impl_->stderrFd);
    impl_->pid = -1;
#endif
    if (callbacks_.onExit) {
        callbacks_.onExit(exitCode, GetRecentStderr());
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
#else
    if (impl_->pid > 0) {
        // 子进程自成进程组，连同 ffmpeg 等孙进程一起终止。
        killpg(impl_->pid, SIGKILL);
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
#else
    CloseFd(impl_->stdoutFd);
    CloseFd(impl_->stderrFd);
    // pid 由等待线程在 waitpid 成功后清零；这里不改，避免把 -1 传给 waitpid/killpg。
#endif
}

} // namespace md
