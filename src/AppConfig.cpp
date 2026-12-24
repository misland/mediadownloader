#include "AppConfig.h"

#include <cstdlib>
#include <fstream>
#include <string_view>
#include <system_error>

namespace md {
namespace {

constexpr std::string_view kDirectoryKey = "last_save_directory=";
constexpr std::string_view kLanguageKey = "language=";
constexpr std::string_view kProxyHostKey = "proxy_host=";
constexpr std::string_view kProxyPortKey = "proxy_port=";
constexpr std::string_view kCookiesKey = "cookies_from_browser=";

std::string TrimValue(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

// 只接受 0..65535 的纯数字；非法值返回 false，由调用方保留原值。
bool ParsePort(const std::string& value, int& port) {
    if (value.empty() || value.size() > 5) {
        return false;
    }
    int result = 0;
    for (const char character : value) {
        if (character < '0' || character > '9') {
            return false;
        }
        result = result * 10 + (character - '0');
    }
    if (result > 65535) {
        return false;
    }
    port = result;
    return true;
}

std::filesystem::path FallbackConfigDirectory() {
#ifdef _WIN32
    if (const char* localAppData = std::getenv("LOCALAPPDATA")) {
        return std::filesystem::u8path(localAppData) / "MediaDownloader";
    }
#else
    if (const char* configHome = std::getenv("XDG_CONFIG_HOME"); configHome != nullptr && *configHome != '\0') {
        return std::filesystem::u8path(configHome) / "MediaDownloader";
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        return std::filesystem::u8path(home) / ".config" / "MediaDownloader";
    }
#endif
    return std::filesystem::temp_directory_path() / "MediaDownloader";
}
std::filesystem::path DefaultSaveDirectory(const std::filesystem::path& fallback) {
#ifdef _WIN32
    if (const char* profile = std::getenv("USERPROFILE")) {
        auto downloads = std::filesystem::u8path(profile) / "Downloads";
        std::error_code ec;
        if (std::filesystem::is_directory(downloads, ec)) {
            return downloads;
        }
    }
#else
    const char* home = std::getenv("HOME");
    if (home != nullptr && *home != '\0') {
        std::error_code ec;
        // 优先用 XDG_DOWNLOAD_DIR（可能是 "$HOME/下载" 这类本地化目录）。
        if (const char* downloadDir = std::getenv("XDG_DOWNLOAD_DIR"); downloadDir != nullptr && *downloadDir != '\0') {
            std::string value(downloadDir);
            const std::string token = "$HOME";
            if (value.rfind(token, 0) == 0) {
                value = std::string(home) + value.substr(token.size());
            }
            const auto candidate = std::filesystem::u8path(value);
            if (std::filesystem::is_directory(candidate, ec)) {
                return candidate;
            }
        }
        const auto downloads = std::filesystem::u8path(home) / "Downloads";
        if (std::filesystem::is_directory(downloads, ec)) {
            return downloads;
        }
        return std::filesystem::u8path(home);
    }
#endif
    return fallback;
}

} // namespace

std::filesystem::path AppConfig::FallbackDirectory() {
    return FallbackConfigDirectory();
}

AppConfig::AppConfig(const std::filesystem::path& applicationDirectory)
    : applicationDirectory_(applicationDirectory),
      configPath_(applicationDirectory / "config.ini"),
      lastSaveDirectory_(DefaultSaveDirectory(applicationDirectory)) {
    auto load = [&](const std::filesystem::path& path) {
        std::ifstream input(path, std::ios::binary);
        if (!input.is_open()) {
            return false;
        }
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (line.compare(0, kDirectoryKey.size(), kDirectoryKey) == 0) {
                const auto value = line.substr(kDirectoryKey.size());
                if (!value.empty()) {
                    lastSaveDirectory_ = std::filesystem::u8path(value);
                }
            } else if (line.compare(0, kLanguageKey.size(), kLanguageKey) == 0) {
                const auto value = line.substr(kLanguageKey.size());
                if (value == "en" || value == "zh_CN") {
                    language_ = value;
                }
            } else if (line.compare(0, kProxyHostKey.size(), kProxyHostKey) == 0) {
                // 允许留空：主机为空表示直连。
                proxyHost_ = TrimValue(line.substr(kProxyHostKey.size()));
            } else if (line.compare(0, kProxyPortKey.size(), kProxyPortKey) == 0) {
                int port = 0;
                if (ParsePort(TrimValue(line.substr(kProxyPortKey.size())), port)) {
                    proxyPort_ = port;
                }
            } else if (line.compare(0, kCookiesKey.size(), kCookiesKey) == 0) {
                const auto value = line.substr(kCookiesKey.size());
                if (!value.empty()) {
                    cookies_ = value;
                }
            }
        }
        configPath_ = path;
        return true;
    };

    if (!load(configPath_)) {
        load(FallbackConfigDirectory() / "config.ini");
    }
}

void AppConfig::SetLastSaveDirectory(const std::filesystem::path& directory) {
    lastSaveDirectory_ = directory;
}

bool AppConfig::Save(std::string* errorMessage) const {
    auto saveTo = [&](const std::filesystem::path& path, std::string& error) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) {
            error = ec.message();
            return false;
        }
        const auto temporary = path;
        auto temporaryWithSuffix = temporary;
        temporaryWithSuffix += ".tmp";
        {
            std::ofstream output(temporaryWithSuffix, std::ios::binary | std::ios::trunc);
            if (!output.is_open()) {
                error = "无法打开配置文件进行写入。";
                return false;
            }
            output << kDirectoryKey << lastSaveDirectory_.u8string() << '\n';
            output << kLanguageKey << language_ << '\n';
            output << kProxyHostKey << proxyHost_ << '\n';
            output << kProxyPortKey << proxyPort_ << '\n';
            output << kCookiesKey << cookies_ << '\n';
            output.flush();
            if (!output.good()) {
                error = "写入配置文件失败。";
                return false;
            }
        }
        std::filesystem::rename(temporaryWithSuffix, path, ec);
        if (ec) {
            std::filesystem::remove(path, ec);
            ec.clear();
            std::filesystem::rename(temporaryWithSuffix, path, ec);
        }
        if (ec) {
            error = ec.message();
            std::filesystem::remove(temporaryWithSuffix);
            return false;
        }
        return true;
    };

    std::string error;
    if (saveTo(configPath_, error)) {
        return true;
    }
    const auto fallback = FallbackConfigDirectory() / "config.ini";
    if (fallback != configPath_ && saveTo(fallback, error)) {
        return true;
    }
    if (errorMessage) {
        *errorMessage = error;
    }
    return false;
}

} // namespace md
