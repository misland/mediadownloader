#pragma once

// 视频裁剪窗口（模态）：播放预览 + 时间轴打标记 + ffmpeg 流复制裁剪合并。
// 目前只支持 mp4 源文件，输出为同目录的 "<原文件名>-edit.mp4"（直接覆盖）。

#include "AppLogger.h"
#include "EditPlan.h"
#include "MediaProbe.h"
#include "TimelinePanel.h"
#include "ToolLocator.h"
#include "UiTheme.h"

#include <wx/dialog.h>
#ifndef MD_NO_WXMEDIA
#include <wx/mediactrl.h>
#endif
#include <wx/stattext.h>
#include <wx/timer.h>

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace md {

// 后台裁剪线程回传的结果。静态文案与动态文本分字段保存，界面层按需做 i18n。
struct EditResult {
    bool ok{false};
    bool cancelled{false};
    bool timedOut{false};
    int totalSegments{0};
    int failedSegment{-1};      // 从 1 起；-1 表示不是单片段裁剪失败
    std::string startError;     // 启动 ffmpeg 失败（动态文本）
    std::string errorText;      // ffmpeg 报错摘要（动态文本）
    std::string tempDirectory;  // 临时目录创建失败时回填（UTF-8）
    std::string outputPath;     // 成功时的输出文件（UTF-8）
};

class VideoEditorDialog final : public wxDialog {
public:
    VideoEditorDialog(wxWindow* parent,
                      const std::filesystem::path& source,
                      const MediaInfo& info,
                      ToolPaths tools,
                      AppLogger* logger);
    ~VideoEditorDialog() override;

private:
    void BuildUi();
    bool CreateMediaControl(wxWindow* parent);
    void PrimeFramePreview(double seconds = -1.0);
    void CancelPrime();
    void RefreshSegmentViews();
    void SetStatus(const wxString& text);
    void SetBusy(bool busy);
    void CancelPendingStart();
    void StartTrim();
    void RunTrim(std::vector<EditSegment> segments);
    void HandleEditResult(const EditResult& result);
    void CancelAndJoin();

    void OnTimelineClick(TimelineClickEvent& event);
    void OnSegmentSelection(wxListEvent& event);
    void OnPlayPause(wxCommandEvent& event);
    void OnStop(wxCommandEvent& event);
    void OnRemoveSegment(wxCommandEvent& event);
    void OnTrim(wxCommandEvent& event);
    void OnCloseButton(wxCommandEvent& event);
    void OnTimer(wxTimerEvent& event);
    void OnCharHook(wxKeyEvent& event);
    void OnClose(wxCloseEvent& event);

    std::filesystem::path source_;
    MediaInfo info_;
    ToolPaths tools_;
    AppLogger* logger_{nullptr};

#ifndef MD_NO_WXMEDIA
    wxMediaCtrl* media_{nullptr};
#endif
    bool playbackAvailable_{false};
    // 播放后端缺失时只弹一次安装提示。
    bool playbackWarningShown_{false};
    // 媒体控件在“停止”状态下定位不会出画面：定位后先静音播放、下一拍暂停，
    // 让画面停在被点击的那一帧。
    bool primePending_{false};
    int primeVolume_{100};
    long long primeSeekMs_{-1};
    int primeTicks_{0};
    bool initialPrimePending_{false};
    bool primeIsInitial_{false};
    int initialPrimeAttempts_{0};
    TimelinePanel* timeline_{nullptr};
    ui::ThemedList* segmentList_{nullptr};
    ui::ThemedButton* playButton_{nullptr};
    ui::ThemedButton* stopButton_{nullptr};
    ui::ThemedButton* removeButton_{nullptr};
    ui::ThemedButton* trimButton_{nullptr};
    ui::ThemedButton* closeButton_{nullptr};
    wxStaticText* fileLabel_{nullptr};
    wxStaticText* playbackHint_{nullptr};
    wxStaticText* helpLabel_{nullptr};
    wxStaticText* statusLabel_{nullptr};
    wxTimer timer_;

    SegmentTracker tracker_;
    std::thread trimThread_;
    std::atomic<bool> busy_{false};
    std::atomic<bool> cancel_{false};
    // 后台线程只写这里，界面定时器读取；避免向即将销毁的窗口投递线程事件。
    std::mutex progressMutex_;
    int progressIndex_{0};   // 0 未开始；1..N 正在裁剪第 N 个；-1 正在合并
    int progressTotal_{0};
    bool resultReady_{false};
    EditResult result_;
};

} // namespace md
