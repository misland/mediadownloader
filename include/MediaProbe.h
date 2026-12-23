#pragma once

// 用 ffprobe 读取本地视频文件的时长与流信息，供视频编辑窗口使用。

#include <filesystem>
#include <string>

namespace md {

struct MediaInfo {
    bool ok{false};
    double duration{0.0};
    bool hasVideo{false};
    bool hasAudio{false};
    // 绝对流索引（ffprobe 的 stream.index），-1 表示未知。
    int videoStreamIndex{-1};
    int audioStreamIndex{-1};
    // 失败原因：静态文案走 I18n::Text 翻译，动态文本原样显示。
    std::string errorMessage;
};

// 阻塞式读取，文件在本地，通常几十毫秒返回。
MediaInfo ProbeMediaFile(const std::filesystem::path& ffprobe, const std::filesystem::path& file);

} // namespace md
