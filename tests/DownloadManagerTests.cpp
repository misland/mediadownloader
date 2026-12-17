#include "AppLogger.h"
#include "DownloadTask.h"
#include "I18n.h"
#include "ProcessUtils.h"
#include "Test.h"
#include "ToolLocator.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

using namespace md;

void RunDownloadManagerTests() {
    std::string error;
    CHECK(ValidateRequestedFileName("中文 视频-01", error));
    CHECK(ValidateRequestedFileName("movie.final", error));
    CHECK(!ValidateRequestedFileName("", error));
    CHECK(!ValidateRequestedFileName("folder/video", error));
    CHECK(!ValidateRequestedFileName("a:b", error));
    CHECK(!ValidateRequestedFileName("CON", error));
    CHECK(!ValidateRequestedFileName("com1.txt", error));
    CHECK(!ValidateRequestedFileName("video.", error));
    CHECK(!ValidateRequestedFileName(std::string("bad") + '\x1f', error));

    const auto unique = std::to_string(std::chrono::high_resolution_clock::now().time_since_epoch().count());
    const auto directory = std::filesystem::temp_directory_path() / ("MediaDownloader-tests-" + unique);
    std::filesystem::create_directories(directory);
    {
        std::ofstream(directory / "movie.mp4") << "existing";
        std::ofstream(directory / "movie-1.part") << "partial";
        std::ofstream(directory / "other.mkv") << "existing";
    }
    CHECK(SelectAvailableBaseName(directory, "movie", {}) == "movie-2");
    CHECK(SelectAvailableBaseName(directory, "new", {}) == "new");

    DownloadTaskSnapshot reservation;
    reservation.id = 99;
    reservation.saveDirectory = directory.u8string();
    reservation.requestedFileName = "queued";
    reservation.status = DownloadStatus::Queued;
    CHECK(SelectAvailableBaseName(directory, "queued", {reservation}) == "queued-1");
    reservation.status = DownloadStatus::Completed;
    CHECK(SelectAvailableBaseName(directory, "queued", {reservation}) == "queued");

    const auto sanitized = AppLogger::SanitizeUrls(
        "下载 https://example.com/path/video.mp4?token=secret&x=1 完成");
    CHECK(sanitized.find("secret") == std::string::npos);
    CHECK(sanitized.find("https://example.com/path/video.mp4") != std::string::npos);
    const auto sanitizedWithDirectory = AppLogger::SanitizeUrls(
        "URL=https://example.com/a?token=secret ，目录=C:\\output 中文");
    CHECK(sanitizedWithDirectory.find("secret") == std::string::npos);
    CHECK(sanitizedWithDirectory.find("，目录=C:\\output 中文") != std::string::npos);

    I18n::SetLanguageCode("zh_CN");
    CHECK(std::string(I18n::Text("状态").ToUTF8()) == "状态");
    CHECK(std::string(I18n::Text("开始下载").ToUTF8()) == "开始下载");
    I18n::SetLanguageCode("en");
    CHECK(I18n::GetLanguageCode() == "en");
    CHECK(I18n::Text("开始下载") == "Start Download");
    CHECK(I18n::Text("下载成功") == "Succeeded");

    // 非 UTF-8 的动态文本（子进程输出、异常信息）不能被整段丢弃。
    CHECK(!I18n::Text("error \xFF\xFE detail").IsEmpty());
    CHECK(!I18n::FromUtf8OrLocal("error \xFF\xFE detail").IsEmpty());
    CHECK(std::string(I18n::FromUtf8OrLocal("状态 ok").ToUTF8()) == "状态 ok");
    I18n::SetLanguageCode("zh_CN");
    CHECK(!I18n::Text("error \xFF\xFE detail").IsEmpty());

#ifdef _WIN32
    // 合法 UTF-8 原样返回；非 UTF-8 按本地代码页转换，结果不能为空。
    CHECK(ChildTextToUtf8("状态 ok") == "状态 ok");
    CHECK(!ChildTextToUtf8(std::string("abc") + '\xFF' + '\xFE').empty());
#endif
    I18n::SetLanguageCode("zh_CN");

    {
        AppLogger logger(directory);
        logger.Info("URL=https://example.com/a?private=value");
        std::filesystem::path logFile;
        for (const auto& entry : std::filesystem::directory_iterator(directory / "logs")) {
            if (entry.path().extension() == ".log") {
                logFile = entry.path();
                break;
            }
        }
        CHECK(!logFile.empty());
        std::ifstream input(logFile, std::ios::binary);
        const std::string logText((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        CHECK(logText.find("private=value") == std::string::npos);
        CHECK(logText.find("[Task#") == std::string::npos);
    }

    const auto tools = ToolLocator::LocateInDirectory(directory);
    CHECK(!tools.HasYtDlp());
    {
        std::ofstream(tools.ytDlp) << "placeholder";
        std::ofstream(tools.ffmpeg) << "placeholder";
    }
    CHECK(tools.HasYtDlp());
    CHECK(tools.HasFfmpeg());
    CHECK(!tools.HasFfprobe());
    CHECK(tools.FfmpegDirectory() == directory);

    std::filesystem::remove_all(directory);
}
