#pragma once

// 视频裁剪的纯逻辑：片段标记状态机、输出路径与 ffmpeg 参数生成。
// 不依赖 wxWidgets，便于单元测试。

#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace md {

struct EditSegment {
    double start{0.0};
    double end{0.0};
};

// 时间轴标记状态机：
//   第一次点击 → 记为“待定起点”；
//   第二次点击 → 若晚于起点则生成片段，否则忽略（结束点不能在起点之前）；
//   CancelPending()（绑定 ESC）→ 丢弃待定起点，不影响已完成的片段。
class SegmentTracker {
public:
    enum class ClickResult { Ignored, StartMarked, SegmentAdded };

    // 允许的最短片段，避免在同一点连点两次生成空片段。
    static constexpr double kMinimumLength = 0.05;

    ClickResult Click(double seconds);
    bool CancelPending();

    bool HasPending() const { return hasPending_; }
    double PendingStart() const { return pendingStart_; }
    const std::vector<EditSegment>& Segments() const { return segments_; }
    bool Remove(std::size_t index);
    void Clear();

private:
    bool hasPending_{false};
    double pendingStart_{0.0};
    std::vector<EditSegment> segments_;
};

// 目前只支持 mp4 源文件。
bool IsSupportedEditSource(const std::filesystem::path& source);

// 输出文件：与源文件同目录的 "<原文件名>-edit.mp4"（是否覆盖由调用方决定）。
std::filesystem::path BuildEditOutputPath(const std::filesystem::path& source);

// 单个片段的流复制裁剪。-ss 与 -to 都作为输入选项，ffmpeg 会自行定位到起点之前
// 最近的关键帧（片头可能多出最多一个 GOP），片尾仍落在标记的结束点。
// videoStreamIndex / audioStreamIndex 为 ffprobe 得到的绝对流索引，-1 表示未知。
std::vector<std::string> BuildTrimArguments(const std::filesystem::path& source,
                                            double start,
                                            double end,
                                            const std::filesystem::path& output,
                                            int videoStreamIndex = -1,
                                            int audioStreamIndex = -1);

// concat 列表内容（UTF-8），每行一个 "file '<路径>'"。
std::string BuildConcatListContent(const std::vector<std::filesystem::path>& segments);

// 把裁剪出的片段合并成最终文件（流复制）。
std::vector<std::string> BuildConcatArguments(const std::filesystem::path& listFile,
                                              const std::filesystem::path& output);

// "mm:ss" / "h:mm:ss" 形式的显示文本。
std::string FormatTimeLabel(double seconds);

} // namespace md
