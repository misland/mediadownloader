#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace md {

struct CaptureResult {
    bool started{false};
    bool timedOut{false};
    int exitCode{-1};
    std::string standardOutput;
    std::string standardError;
    std::string startError;
};

// Runs a child process to completion and captures its output. Used for metadata
// probes, so it never streams: the caller waits for the whole result.
CaptureResult RunProcessCapture(
    const std::filesystem::path& executable,
    const std::vector<std::string>& arguments,
    const std::filesystem::path& workingDirectory,
    int timeoutMs);

} // namespace md
