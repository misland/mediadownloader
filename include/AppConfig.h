#pragma once

#include <filesystem>
#include <string>
#include <utility>

namespace md {

class AppConfig {
public:
    explicit AppConfig(const std::filesystem::path& applicationDirectory);

    std::filesystem::path GetLastSaveDirectory() const { return lastSaveDirectory_; }
    void SetLastSaveDirectory(const std::filesystem::path& directory);
    const std::string& GetLanguage() const { return language_; }
    void SetLanguage(std::string language) { language_ = std::move(language); }

    // 代理主机与端口，默认 127.0.0.1:10808。主机留空或端口为 0 表示直连。
    const std::string& GetProxyHost() const { return proxyHost_; }
    int GetProxyPort() const { return proxyPort_; }
    void SetProxyHost(std::string host) { proxyHost_ = std::move(host); }
    void SetProxyPort(int port) { proxyPort_ = port; }

    // "auto" (default), "none", a browser name such as "chrome", or "file:<path>".
    const std::string& GetCookies() const { return cookies_; }
    void SetCookies(std::string cookies) { cookies_ = std::move(cookies); }

    bool Save(std::string* errorMessage = nullptr) const;
    const std::filesystem::path& GetConfigPath() const { return configPath_; }

    // %LOCALAPPDATA%\MediaDownloader when the application directory is not writable.
    static std::filesystem::path FallbackDirectory();

private:
    std::filesystem::path applicationDirectory_;
    std::filesystem::path configPath_;
    std::filesystem::path lastSaveDirectory_;
    std::string language_{"zh_CN"};
    std::string proxyHost_{"127.0.0.1"};
    int proxyPort_{10808};
    std::string cookies_{"auto"};
};

} // namespace md
