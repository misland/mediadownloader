#include "MediaProbe.h"

#include "JsonValue.h"
#include "ProcessCapture.h"
#include "ProcessUtils.h"

#include <cstdlib>
#include <string>
#include <system_error>
#include <vector>

namespace md {
namespace {

constexpr int kProbeTimeoutMs = 30000;

std::string DecodeChildText(const std::string& text) {
#ifdef _WIN32
    return ChildTextToUtf8(text);
#else
    return text;
#endif
}

// 取最后一行非空文本，失败原因通常就在最后一行。
std::string LastMeaningfulLine(const std::string& text) {
    std::string best;
    size_t start = 0;
    while (start <= text.size()) {
        const size_t end = text.find('\n', start);
        const std::string candidate =
            text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        const size_t first = candidate.find_first_not_of(" \t\r");
        const size_t last = candidate.find_last_not_of(" \t\r");
        if (first != std::string::npos) {
            best = candidate.substr(first, last - first + 1);
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    if (best.size() > 400) {
        best = best.substr(0, 400) + "...";
    }
    return best;
}

} // namespace

MediaInfo ProbeMediaFile(const std::filesystem::path& ffprobe, const std::filesystem::path& file) {
    MediaInfo info;
    std::error_code error;
    if (!std::filesystem::is_regular_file(ffprobe, error)) {
        info.errorMessage = "未找到 ffprobe.exe，无法读取视频信息。";
        return info;
    }
    if (!std::filesystem::is_regular_file(file, error)) {
        info.errorMessage = "文件不存在。";
        return info;
    }

    // 第一个参数必须是可执行文件路径（子进程的 argv[0]），详见 ProcessCapture.cpp 的说明。
    const std::vector<std::string> arguments{
        ffprobe.u8string(),
        "-v", "error",
        "-print_format", "json",
        "-show_format",
        "-show_streams",
        file.u8string(),
    };
    const auto capture = RunProcessCapture(ffprobe, arguments, file.parent_path(), kProbeTimeoutMs);
    if (!capture.started) {
        info.errorMessage = capture.startError.empty() ? std::string("无法启动 ffprobe。")
                                                       : capture.startError;
        return info;
    }
    if (capture.timedOut) {
        info.errorMessage = "读取视频信息超时（30 秒）。";
        return info;
    }
    if (capture.exitCode != 0) {
        const std::string detail = LastMeaningfulLine(DecodeChildText(capture.standardError));
        info.errorMessage = detail.empty() ? std::string("ffprobe 无法读取该文件。") : detail;
        return info;
    }

    JsonValue root;
    std::string parseError;
    if (!JsonValue::Parse(capture.standardOutput, root, parseError) || !root.IsObject()) {
        info.errorMessage = "ffprobe 返回的数据不是 JSON 对象。";
        return info;
    }

    // ffprobe 的 duration 是字符串（"20.000000"），index / attached_pic 是数字，两种都要能读。
    const auto readNumber = [](const JsonValue& node, const char* key, double fallback) {
        const auto* value = node.Find(key);
        if (value == nullptr) {
            return fallback;
        }
        if (value->IsNumber()) {
            return value->AsNumber(fallback);
        }
        if (value->IsString()) {
            const std::string& text = value->AsString();
            char* end = nullptr;
            const double parsed = std::strtod(text.c_str(), &end);
            if (end != nullptr && end != text.c_str()) {
                return parsed;
            }
        }
        return fallback;
    };

    if (const auto* format = root.Find("format"); format != nullptr && format->IsObject()) {
        info.duration = readNumber(*format, "duration", 0.0);
    }

    double videoStreamDuration = 0.0;
    if (const auto* streams = root.Find("streams"); streams != nullptr && streams->IsArray()) {
        for (const auto& stream : streams->Items()) {
            if (!stream.IsObject()) {
                continue;
            }
            const std::string type = stream.GetString("codec_type");
            const int index = static_cast<int>(readNumber(stream, "index", -1.0));
            if (type == "video") {
                // 封面图（attached_pic）不是真正的视频流，跳过。
                bool attachedPicture = false;
                if (const auto* disposition = stream.Find("disposition");
                    disposition != nullptr && disposition->IsObject()) {
                    attachedPicture = readNumber(*disposition, "attached_pic", 0.0) != 0.0;
                }
                if (!attachedPicture && info.videoStreamIndex < 0) {
                    info.videoStreamIndex = index;
                    info.hasVideo = true;
                    videoStreamDuration = readNumber(stream, "duration", 0.0);
                }
            } else if (type == "audio" && info.audioStreamIndex < 0) {
                info.audioStreamIndex = index;
                info.hasAudio = true;
            }
        }
    }

    if (!info.hasVideo) {
        info.errorMessage = "该文件没有可用的视频流。";
        return info;
    }
    // 个别文件没有容器级时长，退回视频流时长。
    if (info.duration <= 0.0) {
        info.duration = videoStreamDuration;
    }
    if (info.duration <= 0.0) {
        info.errorMessage = "该文件没有可用的时长信息。";
        return info;
    }
    info.ok = true;
    return info;
}

} // namespace md
