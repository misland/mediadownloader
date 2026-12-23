#include "Test.h"

#include "EditPlan.h"

#include <filesystem>
#include <string>
#include <vector>

namespace {

using md::EditSegment;
using md::SegmentTracker;

void TestTrackerMarksStartThenEnd() {
    SegmentTracker tracker;
    CHECK(tracker.Click(10.0) == SegmentTracker::ClickResult::StartMarked);
    CHECK(tracker.HasPending());
    CHECK(tracker.PendingStart() == 10.0);
    CHECK(tracker.Segments().empty());

    CHECK(tracker.Click(25.5) == SegmentTracker::ClickResult::SegmentAdded);
    CHECK(!tracker.HasPending());
    CHECK(tracker.Segments().size() == 1);
    CHECK(tracker.Segments()[0].start == 10.0);
    CHECK(tracker.Segments()[0].end == 25.5);
}

void TestTrackerIgnoresEndBeforeStart() {
    SegmentTracker tracker;
    CHECK(tracker.Click(30.0) == SegmentTracker::ClickResult::StartMarked);
    // 结束点早于起点：不响应，起点保持待定。
    CHECK(tracker.Click(10.0) == SegmentTracker::ClickResult::Ignored);
    CHECK(tracker.HasPending());
    CHECK(tracker.PendingStart() == 30.0);
    CHECK(tracker.Segments().empty());

    // 同一点或过近的点击同样忽略，避免生成空片段。
    CHECK(tracker.Click(30.0) == SegmentTracker::ClickResult::Ignored);
    CHECK(tracker.Click(30.01) == SegmentTracker::ClickResult::Ignored);
    CHECK(tracker.Segments().empty());

    CHECK(tracker.Click(31.0) == SegmentTracker::ClickResult::SegmentAdded);
    CHECK(tracker.Segments().size() == 1);
}

void TestTrackerCancelPending() {
    SegmentTracker tracker;
    CHECK(!tracker.CancelPending());  // 没有待定起点时无操作
    CHECK(tracker.Click(5.0) == SegmentTracker::ClickResult::StartMarked);
    CHECK(tracker.CancelPending());
    CHECK(!tracker.HasPending());
    CHECK(tracker.Segments().empty());

    // 取消后重新点击应作为新的起点。
    CHECK(tracker.Click(2.0) == SegmentTracker::ClickResult::StartMarked);
    CHECK(tracker.PendingStart() == 2.0);
}

void TestTrackerMultipleSegmentsAndRemove() {
    SegmentTracker tracker;
    tracker.Click(1.0);
    tracker.Click(2.0);
    tracker.Click(5.0);
    tracker.Click(8.0);
    CHECK(tracker.Segments().size() == 2);

    CHECK(tracker.Remove(0));
    CHECK(tracker.Segments().size() == 1);
    CHECK(tracker.Segments()[0].start == 5.0);
    CHECK(tracker.Segments()[0].end == 8.0);

    CHECK(!tracker.Remove(9));  // 越界不崩溃
    tracker.Clear();
    CHECK(tracker.Segments().empty());
    CHECK(!tracker.HasPending());
}

void TestNegativeTimeIsClamped() {
    SegmentTracker tracker;
    CHECK(tracker.Click(-3.0) == SegmentTracker::ClickResult::StartMarked);
    CHECK(tracker.PendingStart() == 0.0);
}

void TestSupportedSource() {
    CHECK(md::IsSupportedEditSource(std::filesystem::u8path("C:/videos/clip.mp4")));
    CHECK(md::IsSupportedEditSource(std::filesystem::u8path("C:/videos/clip.MP4")));
    CHECK(!md::IsSupportedEditSource(std::filesystem::u8path("C:/videos/clip.mkv")));
    CHECK(!md::IsSupportedEditSource(std::filesystem::u8path("C:/videos/clip.mp4.part")));
}

void TestOutputPath() {
    const auto output = md::BuildEditOutputPath(std::filesystem::u8path("D:/downloads/my clip.mp4"));
    CHECK(output.parent_path() == std::filesystem::u8path("D:/downloads"));
    CHECK(output.filename() == std::filesystem::u8path("my clip-edit.mp4"));
}

void TestTrimArguments() {
    const auto arguments = md::BuildTrimArguments(std::filesystem::u8path("D:/in.mp4"), 12.5, 20.0,
                                                  std::filesystem::u8path("D:/seg.mp4"), 0, 1);
    const std::vector<std::string> expectedPrefix{
        "-hide_banner", "-nostdin", "-y", "-ss", "12.500", "-to", "20.000", "-i", "D:/in.mp4",
        "-map", "0:0", "-map", "0:1", "-c:v", "copy", "-c:a", "copy",
        "-avoid_negative_ts", "make_zero", "D:/seg.mp4"
    };
    CHECK(arguments == expectedPrefix);

    // 未探测到流索引时退回按类型选择，音频可选。
    const auto fallback = md::BuildTrimArguments(std::filesystem::u8path("in.mp4"), 0.0, 1.0,
                                                 std::filesystem::u8path("out.mp4"));
    bool sawVideoMap = false;
    bool sawOptionalAudioMap = false;
    for (std::size_t index = 0; index + 1 < fallback.size(); ++index) {
        if (fallback[index] == "-map" && fallback[index + 1] == "0:v:0") {
            sawVideoMap = true;
        }
        if (fallback[index] == "-map" && fallback[index + 1] == "0:a?") {
            sawOptionalAudioMap = true;
        }
    }
    CHECK(sawVideoMap);
    CHECK(sawOptionalAudioMap);
}

void TestConcatListAndArguments() {
    const std::vector<std::filesystem::path> parts{
        std::filesystem::u8path("C:/tmp/seg_001.mp4"),
        std::filesystem::u8path("C:/tmp/it's here.mp4"),
    };
    const std::string content = md::BuildConcatListContent(parts);
    CHECK(content.find("file 'C:/tmp/seg_001.mp4'") != std::string::npos);
    // 单引号按 shell 风格转义。
    CHECK(content.find("file 'C:/tmp/it'\\''s here.mp4'") != std::string::npos);

    const auto arguments = md::BuildConcatArguments(std::filesystem::u8path("C:/tmp/list.txt"),
                                                    std::filesystem::u8path("C:/out-edit.mp4"));
    const std::vector<std::string> expected{
        "-hide_banner", "-nostdin", "-y", "-f", "concat", "-safe", "0", "-i", "C:/tmp/list.txt",
        "-map", "0", "-c", "copy", "-movflags", "+faststart", "C:/out-edit.mp4"
    };
    CHECK(arguments == expected);
}

void TestTimeLabel() {
    CHECK(md::FormatTimeLabel(0.0) == "00:00");
    CHECK(md::FormatTimeLabel(59.4) == "00:59");
    CHECK(md::FormatTimeLabel(75.0) == "01:15");
    CHECK(md::FormatTimeLabel(3725.0) == "1:02:05");
    CHECK(md::FormatTimeLabel(-5.0) == "00:00");
}

} // namespace

void RunEditPlanTests() {
    TestTrackerMarksStartThenEnd();
    TestTrackerIgnoresEndBeforeStart();
    TestTrackerCancelPending();
    TestTrackerMultipleSegmentsAndRemove();
    TestNegativeTimeIsClamped();
    TestSupportedSource();
    TestOutputPath();
    TestTrimArguments();
    TestConcatListAndArguments();
    TestTimeLabel();
}
