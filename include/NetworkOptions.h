#pragma once

#include <string>
#include <vector>

namespace md {

// Proxy and cookie settings shared by metadata probes and downloads.
struct NetworkOptions {
    std::string proxy;           // e.g. "http://127.0.0.1:10808"; empty means direct connection
    std::string cookiesBrowser;  // "", "chrome", "edge", ...
    std::string cookiesFile;     // Netscape cookies.txt path

    bool UsesCookies() const { return !cookiesBrowser.empty() || !cookiesFile.empty(); }

    // Localized-friendly parts; the UI combines them with translated labels.
    std::string DescribeProxy() const;
    std::string DescribeCookies() const;
};

// Reads the Windows system proxy (HKCU Internet Settings). Returns an empty string
// when no proxy is enabled, when only a PAC script is configured, or on failure.
// 保留备用：应用当前只使用 config.ini 里的 proxy_host / proxy_port，不再读取系统代理。
std::string DetectSystemProxy();

// Accepts "host:port", "http://host:port" and "https=host:port;http=host:port".
std::string NormalizeProxyUrl(const std::string& value);

// 由代理主机与端口拼出 yt-dlp 可用的代理 URL。host 为空或 port 不在 1..65535 时返回空串（直连）。
// host 写成 "http://host" 或 "host:port" 也能被容忍。
std::string BuildProxyUrl(const std::string& host, int port);

// Builds the yt-dlp arguments for the given options.
std::vector<std::string> BuildNetworkArguments(const NetworkOptions& options);

// proxyHost / proxyPort：代理主机与端口；主机为空或端口无效表示直连。
// cookiesSetting: "auto" | "none" | browser name | "file:<path>".
// "auto" yields two attempts: without cookies first, then Chrome cookies.
std::vector<NetworkOptions> BuildNetworkAttempts(
    const std::string& proxyHost,
    int proxyPort,
    const std::string& cookiesSetting);

} // namespace md
