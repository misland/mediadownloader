#include "TimelinePanel.h"

#include "I18n.h"
#include "UiTheme.h"

#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/graphics.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace md {
namespace {

constexpr int kPaddingDip = 14;
constexpr int kTrackTopDip = 24;
constexpr int kTrackHeightDip = 28;
constexpr int kLabelAreaDip = 22;
constexpr int kMinWidthDip = 360;
constexpr int kMinHeightDip = kTrackTopDip + kTrackHeightDip + kLabelAreaDip + 6;

struct Painter {
    explicit Painter(wxWindow* window) : dc(window) {
        gc.reset(wxGraphicsContext::Create(dc));
    }
    wxAutoBufferedPaintDC dc;
    std::unique_ptr<wxGraphicsContext> gc;
};

// 让刻度数量落在 12 个以内，避免标签互相重叠。
double NiceTickStep(double duration) {
    static const double candidates[] = {1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600};
    for (const double step : candidates) {
        if (duration / step <= 12.0) {
            return step;
        }
    }
    return 3600.0;
}

wxString Label(double seconds) {
    return wxString::FromUTF8(FormatTimeLabel(seconds).c_str());
}

} // namespace

wxDEFINE_EVENT(mdEVT_TIMELINE_CLICK, TimelineClickEvent);

TimelinePanel::TimelinePanel(wxWindow* parent, int id)
    : wxPanel(parent, id, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE) {
    SetBackgroundColour(ui::WindowBg());
    SetMinSize(wxSize(FromDIP(kMinWidthDip), FromDIP(kMinHeightDip)));
    Bind(wxEVT_PAINT, &TimelinePanel::OnPaint, this);
    Bind(wxEVT_ERASE_BACKGROUND, &TimelinePanel::OnEraseBackground, this);
    Bind(wxEVT_LEFT_DOWN, &TimelinePanel::OnLeftDown, this);
    Bind(wxEVT_MOTION, &TimelinePanel::OnMotion, this);
    Bind(wxEVT_LEAVE_WINDOW, &TimelinePanel::OnLeave, this);
}

void TimelinePanel::SetDuration(double seconds) {
    duration_ = std::max(0.0, seconds);
    playhead_ = std::clamp(playhead_, 0.0, duration_);
    Refresh();
}

void TimelinePanel::SetSegments(const std::vector<EditSegment>& segments) {
    segments_ = segments;
    Refresh();
}

void TimelinePanel::SetPendingStart(bool hasPending, double seconds) {
    hasPending_ = hasPending;
    pendingStart_ = std::max(0.0, seconds);
    Refresh();
}

void TimelinePanel::SetPlayhead(double seconds) {
    const double clamped = std::clamp(seconds, 0.0, duration_);
    if (std::abs(clamped - playhead_) < 0.001) {
        return;
    }
    playhead_ = clamped;
    Refresh();
}

int TimelinePanel::TrackLeft() const {
    return FromDIP(kPaddingDip);
}

int TimelinePanel::TrackWidth() const {
    return std::max(1, GetClientSize().x - FromDIP(kPaddingDip) * 2);
}

int TimelinePanel::TrackTop() const {
    return FromDIP(kTrackTopDip);
}

int TimelinePanel::TrackHeight() const {
    return FromDIP(kTrackHeightDip);
}

double TimelinePanel::TimeAt(int x) const {
    if (duration_ <= 0.0) {
        return 0.0;
    }
    const double ratio = static_cast<double>(x - TrackLeft()) / static_cast<double>(TrackWidth());
    return std::clamp(ratio, 0.0, 1.0) * duration_;
}

int TimelinePanel::XAt(double seconds) const {
    if (duration_ <= 0.0) {
        return TrackLeft();
    }
    const double ratio = std::clamp(seconds / duration_, 0.0, 1.0);
    return TrackLeft() + static_cast<int>(std::lround(ratio * static_cast<double>(TrackWidth())));
}

void TimelinePanel::OnEraseBackground(wxEraseEvent&) {
}

void TimelinePanel::OnPaint(wxPaintEvent&) {
    Painter painter(this);
    wxGraphicsContext* gc = painter.gc.get();
    const wxSize size = GetClientSize();
    if (gc == nullptr || size.x <= 0 || size.y <= 0) {
        return;
    }

    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(wxBrush(ui::WindowBg()));
    gc->DrawRectangle(0, 0, size.x, size.y);

    const int left = TrackLeft();
    const int width = TrackWidth();
    const int top = TrackTop();
    const int height = TrackHeight();

    // 轨道
    gc->SetBrush(wxBrush(ui::Track()));
    gc->DrawRoundedRectangle(left, top, width, height, height / 2.0);

    if (duration_ <= 0.0) {
        gc->SetFont(ui::SmallFont(), ui::TextSecondary());
        const wxString text = I18n::Text("无法读取视频时长");
        double textWidth = 0;
        double textHeight = 0;
        gc->GetTextExtent(text, &textWidth, &textHeight);
        gc->DrawText(text, left + (width - textWidth) / 2.0, top + (height - textHeight) / 2.0);
        return;
    }

    // 已选片段
    const int inset = FromDIP(4);
    for (const auto& segment : segments_) {
        const int x1 = XAt(segment.start);
        const int x2 = XAt(segment.end);
        if (x2 - x1 < 2) {
            continue;
        }
        gc->SetBrush(wxBrush(ui::PrimaryStart()));
        gc->DrawRoundedRectangle(x1, top + inset, x2 - x1, height - inset * 2, FromDIP(5));
    }

    // 待定起点：竖线 + 顶部小三角
    if (hasPending_) {
        const int x = XAt(pendingStart_);
        gc->SetPen(wxPen(ui::AccentStrong(), FromDIP(2)));
        gc->StrokeLine(x, top - FromDIP(6), x, top + height + FromDIP(2));
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(ui::AccentStrong()));
        const double triangle = FromDIP(6);
        gc->DrawRectangle(x - triangle / 2.0, top - FromDIP(6), triangle, triangle);
    }

    // 播放头
    {
        const int x = XAt(playhead_);
        gc->SetPen(wxPen(ui::TextPrimary(), FromDIP(2)));
        gc->StrokeLine(x, top - FromDIP(3), x, top + height + FromDIP(3));
    }

    // 刻度与时间标签
    const double step = NiceTickStep(duration_);
    const int labelTop = top + height + FromDIP(6);
    gc->SetFont(ui::SmallFont(), ui::TextSecondary());
    for (double tick = 0.0; tick <= duration_ + 0.001; tick += step) {
        const int x = XAt(tick);
        gc->SetPen(wxPen(ui::FieldBorder(), 1));
        gc->StrokeLine(x, top + height, x, top + height + FromDIP(4));
        const wxString text = Label(tick);
        double textWidth = 0;
        double textHeight = 0;
        gc->GetTextExtent(text, &textWidth, &textHeight);
        const double minX = static_cast<double>(left);
        const double maxX = std::max(minX, static_cast<double>(left + width) - textWidth);
        const double textX = std::clamp(x - textWidth / 2.0, minX, maxX);
        gc->DrawText(text, textX, labelTop);
    }

    // 悬停位置与时间
    if (hovering_) {
        const int x = std::clamp(hoverX_, left, left + width);
        gc->SetPen(wxPen(ui::TextSecondary(), 1));
        gc->StrokeLine(x, top, x, top + height);
        const wxString text = Label(TimeAt(x));
        gc->SetFont(ui::SmallFont(), ui::TextPrimary());
        double textWidth = 0;
        double textHeight = 0;
        gc->GetTextExtent(text, &textWidth, &textHeight);
        const double maxX = std::max(0.0, static_cast<double>(size.x) - textWidth);
        const double textX = std::clamp(x - textWidth / 2.0, 0.0, maxX);
        gc->DrawText(text, textX, std::max(0.0, top - textHeight - FromDIP(2)));
    }
}

void TimelinePanel::OnLeftDown(wxMouseEvent& event) {
    if (duration_ <= 0.0) {
        event.Skip();
        return;
    }
    TimelineClickEvent click(mdEVT_TIMELINE_CLICK, GetId(), TimeAt(event.GetX()));
    click.SetEventObject(this);
    if (!ProcessWindowEvent(click) && GetParent() != nullptr) {
        GetParent()->ProcessWindowEvent(click);
    }
    event.Skip();
}

void TimelinePanel::OnMotion(wxMouseEvent& event) {
    if (!hovering_ || hoverX_ != event.GetX()) {
        hovering_ = true;
        hoverX_ = event.GetX();
        Refresh();
    }
    event.Skip();
}

void TimelinePanel::OnLeave(wxMouseEvent& event) {
    if (hovering_) {
        hovering_ = false;
        Refresh();
    }
    event.Skip();
}

} // namespace md
