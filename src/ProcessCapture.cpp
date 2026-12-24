#include "ProcessCapture.h"

#include "ProcessUtils.h"

#include <thread>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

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

void ReadPipe(HANDLE pipe, std::string& target) {
    char buffer[16384];
    while (true) {
        DWORD read = 0;
        const BOOL ok = ReadFile(pipe, buffer, static_cast<DWORD>(sizeof(buffer)), &read, nullptr);
        if (!ok || read == 0) {
            break;
        }
        target.append(buffer, read);
    }
}

#else

void CloseFd(int& fd) {
    if (fd >= 0) {
        close(fd);
        fd = -1;
    }
}

void ReadFd(int fd, std::string& target) {
    char buffer[16384];
    while (true) {
        const ssize_t read = ::read(fd, buffer, sizeof(buffer));
        if (read > 0) {
            target.append(buffer, static_cast<size_t>(read));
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
}

std::string ErrnoText(int code, const std::string& operation) {
    return operation + "失败（errno " + std::to_string(code) + "）：" + std::strerror(code);
}

#endif

} // namespace

CaptureResult RunProcessCapture(
    const std::filesystem::path& executable,
    const std::vector<std::string>& arguments,
    const std::filesystem::path& workingDirectory,
    int timeoutMs) {
    CaptureResult result;
#ifdef _WIN32
    SECURITY_ATTRIBUTES security{};
    security.nLength = sizeof(security);
    security.bInheritHandle = TRUE;

    HANDLE stdoutRead = nullptr;
    HANDLE stdoutWrite = nullptr;
    HANDLE stderrRead = nullptr;
    HANDLE stderrWrite = nullptr;
    if (!CreatePipe(&stdoutRead, &stdoutWrite, &security, 0) ||
        !SetHandleInformation(stdoutRead, HANDLE_FLAG_INHERIT, 0)) {
        result.startError = WindowsErrorText(GetLastError(), "创建 stdout 管道");
        CloseHandleChecked(stdoutRead);
        CloseHandleChecked(stdoutWrite);
        return result;
    }
    if (!CreatePipe(&stderrRead, &stderrWrite, &security, 0) ||
        !SetHandleInformation(stderrRead, HANDLE_FLAG_INHERIT, 0)) {
        result.startError = WindowsErrorText(GetLastError(), "创建 stderr 管道");
        CloseHandleChecked(stdoutRead);
        CloseHandleChecked(stdoutWrite);
        CloseHandleChecked(stderrRead);
        CloseHandleChecked(stderrWrite);
        return result;
    }

    HANDLE jobHandle = CreateJobObjectW(nullptr, nullptr);
    if (jobHandle) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jobInfo{};
        jobInfo.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(jobHandle, JobObjectExtendedLimitInformation, &jobInfo, sizeof(jobInfo));
    }

    // 注意：CreateProcessW 指定了 lpApplicationName 时，命令行的第一个词会成为子进程的 argv[0]。
    // 因此调用方需要把可执行文件路径放在 arguments 的第一位（YtDlpRunner / MediaProbe / 视频裁剪都这样做），
    // 否则首个参数会被当成程序名吞掉。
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

    auto environmentBlock = CreateUtf8EnvironmentBlock();
    const BOOL created = CreateProcessW(
        executable.native().c_str(), mutableCommand.data(), nullptr, nullptr, TRUE,
        CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT, environmentBlock.data(),
        workingDirectory.empty() ? nullptr : workingDirectory.native().c_str(), &startup, &process);
    CloseHandleChecked(stdoutWrite);
    CloseHandleChecked(stderrWrite);
    if (!created) {
        result.startError = WindowsErrorText(GetLastError(), "启动子进程");
        CloseHandleChecked(stdoutRead);
        CloseHandleChecked(stderrRead);
        CloseHandleChecked(jobHandle);
        return result;
    }

    result.started = true;
    if (jobHandle) {
        AssignProcessToJobObject(jobHandle, process.hProcess);
    }

    std::thread stdoutThread([&] { ReadPipe(stdoutRead, result.standardOutput); });
    std::thread stderrThread([&] { ReadPipe(stderrRead, result.standardError); });

    const DWORD waitTimeout = timeoutMs > 0 ? static_cast<DWORD>(timeoutMs) : INFINITE;
    if (WaitForSingleObject(process.hProcess, waitTimeout) == WAIT_TIMEOUT) {
        result.timedOut = true;
        if (jobHandle) {
            TerminateJobObject(jobHandle, 1);
        } else {
            TerminateProcess(process.hProcess, 1);
        }
        WaitForSingleObject(process.hProcess, 5000);
    }

    stdoutThread.join();
    stderrThread.join();

    DWORD exitCode = 1;
    GetExitCodeProcess(process.hProcess, &exitCode);
    result.exitCode = static_cast<int>(exitCode);

    CloseHandleChecked(stdoutRead);
    CloseHandleChecked(stderrRead);
    CloseHandleChecked(process.hThread);
    CloseHandleChecked(process.hProcess);
    CloseHandleChecked(jobHandle);
    return result;
#else
    // POSIX：fork + execve。约定与 Windows 分支一致——arguments[0] 必须是可执行文件路径
    // （子进程的 argv[0]），其余元素才是真正的命令行参数。
    int stdoutPipe[2] = {-1, -1};
    int stderrPipe[2] = {-1, -1};
    int statusPipe[2] = {-1, -1};
    if (pipe(stdoutPipe) != 0) {
        result.startError = ErrnoText(errno, "创建 stdout 管道");
        return result;
    }
    if (pipe(stderrPipe) != 0) {
        result.startError = ErrnoText(errno, "创建 stderr 管道");
        close(stdoutPipe[0]);
        close(stdoutPipe[1]);
        return result;
    }
    if (pipe(statusPipe) != 0) {
        result.startError = ErrnoText(errno, "创建状态管道");
        close(stdoutPipe[0]);
        close(stdoutPipe[1]);
        close(stderrPipe[0]);
        close(stderrPipe[1]);
        return result;
    }
    // 状态管道写端带 CLOEXEC：execve 成功后自动关闭，父进程读到 EOF 即表示启动成功。
    fcntl(statusPipe[1], F_SETFD, FD_CLOEXEC);

    std::vector<std::string> argvStorage;
    if (arguments.empty()) {
        argvStorage.push_back(executable.u8string());
    } else {
        argvStorage = arguments;
    }
    std::vector<char*> argv;
    argv.reserve(argvStorage.size() + 1);
    for (auto& value : argvStorage) {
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

    const std::string executablePath = executable.u8string();
    const std::string workingDirectoryPath = workingDirectory.u8string();

    const pid_t pid = fork();
    if (pid < 0) {
        result.startError = ErrnoText(errno, "启动子进程");
        close(stdoutPipe[0]);
        close(stdoutPipe[1]);
        close(stderrPipe[0]);
        close(stderrPipe[1]);
        close(statusPipe[0]);
        close(statusPipe[1]);
        return result;
    }
    if (pid == 0) {
        // 子进程：放进独立进程组，超时后可以连同孙进程一起终止。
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
    CloseFd(statusPipe[0]);

    if (statusRead != 0) {
        // 读到了 errno：execve 失败。仍要回收子进程，避免留下僵尸进程。
        result.startError = ErrnoText(execError != 0 ? execError : ENOENT, "启动子进程");
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        CloseFd(stdoutPipe[0]);
        CloseFd(stderrPipe[0]);
        return result;
    }

    result.started = true;
    std::thread stdoutThread([&] { ReadFd(stdoutPipe[0], result.standardOutput); });
    std::thread stderrThread([&] { ReadFd(stderrPipe[0], result.standardError); });

    int status = 0;
    const auto deadline = timeoutMs > 0
        ? std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs)
        : std::chrono::steady_clock::time_point::max();
    while (true) {
        const pid_t waited = waitpid(pid, &status, WNOHANG);
        if (waited == pid) {
            break;
        }
        if (waited < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            result.timedOut = true;
            killpg(pid, SIGKILL);
            while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
            }
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    stdoutThread.join();
    stderrThread.join();

    if (WIFEXITED(status)) {
        result.exitCode = WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        result.exitCode = 128 + WTERMSIG(status);
    } else {
        result.exitCode = 1;
    }

    CloseFd(stdoutPipe[0]);
    CloseFd(stderrPipe[0]);
    return result;
#endif
}

} // namespace md
