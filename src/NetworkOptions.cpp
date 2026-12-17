#include "NetworkOptions.h"

#include <cctype>
#include <cstdlib>
#include <string_view>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace md {
namespace {

std::string Trim(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

#ifdef _WIN32

std::wstring ReadRegistryString(HKEY key, const wchar_t* name) {
    DWORD type = 0;
    DWORD size = 0;
    if (RegQueryValueExW(key, name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS ||
        (type != REG_SZ && type != REG_EXPAND_SZ) || size == 0) {
        return {};
    }
    std::wstring buffer(size / sizeof(wchar_t) + 1, L'\0');
    DWORD actual = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
    if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(buffer.data()), &actual) !=
        ERROR_SUCCESS) {
        return {};
    }
    buffer.resize(actual / sizeof(wchar_t));
    while (!buffer.empty() && buffer.back() == L'\0') {
        buffer.pop_back();
    }
    return buffer;
}

std::string WideToUtf8(const std::wstring& value) {
    if (value.empty()) {
        return {};
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (length <= 0) {
        return {};
    }
    std::string result(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), length,
                        nullptr, nullptr);
    return result;
}

#endif

} // namespace

std::string NetworkOptions::DescribeProxy() const {
    return proxy.empty() ? std::string("直连") : proxy;
}

std::string NetworkOptions::DescribeCookies() const {
    if (!cookiesFile.empty()) {
        return "Cookie 文件";
    }
    if (!cookiesBrowser.empty()) {
        std::string name = cookiesBrowser;
        if (!name.empty()) {
            name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
        }
        return name + " Cookie";
    }
    return "不使用 Cookie";
}

std::string NormalizeProxyUrl(const std::string& rawValue) {
    std::string value = Trim(rawValue);
    if (value.empty()) {
        return {};
    }
    if (value.find('=') != std::string::npos) {
        std::string https;
        std::string http;
        std::string fallback;
        size_t start = 0;
        while (start <= value.size()) {
            const auto end = value.find(';', start);
            const std::string entry = Trim(value.substr(start, end == std::string::npos ? std::string::npos
                                                                                       : end - start));
            if (!entry.empty()) {
                const auto separator = entry.find('=');
                if (separator != std::string::npos) {
                    std::string scheme = Trim(entry.substr(0, separator));
                    for (auto& c : scheme) {
                        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                    }
                    const std::string target = Trim(entry.substr(separator + 1));
                    if (scheme == "https" && https.empty()) {
                        https = target;
                    } else if (scheme == "http" && http.empty()) {
                        http = target;
                    } else if (fallback.empty()) {
                        fallback = target;
                    }
                } else if (fallback.empty()) {
                    fallback = entry;
                }
            }
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
        value = !https.empty() ? https : (!http.empty() ? http : fallback);
        if (value.empty()) {
            return {};
        }
    }
    if (value.find("://") == std::string::npos) {
        value = "http://" + value;
    }
    return value;
}

std::string DetectSystemProxy() {
#ifdef _WIN32
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings", 0, KEY_READ,
                      &key) == ERROR_SUCCESS) {
        DWORD enabled = 0;
        DWORD size = sizeof(enabled);
        DWORD type = 0;
        const bool proxyEnabled =
            RegQueryValueExW(key, L"ProxyEnable", nullptr, &type, reinterpret_cast<LPBYTE>(&enabled),
                             &size) == ERROR_SUCCESS &&
            type == REG_DWORD && enabled != 0;
        std::string server;
        if (proxyEnabled) {
            server = WideToUtf8(ReadRegistryString(key, L"ProxyServer"));
        }
        RegCloseKey(key);
        const std::string normalized = NormalizeProxyUrl(server);
        if (!normalized.empty()) {
            return normalized;
        }
    }
#endif
    for (const char* name : {"HTTPS_PROXY", "https_proxy", "HTTP_PROXY", "http_proxy"}) {
        if (const char* value = std::getenv(name)) {
            const std::string normalized = NormalizeProxyUrl(value);
            if (!normalized.empty()) {
                return normalized;
            }
        }
    }
    return {};
}

std::string BuildProxyUrl(const std::string& host, int port) {
    if (port < 1 || port > 65535) {
        return {};
    }
    std::string value = Trim(host);
    if (value.empty()) {
        return {};
    }
    // 容忍写成 "http://host" 或 "host:port" 的情况，统一成 host:port。
    const auto scheme = value.find("://");
    if (scheme != std::string::npos) {
        value = value.substr(scheme + 3);
    }
    while (!value.empty() && value.back() == '/') {
        value.pop_back();
    }
    if (value.empty()) {
        return {};
    }
    if (value.find(':') == std::string::npos) {
        value += ":" + std::to_string(port);
    }
    return NormalizeProxyUrl(value);
}

std::vector<std::string> BuildNetworkArguments(const NetworkOptions& options) {
    std::vector<std::string> arguments;
    if (!options.proxy.empty()) {
        arguments.push_back("--proxy");
        arguments.push_back(options.proxy);
    }
    if (!options.cookiesFile.empty()) {
        arguments.push_back("--cookies");
        arguments.push_back(options.cookiesFile);
    } else if (!options.cookiesBrowser.empty()) {
        arguments.push_back("--cookies-from-browser");
        arguments.push_back(options.cookiesBrowser);
    }
    return arguments;
}

std::vector<NetworkOptions> BuildNetworkAttempts(
    const std::string& proxyHost,
    int proxyPort,
    const std::string& cookiesSetting) {
    NetworkOptions base;
    base.proxy = BuildProxyUrl(proxyHost, proxyPort);

    std::vector<NetworkOptions> attempts;
    const std::string cookies = Trim(cookiesSetting);
    if (cookies.empty() || cookies == "auto") {
        attempts.push_back(base);
        NetworkOptions withChrome = base;
        withChrome.cookiesBrowser = "chrome";
        attempts.push_back(withChrome);
    } else if (cookies == "none") {
        attempts.push_back(base);
    } else if (cookies.rfind("file:", 0) == 0) {
        NetworkOptions withFile = base;
        withFile.cookiesFile = Trim(cookies.substr(5));
        attempts.push_back(withFile);
    } else {
        NetworkOptions withBrowser = base;
        withBrowser.cookiesBrowser = cookies;
        attempts.push_back(withBrowser);
    }
    return attempts;
}

} // namespace md
