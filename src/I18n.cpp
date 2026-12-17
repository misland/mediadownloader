#include "I18n.h"

#include "ProcessUtils.h"

#include <unordered_map>

namespace md {
namespace {

UiLanguage currentLanguage = UiLanguage::ChineseSimplified;

const std::unordered_map<std::string, std::string>& EnglishCatalog() {
    static const std::unordered_map<std::string, std::string> catalog = {
        {"语言(&L)", "&Language"},
        {"媒体 URL", "Media URL"},
        {"https://example.com/video.mp4 或普通网页地址", "https://example.com/video.mp4 or a normal web page URL"},
        {"开始下载", "Start Download"},
        {"保存目录", "Save Directory"},
        {"浏览…", "Browse…"},
        {"文件名", "File Name"},
        {"不含扩展名；重名时自动追加 -1、-2", "No extension; -1, -2, etc. is appended on name conflicts"},
        {"最多同时下载 2 个任务", "Up to 2 concurrent downloads"},
        {"状态", "Status"},
        {"进度", "Progress"},
        {"已下载 / 总大小", "Downloaded / Total"},
        {"速度", "Speed"},
        {"剩余时间", "ETA"},
        {"进程 PID", "Process PID"},
        {"取消选中任务", "Cancel Selected"},
        {"查看错误", "View Error"},
        {"正在检测下载工具…", "Detecting download tools…"},
        {"仅下载你有权访问和保存的媒体内容。", "Only download media you are authorized to access and save."},

        {"排队中", "Queued"},
        {"正在启动", "Starting"},
        {"下载中", "Downloading"},
        {"后处理", "Post-processing"},
        {"下载成功", "Succeeded"},
        {"下载成功（有警告）", "Succeeded (with warnings)"},
        {"下载失败（超时）", "Failed (timeout)"},
        {"下载失败", "Failed"},
        {"超时终止中", "Terminating after timeout"},
        {"取消中", "Cancelling"},
        {"已取消", "Cancelled"},
        {"未知", "Unknown"},
        {"任务警告", "Task Warning"},

        {"正在探测视频信息，请稍候…", "Probing video information, please wait…"},
        {"探测失败", "Probe Failed"},
        {"探测失败。", "Probe failed."},
        {"无法启动探测线程。", "Could not start the probe thread."},
        {"探测超时（120 秒内 yt-dlp 没有返回结果）。",
         "Probe timed out (yt-dlp returned nothing within 120 seconds)."},
        {"yt-dlp 返回的元数据不是 JSON 对象。", "The metadata returned by yt-dlp is not a JSON object."},
        {"未在该链接的元数据中找到可下载的视频格式。",
         "No downloadable video format was found in the metadata for this URL."},
        {"未在应用程序目录中找到 yt-dlp.exe。", "yt-dlp.exe was not found in the application directory."},
        {"提示：YouTube 要求登录验证。请完全关闭 Chrome 后重试，应用会自动读取 Chrome Cookie；"
         "也可以在 config.ini 中把 cookies_from_browser 设为 chrome。",
         "Hint: YouTube requires sign-in verification. Close Chrome completely and retry; the application "
         "reads Chrome cookies automatically. You can also set cookies_from_browser=chrome in config.ini."},
        {"提示：读取浏览器 Cookie 需要该浏览器处于完全关闭状态。",
         "Hint: reading browser cookies requires that browser to be completely closed."},

        {"选择分辨率与字幕", "Select Resolution and Subtitles"},
        {"时长", "Duration"},
        {"播放量", "Views"},
        {"视频格式", "Video Formats"},
        {"分辨率", "Resolution"},
        {"编码", "Codec"},
        {"帧率", "FPS"},
        {"大小", "Size"},
        {"格式 ID", "Format ID"},
        {"音轨", "Audio"},
        {"含音频", "With audio"},
        {"需合并音轨", "Merge audio"},
        {"字幕（可多选）", "Subtitles (multi-select)"},
        {"（自动）", " (auto)"},
        {"（人工）", " (human)"},
        {"该视频没有可用字幕", "No subtitles are available for this video"},
        {"未检测到 FFmpeg：仅列出自带音轨的格式。",
         "FFmpeg not detected: only formats that already contain an audio track are listed."},
        {"确定", "OK"},
        {"取消", "Cancel"},
        {"重新探测", "Re-probe"},
        {"以下为上次探测的结果（", "Showing the previous probe result ("},
        {"）。如需更新，请点击“重新探测”。", "). Click \"Re-probe\" to refresh."},
        {"请先选择一个视频格式。", "Select a video format first."},

        {"直链（.mp4/.m3u8 等）直接下载；普通网页会先探测并让你选择格式。",
         "Direct links (.mp4/.m3u8, etc.) download immediately; normal pages are probed first so you can "
         "choose a format."},
        {"是否仍按 yt-dlp 默认格式直接下载？", "Download anyway using yt-dlp's default format?"},
        {"已选择格式：", "Selected format: "},
        {"字幕：", "Subtitles: "},
        {"无", "None"},

        {"字幕下载超时（30 秒无响应），视频文件已保留。",
         "Subtitle download timed out after 30 seconds; the video file was kept."},
        {"所选格式需要 FFmpeg 合并音视频，但未找到 ffmpeg.exe。请改选带音轨的格式，或补齐 FFmpeg。",
         "The selected format needs FFmpeg to merge audio and video, but ffmpeg.exe was not found. "
         "Pick a format that already contains audio, or install FFmpeg."},

        {"yt-dlp 已就绪", "yt-dlp ready"},
        {"缺少 yt-dlp.exe，下载已禁用", "yt-dlp.exe is missing; downloads disabled"},
        {"FFmpeg/FFprobe 已就绪", "FFmpeg/FFprobe ready"},
        {"FFmpeg 配套不完整，部分任务可能失败", "FFmpeg tools incomplete; some tasks may fail"},
        {"请将 yt-dlp.exe 放在 MediaDownloader.exe 同一目录后重新启动程序。",
         "Place yt-dlp.exe in the same directory as MediaDownloader.exe, then restart the application."},
        {"下载工具缺失", "Download Tool Missing"},

        {"请输入一个有效、不含空白的 HTTP/HTTPS 媒体 URL。",
         "Enter a valid HTTP/HTTPS media URL without whitespace."},
        {"输入检查", "Input Validation"},
        {"请选择保存目录。", "Select a save directory."},
        {"保存目录不存在且无法创建，请检查路径和权限。",
         "The save directory does not exist and could not be created. Check the path and permissions."},
        {"目录不可用", "Directory Unavailable"},
        {"保存目录不可写，请选择其他目录。", "The save directory is not writable. Choose another directory."},
        {"文件名不能为空。", "The file name cannot be empty."},
        {"文件名不能以空格或点结尾。", "The file name cannot end with a space or period."},
        {"文件名包含路径分隔符、控制字符或 Windows 非法字符。",
         "The file name contains a path separator, control character, or invalid Windows character."},
        {"文件名不能使用 Windows 保留设备名。", "The file name cannot be a reserved Windows device name."},
        {"文件名不可用", "Invalid File Name"},
        {"选择媒体保存目录", "Select Media Save Directory"},
        {"该任务没有可显示的错误信息。", "No error information is available for this task."},
        {"任务详情", "Task Details"},
        {"任务失败原因", "Task Failure Reason"},

        {"下载超时（30 秒无响应），正在终止任务。",
         "Download timed out after 30 seconds without response; terminating the task."},
        {"下载超时（30 秒无响应），yt-dlp 及其子进程已终止。",
         "Download timed out after 30 seconds without response; yt-dlp and its child processes were terminated."},
        {"未找到应用程序根目录下的 yt-dlp.exe，无法启动下载。",
         "yt-dlp.exe was not found in the application directory; the download cannot start."},
        {"未找到应用程序根目录下的 yt-dlp.exe。",
         "yt-dlp.exe was not found in the application directory."},
        {"程序启动失败：", "Application startup failed: "},
    };
    return catalog;
}

} // namespace

void I18n::SetLanguage(UiLanguage language) {
    currentLanguage = language;
}

void I18n::SetLanguageCode(const std::string& languageCode) {
    currentLanguage = languageCode == "en" || languageCode == "en_US"
        ? UiLanguage::English
        : UiLanguage::ChineseSimplified;
}

UiLanguage I18n::GetLanguage() {
    return currentLanguage;
}

std::string I18n::GetLanguageCode() {
    return currentLanguage == UiLanguage::English ? "en" : "zh_CN";
}

wxString I18n::FromUtf8OrLocal(std::string_view value) {
    if (value.empty()) {
        return wxString();
    }
    // wxString::FromUTF8 遇到非 UTF-8 字节时会整段返回空串，所以先试 UTF-8，失败再兜底。
    const wxString text = wxString::FromUTF8(value.data(), static_cast<int>(value.size()));
    if (!text.empty()) {
        return text;
    }
#ifdef _WIN32
    const std::string converted = ChildTextToUtf8(std::string(value));
    if (!converted.empty()) {
        return wxString::FromUTF8(converted.data(), static_cast<int>(converted.size()));
    }
#endif
    return wxString::From8BitData(value.data(), value.size());
}

wxString I18n::Text(std::string_view utf8Text) {
    const std::string key(utf8Text);
    std::string result = key;
    if (currentLanguage == UiLanguage::English) {
        const auto& catalog = EnglishCatalog();
        const auto translated = catalog.find(key);
        if (translated != catalog.end()) {
            result = translated->second;
        } else {
            // Messages that combine a fixed prefix with child-process output are
            // translated prefix-wise so the dynamic part stays untouched.
            static const std::pair<std::string, std::string> prefixes[] = {
                {"yt-dlp 启动或运行失败，退出码：", "yt-dlp failed to start or run, exit code: "},
                {"字幕下载失败（视频已保留）：", "Subtitle download failed (video kept): "},
            };
            for (const auto& prefix : prefixes) {
                if (key.compare(0, prefix.first.size(), prefix.first) == 0) {
                    result = prefix.second + key.substr(prefix.first.size());
                    break;
                }
            }
        }
    }
    return FromUtf8OrLocal(result);
}

} // namespace md
