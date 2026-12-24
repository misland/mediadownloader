#include "AppLogger.h"

#include <chrono>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace md {
namespace {

constexpr std::uintmax_t kDetailedLogLimit = 20ULL * 1024ULL * 1024ULL;

std::tm LocalTime(std::time_t value) {
    std::tm result{};
#ifdef _WIN32
    localtime_s(&result, &value);
#else
    localtime_r(&value, &result);
#endif
    return result;
}

std::string DateString(const std::tm& tm) {
    std::ostringstream out;
    out << std::put_time(&tm, "%Y-%m-%d");
    return out.str();
}

const char* LevelName(LogLevel level) {
    switch (level) {
    case LogLevel::Debug: return "DEBUG";
    case LogLevel::Info: return "INFO";
    case LogLevel::Warning: return "WARN";
    case LogLevel::Error: return "ERROR";
    }
    return "INFO";
}

std::filesystem::path FallbackDirectory() {
#ifdef _WIN32
    if (const char* localAppData = std::getenv("LOCALAPPDATA")) {
        return std::filesystem::u8path(localAppData) / "MediaDownloader" / "logs";
    }
#else
    if (const char* stateHome = std::getenv("XDG_STATE_HOME"); stateHome != nullptr && *stateHome != '\0') {
        return std::filesystem::u8path(stateHome) / "MediaDownloader" / "logs";
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        return std::filesystem::u8path(home) / ".local" / "state" / "MediaDownloader" / "logs";
    }
#endif
    return std::filesystem::temp_directory_path() / "MediaDownloader" / "logs";
}

} // namespace

AppLogger::AppLogger(const std::filesystem::path& applicationDirectory)
    : preferredDirectory_(applicationDirectory / "logs"), logDirectory_(preferredDirectory_) {}

AppLogger::~AppLogger() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stream_.is_open()) {
        stream_.flush();
        stream_.close();
    }
}

void AppLogger::Debug(const std::string& message, std::uint64_t taskId) { Write(LogLevel::Debug, message, taskId); }
void AppLogger::Info(const std::string& message, std::uint64_t taskId) { Write(LogLevel::Info, message, taskId); }
void AppLogger::Warning(const std::string& message, std::uint64_t taskId) { Write(LogLevel::Warning, message, taskId); }
void AppLogger::Error(const std::string& message, std::uint64_t taskId) { Write(LogLevel::Error, message, taskId); }

void AppLogger::OpenForDate(const std::string& date) {
    if (stream_.is_open()) {
        stream_.close();
    }
    stream_.clear();
    currentSize_ = 0;

    auto tryOpen = [&](const std::filesystem::path& directory) {
        std::error_code ec;
        std::filesystem::create_directories(directory, ec);
        if (ec) {
            return false;
        }
        stream_.open(directory / (date + ".log"), std::ios::app | std::ios::binary);
        if (!stream_.is_open()) {
            stream_.clear();
            return false;
        }
        logDirectory_ = directory;
        stream_.seekp(0, std::ios::end);
        const auto position = stream_.tellp();
        currentSize_ = position > 0 ? static_cast<std::uintmax_t>(position) : 0;
        return true;
    };

    if (!tryOpen(preferredDirectory_)) {
        fallbackUsed_ = true;
        tryOpen(FallbackDirectory());
    }
    currentDate_ = date;
}

void AppLogger::Write(LogLevel level, const std::string& message, std::uint64_t taskId) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    const auto tm = LocalTime(time);
    const auto date = DateString(tm);
    if (date != currentDate_ || !stream_.is_open()) {
        OpenForDate(date);
    }
    if (!stream_.is_open()) {
        return;
    }
    if (currentSize_ >= kDetailedLogLimit && level != LogLevel::Error && level != LogLevel::Warning) {
        return;
    }

    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
                                  now.time_since_epoch())
                                  .count() %
                              1000;
    std::ostringstream line;
    line << '[' << date << ' ' << std::put_time(&tm, "%H:%M:%S") << '.' << std::setw(3)
         << std::setfill('0') << milliseconds << "] [" << LevelName(level) << "] ";
    if (taskId != 0) {
        line << "[Task#" << taskId << "] ";
    }
    line << SanitizeUrls(message) << '\n';
    const auto output = line.str();
    stream_.write(output.data(), static_cast<std::streamsize>(output.size()));
    stream_.flush();
    currentSize_ += output.size();
}

std::string AppLogger::SanitizeUrls(const std::string& message) {
    std::string output;
    output.reserve(message.size());
    size_t copiedUntil = 0;
    size_t searchFrom = 0;
    while (searchFrom < message.size()) {
        const auto http = message.find("http://", searchFrom);
        const auto https = message.find("https://", searchFrom);
        auto start = std::min(http == std::string::npos ? message.size() : http,
                              https == std::string::npos ? message.size() : https);
        if (start == message.size()) {
            break;
        }
        output.append(message, copiedUntil, start - copiedUntil);
        size_t end = start;
        while (end < message.size()) {
            const unsigned char c = static_cast<unsigned char>(message[end]);
            if (std::isspace(c) || c == '"' || c == '\'' || c == '<' || c == '>') {
                break;
            }
            ++end;
        }
        const auto query = message.find_first_of("?#", start);
        const auto urlEnd = query != std::string::npos && query < end ? query : end;
        output.append(message, start, urlEnd - start);
        copiedUntil = end;
        searchFrom = end;
    }
    output.append(message, copiedUntil, std::string::npos);
    return output;
}

} // namespace md
