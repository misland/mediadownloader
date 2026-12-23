#include "ProcessCapture.h"

#include "ProcessUtils.h"

#include <thread>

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
    (void)executable;
    (void)arguments;
    (void)workingDirectory;
    (void)timeoutMs;
    result.startError = "当前构建仅实现了 Windows 进程后端。";
    return result;
#endif
}

} // namespace md
