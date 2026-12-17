#include "AppConfig.h"
#include "DownloadTask.h"
#include "JsonValue.h"
#include "NetworkOptions.h"
#include "ProbeCache.h"
#include "Test.h"
#include "VideoProbe.h"

#include <filesystem>
#include <fstream>
#include <string>

using namespace md;

namespace {

const char* kSampleMetadata = R"JSON({
  "title": "Nature's Winter Warriors | BBC Earth",
  "uploader": "BBC Earth",
  "upload_date": "20261208",
  "duration": 4419.0,
  "view_count": 34008,
  "formats": [
    {"format_id": "399", "ext": "mp4", "width": 1920, "height": 1080, "fps": 25, "vcodec": "av01.0.08M.08",
     "acodec": "none", "tbr": 2500.5, "filesize": 104857600, "protocol": "https"},
    {"format_id": "137", "ext": "mp4", "width": 1920, "height": 1080, "fps": 25, "vcodec": "avc1.640028",
     "acodec": "none", "tbr": 2400.0, "filesize": 96468992, "protocol": "https"},
    {"format_id": "248", "ext": "webm", "width": 1920, "height": 1080, "fps": 25, "vcodec": "vp9",
     "acodec": "none", "tbr": 2300.0, "filesize_approx": 90000000, "protocol": "https"},
    {"format_id": "96", "ext": "mp4", "width": 1920, "height": 1080, "fps": 25, "vcodec": "avc1.640028",
     "acodec": "mp4a.40.2", "tbr": 2600.0, "filesize": 110000000, "protocol": "https",
     "language": "en", "language_preference": 10},
    {"format_id": "394", "ext": "mp4", "width": 256, "height": 144, "fps": 25, "vcodec": "av01.0.00M.08",
     "acodec": "none", "tbr": 100.0, "filesize": 29360128, "protocol": "https"},
    {"format_id": "251", "ext": "webm", "width": 0, "height": 0, "vcodec": "none", "acodec": "opus",
     "tbr": 160.0, "filesize": 88000000, "protocol": "https"},
    {"format_id": "sb0", "ext": "mhtml", "width": 160, "height": 90, "vcodec": "images",
     "acodec": "none", "protocol": "https"}
  ],
  "subtitles": {
    "en": [{"ext": "vtt", "name": "English", "url": "https://example.invalid/en.vtt"}]
  },
  "automatic_captions": {
    "en": [{"ext": "vtt", "name": "English", "url": "https://example.invalid/auto-en.vtt"}],
    "zh-Hans": [{"ext": "vtt", "name": "Chinese (Simplified)", "url": "https://example.invalid/zh.vtt"}],
    "de": [{"ext": "vtt", "name": "German", "url": "https://example.invalid/de.vtt"}]
  }
})JSON";

} // namespace

void RunProbeTests();

void RunProbeTests() {
    // --- JSON model ---
    JsonValue value;
    std::string error;
    CHECK(JsonValue::Parse(R"({"a": [1, 2.5, "x", true, null], "b": {"c": -3}})", value, error));
    CHECK(value.IsObject());
    CHECK(value.Find("a") != nullptr && value.Find("a")->IsArray());
    CHECK(value.Find("a")->Items().size() == 5);
    CHECK(value.Find("a")->Items()[1].AsNumber(0.0) == 2.5);
    CHECK(value.Find("a")->Items()[2].AsString() == "x");
    CHECK(value.Find("a")->Items()[3].AsBool(false));
    CHECK(value.Find("a")->Items()[4].IsNull());
    CHECK(value.GetNumber("missing", 7.0) == 7.0);
    CHECK(value.Find("b")->GetNumber("c", 0.0) == -3.0);

    JsonValue unicode;
    // Escaped in source so MSVC does not treat the sequences as universal character names.
    CHECK(JsonValue::Parse("{\"t\": \"\\u4e2d\\u6587 \\ud83c\\udfa5\"}", unicode, error));
    CHECK(unicode.GetString("t") == "\xE4\xB8\xAD\xE6\x96\x87 \xF0\x9F\x8E\xA5");

    JsonValue broken;
    CHECK(!JsonValue::Parse("{\"a\": 1,}", broken, error));
    CHECK(!error.empty());
    CHECK(!JsonValue::Parse("{\"a\": 1} trailing", broken, error));

    // --- Probe metadata parsing ---
    ProbeResult result;
    CHECK(VideoProbe::ParseMetadata(kSampleMetadata, result, error));
    CHECK(result.title == "Nature's Winter Warriors | BBC Earth");
    CHECK(result.uploader == "BBC Earth");
    CHECK(result.uploadDate == "20261208");
    CHECK(result.duration == 4419.0);
    CHECK(result.viewCount == 34008);

    // Audio-only and storyboard formats are dropped; 1080p keeps one row per codec
    // plus the muxed variant, 144p keeps one row.
    CHECK(result.formats.size() == 5);
    CHECK(result.formats.front().height == 1080);
    CHECK(result.formats.front().CodecLabel() == "H.264");
    CHECK(!result.formats.front().hasAudio);
    CHECK(result.formats.front().FormatSelector() == "137+bestaudio");
    CHECK(result.formats[0].ResolutionLabel() == "1080p");

    bool sawMuxed = false;
    bool sawAv1 = false;
    for (const auto& format : result.formats) {
        if (format.formatId == "96") {
            sawMuxed = true;
            CHECK(format.hasAudio);
            CHECK(format.FormatSelector() == "96");
        }
        if (format.formatId == "399") {
            sawAv1 = true;
            CHECK(format.CodecLabel() == "AV1");
        }
        CHECK(format.formatId != "251");
        CHECK(format.formatId != "sb0");
    }
    CHECK(sawMuxed);
    CHECK(sawAv1);

    // Default picks the highest resolution with the most compatible codec.
    const int defaultIndex = VideoProbe::SelectDefaultFormatIndex(result.formats, false);
    CHECK(defaultIndex >= 0);
    CHECK(result.formats[static_cast<size_t>(defaultIndex)].height == 1080);
    CHECK(result.formats[static_cast<size_t>(defaultIndex)].CodecLabel() == "H.264");
    CHECK(!result.formats[static_cast<size_t>(defaultIndex)].hasAudio);

    const int muxedIndex = VideoProbe::SelectDefaultFormatIndex(result.formats, true);
    CHECK(muxedIndex >= 0);
    CHECK(result.formats[static_cast<size_t>(muxedIndex)].hasAudio);

    // Human-made subtitles win over automatic ones with the same code.
    CHECK(result.subtitles.size() == 3);
    CHECK(result.subtitles.front().code == "en");
    CHECK(!result.subtitles.front().automatic);
    const auto defaults = VideoProbe::SelectDefaultSubtitleCodes(result.subtitles);
    CHECK(defaults.size() == 1 && defaults.front() == "en");

    ProbeResult empty;
    CHECK(!VideoProbe::ParseMetadata(R"({"title": "x", "formats": []})", empty, error));
    CHECK(!error.empty());

    // --- Probe arguments ---
    NetworkOptions network;
    network.proxy = "http://127.0.0.1:10808";
    network.cookiesBrowser = "chrome";
    const auto arguments = VideoProbe::BuildArguments("https://example.com/watch?v=1", network);
    bool sawProxy = false;
    bool sawCookies = false;
    bool sawUrl = false;
    for (size_t index = 0; index < arguments.size(); ++index) {
        if (arguments[index] == "--proxy" && index + 1 < arguments.size() &&
            arguments[index + 1] == "http://127.0.0.1:10808") {
            sawProxy = true;
        }
        if (arguments[index] == "--cookies-from-browser" && index + 1 < arguments.size() &&
            arguments[index + 1] == "chrome") {
            sawCookies = true;
        }
        if (arguments[index] == "--dump-single-json") {
            sawUrl = true;
        }
    }
    CHECK(sawProxy);
    CHECK(sawCookies);
    CHECK(sawUrl);
    CHECK(arguments.back() == "https://example.com/watch?v=1");

    // --- Proxy normalization and attempt plan ---
    CHECK(NormalizeProxyUrl("127.0.0.1:10808") == "http://127.0.0.1:10808");
    CHECK(NormalizeProxyUrl("  http://127.0.0.1:10808  ") == "http://127.0.0.1:10808");
    CHECK(NormalizeProxyUrl("http=127.0.0.1:10808;https=127.0.0.1:10809") == "http://127.0.0.1:10809");
    CHECK(NormalizeProxyUrl("https=127.0.0.1:10809;http=127.0.0.1:10808") == "http://127.0.0.1:10809");
    CHECK(NormalizeProxyUrl("   ").empty());

    // 主机 + 端口拼装成代理 URL。
    CHECK(BuildProxyUrl("127.0.0.1", 10808) == "http://127.0.0.1:10808");
    CHECK(BuildProxyUrl("  127.0.0.1  ", 10808) == "http://127.0.0.1:10808");
    CHECK(BuildProxyUrl("http://127.0.0.1", 10808) == "http://127.0.0.1:10808");
    CHECK(BuildProxyUrl("127.0.0.1:10809", 10808) == "http://127.0.0.1:10809");
    CHECK(BuildProxyUrl("proxy.example.com", 7890) == "http://proxy.example.com:7890");
    CHECK(BuildProxyUrl("", 10808).empty());
    CHECK(BuildProxyUrl("   ", 10808).empty());
    CHECK(BuildProxyUrl("127.0.0.1", 0).empty());
    CHECK(BuildProxyUrl("127.0.0.1", -1).empty());
    CHECK(BuildProxyUrl("127.0.0.1", 65536).empty());

    const auto autoAttempts = BuildNetworkAttempts("", 0, "auto");
    CHECK(autoAttempts.size() == 2);
    CHECK(autoAttempts[0].proxy.empty());
    CHECK(!autoAttempts[0].UsesCookies());
    CHECK(autoAttempts[1].cookiesBrowser == "chrome");

    const auto explicitAttempts = BuildNetworkAttempts("127.0.0.1", 10808, "edge");
    CHECK(explicitAttempts.size() == 1);
    CHECK(explicitAttempts[0].proxy == "http://127.0.0.1:10808");
    CHECK(explicitAttempts[0].cookiesBrowser == "edge");

    const auto noneAttempts = BuildNetworkAttempts("", 0, "none");
    CHECK(noneAttempts.size() == 1);
    CHECK(!noneAttempts[0].UsesCookies());

    const auto fileAttempts = BuildNetworkAttempts("127.0.0.1", 10808, "file:C:\\cookies.txt");
    CHECK(fileAttempts.size() == 1);
    CHECK(fileAttempts[0].proxy == "http://127.0.0.1:10808");
    CHECK(fileAttempts[0].cookiesFile == "C:\\cookies.txt");

    // --- 代理配置读取（proxy_host / proxy_port） ---
    {
        const auto directory = std::filesystem::temp_directory_path() / "md-config-test";
        std::error_code configError;
        std::filesystem::create_directories(directory, configError);
        const auto configPath = directory / "config.ini";

        // 配置文件存在但没有代理键时使用缺省值（此时不会回退读取其他位置的配置）。
        {
            std::ofstream output(configPath, std::ios::binary | std::ios::trunc);
            output << "language=en\n";
        }
        {
            AppConfig config(directory);
            CHECK(config.GetProxyHost() == "127.0.0.1");
            CHECK(config.GetProxyPort() == 10808);
            CHECK(config.GetLanguage() == "en");
        }

        {
            std::ofstream output(configPath, std::ios::binary | std::ios::trunc);
            output << "proxy_host= 10.0.0.2 \r\n";
            output << "proxy_port=7890\r\n";
        }
        {
            AppConfig config(directory);
            CHECK(config.GetProxyHost() == "10.0.0.2");
            CHECK(config.GetProxyPort() == 7890);
        }

        // 主机留空表示直连；非法端口被忽略并保留缺省值；旧的 proxy= 键不再读取。
        {
            std::ofstream output(configPath, std::ios::binary | std::ios::trunc);
            output << "proxy=system\n";
            output << "proxy_host=\n";
            output << "proxy_port=abc\n";
        }
        {
            AppConfig config(directory);
            CHECK(config.GetProxyHost().empty());
            CHECK(config.GetProxyPort() == 10808);
        }

        // 保存后重新读取应保持一致。
        {
            AppConfig config(directory);
            config.SetProxyHost("192.168.1.10");
            config.SetProxyPort(10809);
            CHECK(config.Save());
        }
        {
            AppConfig reloaded(directory);
            CHECK(reloaded.GetProxyHost() == "192.168.1.10");
            CHECK(reloaded.GetProxyPort() == 10809);
        }

        std::filesystem::remove(configPath, configError);
        std::filesystem::remove(directory, configError);
    }

    const auto networkArguments = BuildNetworkArguments(explicitAttempts[0]);
    CHECK(networkArguments.size() == 4);
    CHECK(networkArguments[0] == "--proxy");
    CHECK(networkArguments[2] == "--cookies-from-browser");

    // --- Probe cache round-trip ---
    ProbeResult cached;
    CHECK(VideoProbe::ParseMetadata(kSampleMetadata, cached, error));
    cached.ok = true;
    cached.usedNetwork.proxy = "http://127.0.0.1:10808";
    cached.usedNetwork.cookiesBrowser = "chrome";

    const auto cachePath = std::filesystem::temp_directory_path() / "md-probe-cache-test.json";
    std::error_code ec;
    std::filesystem::remove(cachePath, ec);
    {
        ProbeCache cache(cachePath);
        CHECK(cache.Size() == 0);
        CHECK(cache.Find("https://example.com/a") == nullptr);
        cache.Put("https://example.com/a", cached, 1700000000000);
        cache.Put("https://example.com/b", cached, 1700000001000);
        CHECK(cache.Size() == 2);
        CHECK(cache.GetCachedAtMs("https://example.com/a") == 1700000000000);
        CHECK(cache.Save());
    }
    {
        ProbeCache reloaded(cachePath);
        CHECK(reloaded.Load());
        CHECK(reloaded.Size() == 2);
        const ProbeResult* entry = reloaded.Find("https://example.com/a");
        CHECK(entry != nullptr);
        CHECK(entry->ok);
        CHECK(entry->title == cached.title);
        CHECK(entry->uploader == cached.uploader);
        CHECK(entry->duration == cached.duration);
        CHECK(entry->viewCount == cached.viewCount);
        CHECK(entry->usedNetwork.proxy == "http://127.0.0.1:10808");
        CHECK(entry->usedNetwork.cookiesBrowser == "chrome");
        CHECK(entry->formats.size() == cached.formats.size());
        CHECK(entry->formats.front().formatId == cached.formats.front().formatId);
        CHECK(entry->formats.front().CodecLabel() == cached.formats.front().CodecLabel());
        CHECK(entry->formats.front().hasAudio == cached.formats.front().hasAudio);
        CHECK(entry->formats.front().filesize == cached.formats.front().filesize);
        CHECK(entry->subtitles.size() == cached.subtitles.size());
        CHECK(entry->subtitles.front().code == "en");
        CHECK(!entry->subtitles.front().automatic);

        reloaded.Remove("https://example.com/a");
        CHECK(reloaded.Find("https://example.com/a") == nullptr);
        CHECK(reloaded.Size() == 1);
    }
    std::filesystem::remove(cachePath, ec);

    // Eviction keeps the newest entries.
    {
        ProbeCache cache(cachePath);
        for (int index = 0; index < static_cast<int>(ProbeCache::kMaximumEntries) + 5; ++index) {
            cache.Put("https://example.com/" + std::to_string(index), cached, 1700000000000 + index);
        }
        CHECK(cache.Size() == ProbeCache::kMaximumEntries);
        CHECK(cache.Find("https://example.com/0") == nullptr);
        CHECK(cache.Find("https://example.com/24") != nullptr);
    }
    std::filesystem::remove(cachePath, ec);

    // --- File name suggestion ---
    CHECK(SanitizeFileName("Nature's Winter Warriors | BBC Earth") == "Nature's Winter Warriors BBC Earth");
    CHECK(SanitizeFileName("a/b\\c:d*e?f\"g<h>i|j") == "a b c d e f g h i j");
    CHECK(SanitizeFileName("   ...   ") == "video");
    CHECK(SanitizeFileName("") == "video");
    CHECK(SanitizeFileName("CON") == "video");
    CHECK(SanitizeFileName("trailing dots...") == "trailing dots");
    const std::string longTitle(300, 'x');
    CHECK(SanitizeFileName(longTitle).size() == 100);
    // Multi-byte characters must not be split by the length limit.
    std::string wide;
    for (int index = 0; index < 60; ++index) {
        wide += "\xE4\xB8\xAD";  // 中
    }
    const std::string chinese = SanitizeFileName(wide);
    std::string error2;
    CHECK(chinese.size() <= 100);
    CHECK(chinese.size() % 3 == 0);
    CHECK(ValidateRequestedFileName(chinese, error2));
}
