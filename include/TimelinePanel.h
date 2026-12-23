#pragma once

// 自绘时间轴：刻度、已选片段、待定起点标记、播放头与悬停时间。
// 点击时抛出 mdEVT_TIMELINE_CLICK（携带秒数），由编辑窗口决定如何处理。

#include "EditPlan.h"

#include <wx/event.h>
#include <wx/panel.h>

#include <vector>

namespace md {

class TimelineClickEvent final : public wxCommandEvent {
public:
    // 默认参数满足 wxEventTypeTag 对“事件类型 + 窗口 id”构造函数的要求。
    TimelineClickEvent(wxEventType type = wxEVT_NULL, int id = 0, double seconds = 0.0)
        : wxCommandEvent(type, id), seconds_(seconds) {}

    double GetSeconds() const { return seconds_; }
    wxEvent* Clone() const override { return new TimelineClickEvent(*this); }

private:
    double seconds_;
};

wxDECLARE_EVENT(mdEVT_TIMELINE_CLICK, TimelineClickEvent);

class TimelinePanel final : public wxPanel {
public:
    TimelinePanel(wxWindow* parent, int id);

    void SetDuration(double seconds);
    void SetSegments(const std::vector<EditSegment>& segments);
    void SetPendingStart(bool hasPending, double seconds);
    void SetPlayhead(double seconds);

private:
    void OnPaint(wxPaintEvent& event);
    void OnEraseBackground(wxEraseEvent& event);
    void OnLeftDown(wxMouseEvent& event);
    void OnMotion(wxMouseEvent& event);
    void OnLeave(wxMouseEvent& event);

    int TrackLeft() const;
    int TrackWidth() const;
    int TrackTop() const;
    int TrackHeight() const;
    double TimeAt(int x) const;
    int XAt(double seconds) const;

    double duration_{0.0};
    std::vector<EditSegment> segments_;
    bool hasPending_{false};
    double pendingStart_{0.0};
    double playhead_{0.0};
    bool hovering_{false};
    int hoverX_{0};
};

} // namespace md
