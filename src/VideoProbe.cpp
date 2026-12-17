#include "VideoProbe.h"

#include "JsonValue.h"
#include "ProcessCapture.h"
#include "ProcessUtils.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace md {
namespace {

// 子进程输出可能是本地代码页（例如中文 Windows 上的 GBK）。转换成 UTF-8，
// 否则错误文本在界面和日志里会变成乱码，甚至整段丢失。
std::string DecodeChildText(const std::string& value) {
#ifdef _WIN32
    return ChildTextToUtf8(value);
#else
    return value;
#endif
}

std::string ToLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool IsCodecPresent(const std::string& codec) {
    const std::string lowered = ToLower(codec);
    return !lowered.empty() && lowered != "none" && lowered != "images";
}

int CodecRank(const std::string& vcodec) {
    const std::string lowered = ToLower(vcodec);
    if (lowered.rfind("avc", 0) == 0 || lowered.rfind("h264", 0) == 0) {
        return 4;
    }
    if (lowered.rfind("hev", 0) == 0 || lowered.rfind("hvc", 0) == 0 || lowered.rfind("h265", 0) == 0) {
        return 3;
    }
    if (lowered.rfind("vp9", 0) == 0 || lowered.rfind("vp09", 0) == 0) {
        return 2;
    }
    if (lowered.rfind("av01", 0) == 0 || lowered.rfind("av1", 0) == 0) {
        return 1;
    }
    return 0;
}

std::string TrimLine(std::string value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string LastMeaningfulLine(const std::string& text) {
    size_t end = text.size();
    while (end > 0) {
        const auto lineStart = text.rfind('\n', end - 1);
        const size_t begin = lineStart == std::string::npos ? 0 : lineStart + 1;
        const std::string line = TrimLine(text.substr(begin, end - begin));
        if (!line.empty() && line.rfind("WARNING:", 0) != 0) {
            return line;
        }
        if (lineStart == std::string::npos) {
            break;
        }
        end = lineStart;
    }
    return {};
}

ProbeFormat ReadFormat(const JsonValue& value) {
    ProbeFormat format;
    format.formatId = value.GetString("format_id");
    format.ext = value.GetString("ext");
    format.width = static_cast<int>(value.GetNumber("width", 0));
    format.height = static_cast<int>(value.GetNumber("height", 0));
    format.fps = value.GetNumber("fps", 0.0);
    format.vcodec = value.GetString("vcodec");
    format.acodec = value.GetString("acodec");
    format.tbr = value.GetNumber("tbr", 0.0);
    if (const JsonValue* size = value.Find("filesize")) {
        format.filesize = size->AsInteger(0);
    } else if (const JsonValue* approx = value.Find("filesize_approx")) {
        format.filesize = approx->AsInteger(0);
    }
    format.formatNote = value.GetString("format_note");
    format.language = value.GetString("language");
    format.protocol = value.GetString("protocol");
    if (const JsonValue* preference = value.Find("language_preference")) {
        format.languagePreference = static_cast<int>(preference->AsNumber(0));
    }
    format.hasVideo = IsCodecPresent(format.vcodec);
    format.hasAudio = IsCodecPresent(format.acodec);
    return format;
}

void CollectSubtitles(const JsonValue* node, bool automatic, std::vector<ProbeSubtitle>& out) {
    if (node == nullptr || !node->IsObject()) {
        return;
    }
    for (const auto& member : node->Members()) {
        ProbeSubtitle subtitle;
        subtitle.code = member.first;
        subtitle.automatic = automatic;
        if (member.second.IsArray() && !member.second.Items().empty()) {
            subtitle.name = member.second.Items().front().GetString("name");
        }
        if (subtitle.name.empty()) {
            subtitle.name = subtitle.code;
        }
        out.push_back(subtitle);
    }
}

bool SubtitleLess(const ProbeSubtitle& left, const ProbeSubtitle& right) {
    if (left.automatic != right.automatic) {
        return !left.automatic;  // human-made subtitles first
    }
    const auto rank = [](const std::string& code) {
        const std::string lowered = ToLower(code);
        if (lowered == "en") {
            return 0;
        }
        if (lowered.rfind("en-", 0) == 0) {
            return 1;
        }
        if (lowered.rfind("zh", 0) == 0) {
            return 2;
        }
        return 3;
    };
    const int leftRank = rank(left.code);
    const int rightRank = rank(right.code);
    if (leftRank != rightRank) {
        return leftRank < rightRank;
    }
    return left.code < right.code;
}

} // namespace

std::string ProbeFormat::ResolutionLabel() const {
    if (hasVideo && height > 0) {
        return std::to_string(height) + "p";
    }
    if (hasVideo) {
        return formatNote.empty() ? ext : formatNote;
    }
    return "仅音频";
}

std::string ProbeFormat::CodecLabel() const {
    switch (CodecRank(vcodec)) {
    case 4:
        return "H.264";
    case 3:
        return "H.265";
    case 2:
        return "VP9";
    case 1:
        return "AV1";
    default:
        break;
    }
    if (hasVideo) {
        return vcodec.empty() ? "-" : vcodec;
    }
    return acodec.empty() ? "-" : acodec;
}

std::string ProbeFormat::FormatSelector() const {
    return hasAudio ? formatId : formatId + "+bestaudio";
}

VideoProbe::VideoProbe(ToolPaths tools) : tools_(std::move(tools)) {}

std::vector<std::string> VideoProbe::BuildArguments(const std::string& url,
                                                    const NetworkOptions& network) {
    std::vector<std::string> arguments{
        "--ignore-config",
        "--no-warnings",
        "--skip-download",
        "--no-playlist",
        "--socket-timeout", "30",
        "--dump-single-json",
    };
    const auto networkArguments = BuildNetworkArguments(network);
    arguments.insert(arguments.end(), networkArguments.begin(), networkArguments.end());
    arguments.push_back(url);
    return arguments;
}

bool VideoProbe::ParseMetadata(const std::string& json, ProbeResult& result, std::string& error) {
    JsonValue root;
    if (!JsonValue::Parse(json, root, error)) {
        return false;
    }
    if (!root.IsObject()) {
        error = "yt-dlp 返回的元数据不是 JSON 对象。";
        return false;
    }

    result.title = root.GetString("title");
    result.uploader = root.GetString("uploader");
    result.uploadDate = root.GetString("upload_date");
    result.duration = root.GetNumber("duration", 0.0);
    if (const JsonValue* views = root.Find("view_count")) {
        result.viewCount = views->AsInteger(0);
    }

    // Keep one representative per (resolution, frame rate, codec, audio layout).
    std::map<std::string, std::pair<int, ProbeFormat>> best;
    if (const JsonValue* formats = root.Find("formats")) {
        if (formats->IsArray()) {
            for (const JsonValue& item : formats->Items()) {
                if (!item.IsObject() || item.GetString("format_id").empty()) {
                    continue;
                }
                if (const JsonValue* drm = item.Find("has_drm")) {
                    if (drm->AsBool(false)) {
                        continue;
                    }
                }
                const ProbeFormat format = ReadFormat(item);
                if (!format.hasVideo) {
                    continue;  // audio-only tracks are merged automatically
                }
                const std::string key = std::to_string(format.height) + "|" +
                                        std::to_string(static_cast<int>(std::lround(format.fps))) + "|" +
                                        ToLower(format.vcodec) + "|" + (format.hasAudio ? "1" : "0");
                int score = format.languagePreference;
                if (ToLower(format.protocol) == "https") {
                    score += 2;
                }
                if (format.filesize > 0) {
                    score += 1;
                }
                const auto existing = best.find(key);
                if (existing == best.end() || score > existing->second.first) {
                    best[key] = {score, format};
                }
            }
        }
    }

    result.formats.clear();
    result.formats.reserve(best.size());
    for (const auto& entry : best) {
        result.formats.push_back(entry.second.second);
    }
    std::sort(result.formats.begin(), result.formats.end(), [](const ProbeFormat& a, const ProbeFormat& b) {
        if (a.height != b.height) {
            return a.height > b.height;
        }
        const int leftCodec = CodecRank(a.vcodec);
        const int rightCodec = CodecRank(b.vcodec);
        if (leftCodec != rightCodec) {
            return leftCodec > rightCodec;
        }
        if (a.hasAudio != b.hasAudio) {
            return !a.hasAudio;  // video-only rows first: they merge the best audio track
        }
        return a.tbr > b.tbr;
    });

    result.subtitles.clear();
    std::vector<ProbeSubtitle> collected;
    CollectSubtitles(root.Find("subtitles"), false, collected);
    CollectSubtitles(root.Find("automatic_captions"), true, collected);
    std::map<std::string, ProbeSubtitle> unique;
    for (const auto& subtitle : collected) {
        const auto existing = unique.find(subtitle.code);
        if (existing == unique.end() || (existing->second.automatic && !subtitle.automatic)) {
            unique[subtitle.code] = subtitle;
        }
    }
    result.subtitles.reserve(unique.size());
    for (const auto& entry : unique) {
        result.subtitles.push_back(entry.second);
    }
    std::sort(result.subtitles.begin(), result.subtitles.end(), SubtitleLess);

    if (result.formats.empty()) {
        error = "未在该链接的元数据中找到可下载的视频格式。";
        return false;
    }
    return true;
}

int VideoProbe::SelectDefaultFormatIndex(const std::vector<ProbeFormat>& formats, bool preferMuxedAudio) {
    int bestIndex = formats.empty() ? -1 : 0;
    long long bestScore = -1;
    for (size_t index = 0; index < formats.size(); ++index) {
        const ProbeFormat& format = formats[index];
        long long score = static_cast<long long>(format.height) * 1000;
        score += CodecRank(format.vcodec) * 10;
        if (format.hasAudio == preferMuxedAudio) {
            score += 5;
        }
        if (format.filesize > 0) {
            score += 1;
        }
        if (score > bestScore) {
            bestScore = score;
            bestIndex = static_cast<int>(index);
        }
    }
    return bestIndex;
}

std::vector<std::string> VideoProbe::SelectDefaultSubtitleCodes(
    const std::vector<ProbeSubtitle>& subtitles) {
    for (const auto& subtitle : subtitles) {
        if (ToLower(subtitle.code) == "en") {
            return {subtitle.code};
        }
    }
    for (const auto& subtitle : subtitles) {
        if (ToLower(subtitle.code).rfind("en-", 0) == 0) {
            return {subtitle.code};
        }
    }
    return {};
}

ProbeResult VideoProbe::Probe(const std::string& url,
                              const std::vector<NetworkOptions>& attempts) const {
    ProbeResult result;
    if (!tools_.HasYtDlp()) {
        result.errorMessage = "未在应用程序目录中找到 yt-dlp.exe。";
        return result;
    }

    std::string lastError;
    for (const auto& network : attempts) {
        const auto capture = RunProcessCapture(tools_.ytDlp, BuildArguments(url, network),
                                               tools_.applicationDirectory, 120000);
        if (!capture.started) {
            lastError = capture.startError;
            continue;
        }
        if (capture.timedOut) {
            lastError = "探测超时（120 秒内 yt-dlp 没有返回结果）。";
            continue;
        }
        if (capture.exitCode != 0) {
            lastError = LastMeaningfulLine(DecodeChildText(capture.standardError));
            if (lastError.empty()) {
                lastError = "yt-dlp 退出码 " + std::to_string(capture.exitCode) + "。";
            }
            continue;
        }
        ProbeResult parsed;
        std::string parseError;
        if (!ParseMetadata(capture.standardOutput, parsed, parseError)) {
            lastError = parseError;
            continue;
        }
        parsed.ok = true;
        parsed.usedNetwork = network;
        return parsed;
    }

    if (lastError.find("Sign in to confirm") != std::string::npos ||
        lastError.find("not a bot") != std::string::npos) {
        result.hint = "提示：YouTube 要求登录验证。请完全关闭 Chrome 后重试，应用会自动读取 Chrome Cookie；"
                      "也可以在 config.ini 中把 cookies_from_browser 设为 chrome。";
    } else if (lastError.find("cookie database") != std::string::npos ||
               lastError.find("Could not copy") != std::string::npos) {
        result.hint = "提示：读取浏览器 Cookie 需要该浏览器处于完全关闭状态。";
    }
    result.errorMessage = lastError.empty() ? "探测失败。" : lastError;
    return result;
}

} // namespace md
