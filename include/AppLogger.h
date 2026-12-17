#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace md {

enum class LogLevel { Debug, Info, Warning, Error };

class AppLogger {
public:
    explicit AppLogger(const std::filesystem::path& applicationDirectory);
    ~AppLogger();

    void Debug(const std::string& message, std::uint64_t taskId = 0);
    void Info(const std::string& message, std::uint64_t taskId = 0);
    void Warning(const std::string& message, std::uint64_t taskId = 0);
    void Error(const std::string& message, std::uint64_t taskId = 0);
    void Write(LogLevel level, const std::string& message, std::uint64_t taskId = 0);

    const std::filesystem::path& GetLogDirectory() const { return logDirectory_; }
    static std::string SanitizeUrls(const std::string& message);

private:
    void OpenForDate(const std::string& date);

    std::filesystem::path preferredDirectory_;
    std::filesystem::path logDirectory_;
    std::ofstream stream_;
    std::mutex mutex_;
    std::string currentDate_;
    std::uintmax_t currentSize_{0};
    bool fallbackUsed_{false};
};

} // namespace md
