#include "UiTheme.h"

#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/dcmemory.h>
#include <wx/graphics.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace md::ui {
namespace {

wxColour Rgb(int r, int g, int b) {
    return wxColour(r, g, b);
}

wxColour Mix(const wxColour& from, const wxColour& to, double ratio) {
    const auto blend = [ratio](int a, int b) {
        return static_cast<int>(std::lround(a + (b - a) * ratio));
    };
    return wxColour(blend(from.Red(), to.Red()), blend(from.Green(), to.Green()),
                    blend(from.Blue(), to.Blue()));
}

wxFont MakeFont(double pointSize, bool bold) {
    wxFont font = wxFontInfo(pointSize).Family(wxFONTFAMILY_SWISS).Bold(bold);
#ifdef _WIN32
    font.SetFaceName("Microsoft YaHei UI");
#endif
    // 非 Windows 平台保留系统默认无衬线字体（中文显示取决于系统是否装了 CJK 字体）。
    return font;
}

wxString Ellipsize(const wxFont& font, const wxString& text, int maxWidth) {
    if (maxWidth <= 0) {
        return wxString();
    }
    wxMemoryDC dc;
    dc.SetFont(font);
    wxCoord width = 0;
    wxCoord height = 0;
    dc.GetTextExtent(text, &width, &height);
    if (width <= maxWidth) {
        return text;
    }
    const wxString dots = "...";
    wxCoord dotsWidth = 0;
    wxCoord dotsHeight = 0;
    dc.GetTextExtent(dots, &dotsWidth, &dotsHeight);
    if (dotsWidth > maxWidth) {
        return wxString();
    }
    wxString result = text;
    while (!result.empty()) {
        result.RemoveLast();
        dc.GetTextExtent(result + dots, &width, &height);
        if (width <= maxWidth) {
            break;
        }
    }
    return result + dots;
}

// 画布：双缓冲 DC + 图形上下文（抗锯齿、渐变）。
struct Painter {
    explicit Painter(wxWindow* window) : dc(window) {
        gc.reset(wxGraphicsContext::Create(dc));
    }
    wxAutoBufferedPaintDC dc;
    std::unique_ptr<wxGraphicsContext> gc;
};

wxColour ParentBackground(wxWindow* window) {
    if (window != nullptr && window->GetParent() != nullptr) {
        const wxColour colour = window->GetParent()->GetBackgroundColour();
        if (colour.IsOk()) {
            return colour;
        }
    }
    return WindowBg();
}

} // namespace

// ---- 配色 ----
wxColour WindowBg() { return Rgb(0xFF, 0xFF, 0xFF); }
wxColour CardBorder() { return Rgb(0xE3, 0xEC, 0xFB); }
wxColour FieldBg() { return Rgb(0xF6, 0xF9, 0xFF); }
wxColour FieldBorder() { return Rgb(0xD8, 0xE4, 0xFA); }
wxColour Accent() { return Rgb(0x25, 0x63, 0xEB); }
wxColour AccentStrong() { return Rgb(0x1D, 0x4E, 0xD8); }
wxColour PrimaryStart() { return Rgb(0x3B, 0x82, 0xF6); }
wxColour PrimaryEnd() { return Rgb(0x22, 0xD3, 0xEE); }
wxColour GhostBg() { return Rgb(0xEE, 0xF4, 0xFF); }
wxColour GhostBorder() { return Rgb(0xD5, 0xE3, 0xFD); }
wxColour HeaderBg() { return Rgb(0xF3, 0xF8, 0xFF); }
wxColour HeaderFg() { return Rgb(0x5B, 0x7A, 0xA8); }
wxColour RowHover() { return Rgb(0xF7, 0xFA, 0xFF); }
wxColour RowNew() { return Rgb(0xF2, 0xF8, 0xFF); }
wxColour RowSelected() { return Rgb(0xE6, 0xF0, 0xFF); }
wxColour Track() { return Rgb(0xE8, 0xF0, 0xFE); }
wxColour TextPrimary() { return Rgb(0x11, 0x18, 0x27); }
wxColour TextSecondary() { return Rgb(0x64, 0x74, 0x8B); }
wxColour Fail() { return Rgb(0xE5, 0x48, 0x4D); }
wxColour StatusBg() { return Rgb(0xF3, 0xF8, 0xFF); }
wxColour StatusFg() { return Rgb(0x6B, 0x7F, 0x9E); }

// ---- 字体 ----
wxFont BodyFont() {
    static const wxFont font = MakeFont(9.0, false);
    return font;
}

wxFont BoldFont() {
    static const wxFont font = MakeFont(9.0, true);
    return font;
}

wxFont SmallFont() {
    static const wxFont font = MakeFont(8.5, false);
    return font;
}

wxFont HeaderFont() {
    static const wxFont font = MakeFont(8.5, true);
    return font;
}

// ================= ThemedButton =================

ThemedButton::ThemedButton(wxWindow* parent, int id, const wxString& label, ButtonKind kind)
    : wxControl(parent, id, wxDefaultPosition, wxDefaultSize, wxWANTS_CHARS | wxBORDER_NONE),
      label_(label),
      kind_(kind) {
    SetFont(BoldFont());
    SetCursor(wxCursor(wxCURSOR_HAND));
    // 让无障碍工具与自动化能读到按钮名称。
    wxControl::SetLabel(label);
    Bind(wxEVT_PAINT, &ThemedButton::OnPaint, this);
    Bind(wxEVT_LEFT_DOWN, &ThemedButton::OnLeftDown, this);
    Bind(wxEVT_LEFT_UP, &ThemedButton::OnLeftUp, this);
    Bind(wxEVT_ENTER_WINDOW, &ThemedButton::OnEnterWindow, this);
    Bind(wxEVT_LEAVE_WINDOW, &ThemedButton::OnLeaveWindow, this);
    Bind(wxEVT_KEY_DOWN, &ThemedButton::OnKeyDown, this);
    Bind(wxEVT_SET_FOCUS, &ThemedButton::OnSetFocus, this);
    Bind(wxEVT_KILL_FOCUS, &ThemedButton::OnKillFocus, this);
    Bind(wxEVT_MOUSE_CAPTURE_LOST, [this](wxMouseCaptureLostEvent& event) {
        pressed_ = false;
        Refresh();
        event.Skip();
    });
}

void ThemedButton::SetLabel(const wxString& label) {
    label_ = label;
    wxControl::SetLabel(label);
    InvalidateBestSize();
    Refresh();
}

bool ThemedButton::Enable(bool enable) {
    const bool result = wxControl::Enable(enable);
    if (!enable) {
        hover_ = false;
        pressed_ = false;
    }
    SetCursor(wxCursor(enable ? wxCURSOR_HAND : wxCURSOR_ARROW));
    Refresh();
    return result;
}

void ThemedButton::SetDefault(bool isDefault) {
    isDefault_ = isDefault;
    Refresh();
}

void ThemedButton::SetCompact(bool compact) {
    compact_ = compact;
    InvalidateBestSize();
    Refresh();
}

void ThemedButton::Click() {
    if (IsEnabled()) {
        EmitClick();
    }
}

wxSize ThemedButton::DoGetBestSize() const {
    wxMemoryDC dc;
    dc.SetFont(BoldFont());
    wxCoord width = 0;
    wxCoord height = 0;
    dc.GetTextExtent(label_, &width, &height);
    const int padding = FromDIP(compact_ ? 14 : 18);
    return wxSize(width + padding * 2, FromDIP(compact_ ? 32 : 36));
}

void ThemedButton::OnPaint(wxPaintEvent&) {
    Painter painter(this);
    wxGraphicsContext* gc = painter.gc.get();
    const wxSize size = GetClientSize();
    if (gc == nullptr || size.x <= 0 || size.y <= 0) {
        return;
    }

    const double radius = FromDIP(10);
    const bool enabled = IsEnabled();

    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(wxBrush(ParentBackground(this)));
    gc->DrawRectangle(0, 0, size.x, size.y);

    wxColour foreground = TextPrimary();
    if (kind_ == ButtonKind::Primary) {
        wxColour start = PrimaryStart();
        wxColour end = PrimaryEnd();
        if (!enabled) {
            start = Rgb(0xC6, 0xD5, 0xEF);
            end = Rgb(0xCE, 0xE2, 0xEE);
        } else if (pressed_) {
            start = Mix(start, *wxBLACK, 0.10);
            end = Mix(end, *wxBLACK, 0.10);
        } else if (hover_) {
            start = Mix(start, *wxWHITE, 0.12);
            end = Mix(end, *wxWHITE, 0.12);
        }
        gc->SetBrush(gc->CreateLinearGradientBrush(0, 0, size.x, 0, start, end));
        gc->DrawRoundedRectangle(0, 0, size.x, size.y, radius);
        foreground = *wxWHITE;
    } else {
        wxColour background = GhostBg();
        wxColour border = GhostBorder();
        foreground = Accent();
        if (!enabled) {
            background = Rgb(0xF4, 0xF6, 0xFA);
            border = Rgb(0xE7, 0xEB, 0xF3);
            foreground = Rgb(0xA9, 0xB4, 0xC8);
        } else if (pressed_) {
            background = Rgb(0xD8, 0xE6, 0xFF);
        } else if (hover_) {
            background = Rgb(0xE4, 0xEE, 0xFF);
        }
        gc->SetBrush(wxBrush(background));
        gc->SetPen(wxPen(border, 1));
        gc->DrawRoundedRectangle(0.5, 0.5, size.x - 1, size.y - 1, radius);
    }

    if (isDefault_ && enabled) {
        gc->SetBrush(*wxTRANSPARENT_BRUSH);
        gc->SetPen(wxPen(Accent(), FromDIP(2)));
        gc->DrawRoundedRectangle(1, 1, size.x - 2, size.y - 2, radius);
    }

    gc->SetFont(BoldFont(), foreground);
    double textWidth = 0;
    double textHeight = 0;
    double descent = 0;
    double leading = 0;
    gc->GetTextExtent(label_, &textWidth, &textHeight, &descent, &leading);
    gc->DrawText(label_, (size.x - textWidth) / 2.0, (size.y - textHeight) / 2.0);
}

void ThemedButton::OnLeftDown(wxMouseEvent& event) {
    if (!IsEnabled()) {
        return;
    }
    pressed_ = true;
    if (!HasCapture()) {
        CaptureMouse();
    }
    SetFocus();
    Refresh();
    event.Skip();
}

void ThemedButton::OnLeftUp(wxMouseEvent& event) {
    if (!pressed_) {
        event.Skip();
        return;
    }
    pressed_ = false;
    if (HasCapture()) {
        ReleaseMouse();
    }
    const wxPoint position = event.GetPosition();
    if (IsEnabled() && wxRect(GetClientSize()).Contains(position)) {
        EmitClick();
    }
    Refresh();
    event.Skip();
}

void ThemedButton::OnEnterWindow(wxMouseEvent& event) {
    hover_ = true;
    Refresh();
    event.Skip();
}

void ThemedButton::OnLeaveWindow(wxMouseEvent& event) {
    hover_ = false;
    Refresh();
    event.Skip();
}

void ThemedButton::OnKeyDown(wxKeyEvent& event) {
    const int code = event.GetKeyCode();
    if (code == WXK_RETURN || code == WXK_NUMPAD_ENTER || code == WXK_SPACE) {
        if (IsEnabled()) {
            EmitClick();
        }
        return;
    }
    event.Skip();
}

void ThemedButton::OnSetFocus(wxFocusEvent& event) {
    Refresh();
    event.Skip();
}

void ThemedButton::OnKillFocus(wxFocusEvent& event) {
    Refresh();
    event.Skip();
}

void ThemedButton::EmitClick() {
    wxCommandEvent event(wxEVT_BUTTON, GetId());
    event.SetEventObject(this);
    if (!ProcessWindowEvent(event) && GetParent() != nullptr) {
        GetParent()->ProcessWindowEvent(event);
    }
}

// ================= CardPanel =================

CardPanel::CardPanel(wxWindow* parent, int id) : wxPanel(parent, id) {
    SetBackgroundColour(WindowBg());
    Bind(wxEVT_PAINT, &CardPanel::OnPaint, this);
    Bind(wxEVT_ERASE_BACKGROUND, &CardPanel::OnEraseBackground, this);
}

void CardPanel::OnEraseBackground(wxEraseEvent&) {
    // 由 OnPaint 统一绘制，避免闪烁。
}

void CardPanel::OnPaint(wxPaintEvent&) {
    Painter painter(this);
    wxGraphicsContext* gc = painter.gc.get();
    const wxSize size = GetClientSize();
    if (gc == nullptr || size.x <= 0 || size.y <= 0) {
        return;
    }
    const double radius = FromDIP(14);

    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(wxBrush(ParentBackground(this)));
    gc->DrawRectangle(0, 0, size.x, size.y);

    // 极淡的投影：向下偏移 2px 的浅蓝色圆角矩形。
    gc->SetBrush(wxBrush(Rgb(0xEC, 0xF2, 0xFD)));
    gc->DrawRoundedRectangle(0, 2, size.x, size.y - 2, radius);

    gc->SetBrush(wxBrush(WindowBg()));
    gc->SetPen(wxPen(CardBorder(), 1));
    gc->DrawRoundedRectangle(0.5, 0.5, size.x - 1, size.y - 3, radius);
}

// ================= FieldPanel =================

FieldPanel::FieldPanel(wxWindow* parent, int id, long textStyle) : wxPanel(parent, id) {
    SetBackgroundColour(WindowBg());
    text_ = new wxTextCtrl(this, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                           wxBORDER_NONE | textStyle);
    text_->SetBackgroundColour(FieldBg());
    text_->SetForegroundColour(TextPrimary());
    text_->SetFont(BodyFont());

    auto* sizer = new wxBoxSizer(wxHORIZONTAL);
    sizer->Add(text_, 1, wxALIGN_CENTER_VERTICAL | wxLEFT | wxRIGHT, FromDIP(10));
    SetSizer(sizer);
    SetMinSize(wxSize(FromDIP(120), FromDIP(36)));

    Bind(wxEVT_PAINT, &FieldPanel::OnPaint, this);
    Bind(wxEVT_ERASE_BACKGROUND, &FieldPanel::OnEraseBackground, this);
    text_->Bind(wxEVT_SET_FOCUS, &FieldPanel::OnFocus, this);
    text_->Bind(wxEVT_KILL_FOCUS, &FieldPanel::OnKillFocus, this);
}

void FieldPanel::OnEraseBackground(wxEraseEvent&) {
}

void FieldPanel::OnPaint(wxPaintEvent&) {
    Painter painter(this);
    wxGraphicsContext* gc = painter.gc.get();
    const wxSize size = GetClientSize();
    if (gc == nullptr || size.x <= 0 || size.y <= 0) {
        return;
    }
    const double radius = FromDIP(10);

    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(wxBrush(ParentBackground(this)));
    gc->DrawRectangle(0, 0, size.x, size.y);

    if (focused_) {
        gc->SetBrush(wxBrush(Rgb(0xDC, 0xE8, 0xFE)));
        gc->DrawRoundedRectangle(-1, -1, size.x + 2, size.y + 2, radius + 1);
    }

    gc->SetBrush(wxBrush(FieldBg()));
    gc->SetPen(wxPen(focused_ ? Accent() : FieldBorder(), 1));
    gc->DrawRoundedRectangle(0.5, 0.5, size.x - 1, size.y - 1, radius);
}

void FieldPanel::OnFocus(wxFocusEvent& event) {
    focused_ = true;
    Refresh();
    event.Skip();
}

void FieldPanel::OnKillFocus(wxFocusEvent& event) {
    focused_ = false;
    Refresh();
    event.Skip();
}

// ================= ThemedList =================

ThemedList::ThemedList(wxWindow* parent, int id)
    : wxScrolledWindow(parent, id, wxDefaultPosition, wxDefaultSize, wxWANTS_CHARS | wxVSCROLL) {
    SetBackgroundColour(WindowBg());
    SetScrollRate(0, 1);
    Bind(wxEVT_PAINT, &ThemedList::OnPaint, this);
    Bind(wxEVT_ERASE_BACKGROUND, &ThemedList::OnEraseBackground, this);
    Bind(wxEVT_LEFT_DOWN, &ThemedList::OnLeftDown, this);
    Bind(wxEVT_LEFT_DCLICK, &ThemedList::OnLeftDClick, this);
    Bind(wxEVT_MOTION, &ThemedList::OnMotion, this);
    Bind(wxEVT_LEAVE_WINDOW, &ThemedList::OnLeave, this);
    Bind(wxEVT_KEY_DOWN, &ThemedList::OnKeyDown, this);
    Bind(wxEVT_SIZE, &ThemedList::OnSize, this);
}

int ThemedList::HeaderHeight() const {
    return FromDIP(36);
}

int ThemedList::RowHeight() const {
    return FromDIP(38);
}

long ThemedList::InsertColumn(long index, const wxString& title, int format, int width) {
    (void)format;
    Column column;
    column.title = title;
    column.width = width;
    if (index < 0 || index > static_cast<long>(columns_.size())) {
        index = static_cast<long>(columns_.size());
    }
    columns_.insert(columns_.begin() + index, column);
    for (auto& row : rows_) {
        row.cells.resize(columns_.size());
    }
    Refresh();
    return index;
}

void ThemedList::SetColumn(long index, const wxListItem& item) {
    if (index < 0 || index >= static_cast<long>(columns_.size())) {
        return;
    }
    columns_[static_cast<size_t>(index)].title = item.GetText();
    Refresh();
}

int ThemedList::GetColumnWidth(long index) const {
    if (index < 0 || index >= static_cast<long>(columns_.size())) {
        return 0;
    }
    return columns_[static_cast<size_t>(index)].width;
}

void ThemedList::SetColumnWidth(long index, int width) {
    if (index < 0 || index >= static_cast<long>(columns_.size())) {
        return;
    }
    columns_[static_cast<size_t>(index)].width = width;
    Refresh();
}

long ThemedList::InsertItem(long index, const wxString& text) {
    Row row;
    row.cells.assign(columns_.size(), wxString());
    if (!row.cells.empty()) {
        row.cells[0] = text;
    }
    if (index < 0 || index > static_cast<long>(rows_.size())) {
        index = static_cast<long>(rows_.size());
    }
    rows_.insert(rows_.begin() + index, row);
    selected_.insert(selected_.begin() + index, false);
    if (hoverRow_ >= index) {
        ++hoverRow_;
    }
    UpdateVirtualSize();
    Refresh();
    return index;
}

void ThemedList::SetItem(long row, long col, const wxString& text) {
    if (row < 0 || row >= static_cast<long>(rows_.size()) || col < 0) {
        return;
    }
    auto& cells = rows_[static_cast<size_t>(row)].cells;
    if (static_cast<size_t>(col) >= cells.size()) {
        cells.resize(static_cast<size_t>(col) + 1);
    }
    cells[static_cast<size_t>(col)] = text;
    Refresh();
}

void ThemedList::SetItemTextColour(long row, const wxColour& colour) {
    if (row < 0 || row >= static_cast<long>(rows_.size())) {
        return;
    }
    rows_[static_cast<size_t>(row)].colour = colour;
    Refresh();
}

void ThemedList::SetItemState(long row, long state, long mask) {
    if (row < 0 || row >= static_cast<long>(rows_.size())) {
        return;
    }
    if ((mask & wxLIST_STATE_SELECTED) == 0) {
        return;
    }
    const bool wanted = (state & wxLIST_STATE_SELECTED) != 0;
    if (wanted) {
        std::fill(selected_.begin(), selected_.end(), false);
        selected_[static_cast<size_t>(row)] = true;
    } else {
        selected_[static_cast<size_t>(row)] = false;
    }
    Refresh();
}

long ThemedList::GetNextItem(long start, int geometry, int state) const {
    (void)geometry;
    if ((state & wxLIST_STATE_SELECTED) == 0) {
        return -1;
    }
    for (long row = start + 1; row < static_cast<long>(rows_.size()); ++row) {
        if (selected_[static_cast<size_t>(row)]) {
            return row;
        }
    }
    return -1;
}

void ThemedList::EnsureVisible(long row) {
    if (row < 0 || row >= static_cast<long>(rows_.size())) {
        return;
    }
    const int header = HeaderHeight();
    const int rowHeight = RowHeight();
    const int contentTop = header + static_cast<int>(row) * rowHeight;
    const int viewTop = GetViewStart().y;
    const int viewHeight = GetClientSize().y;
    int target = viewTop;
    if (contentTop < viewTop + header) {
        target = contentTop - header;
    } else if (contentTop + rowHeight > viewTop + viewHeight) {
        target = contentTop + rowHeight - viewHeight;
    } else {
        return;
    }
    target = std::max(0, target);
    SetScrollPos(wxVERTICAL, target, true);
    Refresh();
}

void ThemedList::Clear() {
    rows_.clear();
    selected_.clear();
    hoverRow_ = -1;
    UpdateVirtualSize();
    Refresh();
}

void ThemedList::UpdateVirtualSize() {
    const int total = HeaderHeight() + static_cast<int>(rows_.size()) * RowHeight();
    SetVirtualSize(GetClientSize().x, total);
}

long ThemedList::RowAt(int y) const {
    const int header = HeaderHeight();
    if (y < header) {
        return -1;
    }
    const int contentY = y + GetViewStart().y - header;
    const long row = contentY / RowHeight();
    if (row < 0 || row >= static_cast<long>(rows_.size())) {
        return -1;
    }
    return row;
}

void ThemedList::Select(long row, bool notify) {
    long previous = -1;
    for (long index = 0; index < static_cast<long>(selected_.size()); ++index) {
        if (selected_[static_cast<size_t>(index)]) {
            previous = index;
            break;
        }
    }
    if (previous == row) {
        return;
    }
    if (previous >= 0) {
        selected_[static_cast<size_t>(previous)] = false;
        if (notify) {
            EmitListEvent(wxEVT_LIST_ITEM_DESELECTED, previous);
        }
    }
    if (row >= 0 && row < static_cast<long>(rows_.size())) {
        selected_[static_cast<size_t>(row)] = true;
        if (notify) {
            EmitListEvent(wxEVT_LIST_ITEM_SELECTED, row);
        }
    }
    Refresh();
}

void ThemedList::EmitListEvent(wxEventType type, long row) {
    wxListEvent event(type);
    event.m_itemIndex = row;
    event.SetEventObject(this);
    if (!ProcessWindowEvent(event) && GetParent() != nullptr) {
        GetParent()->ProcessWindowEvent(event);
    }
}

double ThemedList::ParsePercent(const wxString& text, bool* found) {
    *found = false;
    const int position = text.Find('%');
    if (position <= 0) {
        return 0.0;
    }
    double value = 0.0;
    if (!text.Left(position).ToDouble(&value)) {
        return 0.0;
    }
    *found = true;
    return std::clamp(value, 0.0, 100.0);
}

void ThemedList::OnEraseBackground(wxEraseEvent&) {
}

void ThemedList::OnSize(wxSizeEvent& event) {
    UpdateVirtualSize();
    Refresh();
    event.Skip();
}

void ThemedList::OnLeftDown(wxMouseEvent& event) {
    SetFocus();
    Select(RowAt(event.GetY()), true);
    event.Skip();
}

void ThemedList::OnLeftDClick(wxMouseEvent& event) {
    SetFocus();
    const long row = RowAt(event.GetY());
    if (row >= 0) {
        Select(row, true);
        EmitListEvent(wxEVT_LIST_ITEM_ACTIVATED, row);
    }
    event.Skip();
}

void ThemedList::OnMotion(wxMouseEvent& event) {
    const long row = RowAt(event.GetY());
    if (row != hoverRow_) {
        hoverRow_ = row;
        Refresh();
    }
    event.Skip();
}

void ThemedList::OnLeave(wxMouseEvent& event) {
    if (hoverRow_ != -1) {
        hoverRow_ = -1;
        Refresh();
    }
    event.Skip();
}

void ThemedList::OnKeyDown(wxKeyEvent& event) {
    const long count = static_cast<long>(rows_.size());
    if (count == 0) {
        event.Skip();
        return;
    }
    long current = GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    const int page = std::max(1, (GetClientSize().y - HeaderHeight()) / RowHeight() - 1);
    long target = current;
    switch (event.GetKeyCode()) {
    case WXK_UP:
        target = current <= 0 ? 0 : current - 1;
        break;
    case WXK_DOWN:
        target = current < 0 ? 0 : std::min(count - 1, current + 1);
        break;
    case WXK_HOME:
        target = 0;
        break;
    case WXK_END:
        target = count - 1;
        break;
    case WXK_PAGEUP:
        target = current <= 0 ? 0 : std::max(0L, current - page);
        break;
    case WXK_PAGEDOWN:
        target = current < 0 ? 0 : std::min(count - 1, current + page);
        break;
    default:
        event.Skip();
        return;
    }
    Select(target, true);
    EnsureVisible(target);
}

void ThemedList::OnPaint(wxPaintEvent&) {
    Painter painter(this);
    wxGraphicsContext* gc = painter.gc.get();
    const wxSize size = GetClientSize();
    if (gc == nullptr || size.x <= 0 || size.y <= 0) {
        return;
    }

    const int header = HeaderHeight();
    const int rowHeight = RowHeight();
    const int scrollY = GetViewStart().y;
    const int padding = FromDIP(12);

    gc->SetPen(*wxTRANSPARENT_PEN);
    gc->SetBrush(wxBrush(WindowBg()));
    gc->DrawRectangle(0, 0, size.x, size.y);

    // 表头
    gc->SetBrush(wxBrush(HeaderBg()));
    gc->DrawRectangle(0, 0, size.x, header);
    gc->SetPen(wxPen(CardBorder(), 1));
    gc->StrokeLine(0, header - 0.5, size.x, header - 0.5);
    gc->SetFont(HeaderFont(), HeaderFg());
    int x = 0;
    for (const auto& column : columns_) {
        if (x >= size.x) {
            break;
        }
        double textWidth = 0;
        double textHeight = 0;
        double descent = 0;
        double leading = 0;
        const wxString title = Ellipsize(HeaderFont(), column.title, column.width - padding * 2);
        gc->GetTextExtent(title, &textWidth, &textHeight, &descent, &leading);
        gc->DrawText(title, x + padding, (header - textHeight) / 2.0);
        x += column.width;
    }

    // 行
    gc->PushState();
    gc->Clip(wxRegion(wxRect(0, header, size.x, size.y - header)));
    const wxString empty;
    for (long rowIndex = 0; rowIndex < static_cast<long>(rows_.size()); ++rowIndex) {
        const int top = header + static_cast<int>(rowIndex) * rowHeight - scrollY;
        if (top + rowHeight < header) {
            continue;
        }
        if (top > size.y) {
            break;
        }
        const auto& row = rows_[static_cast<size_t>(rowIndex)];
        const bool selected = selected_[static_cast<size_t>(rowIndex)];

        wxColour background = WindowBg();
        if (selected) {
            background = RowSelected();
        } else if (highlightNewest_ && rowIndex == 0) {
            background = RowNew();
        } else if (rowIndex == hoverRow_) {
            background = RowHover();
        }
        gc->SetPen(*wxTRANSPARENT_PEN);
        gc->SetBrush(wxBrush(background));
        gc->DrawRectangle(0, top, size.x, rowHeight);
        if (selected) {
            gc->SetBrush(wxBrush(Accent()));
            gc->DrawRectangle(0, top, FromDIP(3), rowHeight);
        }
        gc->SetPen(wxPen(Rgb(0xEE, 0xF3, 0xFB), 1));
        gc->StrokeLine(0, top + rowHeight - 0.5, size.x, top + rowHeight - 0.5);

        const wxColour foreground = row.colour.IsOk() ? row.colour : TextPrimary();
        int cellX = 0;
        for (size_t columnIndex = 0; columnIndex < columns_.size(); ++columnIndex) {
            const int width = columns_[columnIndex].width;
            if (cellX >= size.x) {
                break;
            }
            const wxString& text = columnIndex < row.cells.size() ? row.cells[columnIndex] : empty;
            const int available = width - padding * 2;

            if (static_cast<long>(columnIndex) == progressColumn_) {
                bool found = false;
                const double percent = ParsePercent(text, &found);
                const int barWidth = std::min(FromDIP(80), std::max(FromDIP(40), available - FromDIP(64)));
                const int barHeight = FromDIP(7);
                const int barY = top + (rowHeight - barHeight) / 2;
                gc->SetPen(*wxTRANSPARENT_PEN);
                gc->SetBrush(wxBrush(Track()));
                gc->DrawRoundedRectangle(cellX + padding, barY, barWidth, barHeight, barHeight / 2.0);
                if (found && percent > 0.0) {
                    const double filled = std::max(static_cast<double>(barHeight),
                                                   barWidth * percent / 100.0);
                    gc->SetBrush(gc->CreateLinearGradientBrush(cellX + padding, 0,
                                                              cellX + padding + barWidth, 0,
                                                              PrimaryStart(), PrimaryEnd()));
                    gc->DrawRoundedRectangle(cellX + padding, barY, filled, barHeight, barHeight / 2.0);
                }
                gc->SetFont(BodyFont(), foreground);
                double textWidth = 0;
                double textHeight = 0;
                double descent = 0;
                double leading = 0;
                const wxString shown = Ellipsize(BodyFont(), text, std::max(0, available - barWidth - FromDIP(8)));
                gc->GetTextExtent(shown, &textWidth, &textHeight, &descent, &leading);
                gc->DrawText(shown, cellX + padding + barWidth + FromDIP(8), top + (rowHeight - textHeight) / 2.0);
            } else {
                const bool isName = columnIndex == 0;
                const wxFont font = isName ? BoldFont() : BodyFont();
                const wxString shown = Ellipsize(font, text, available);
                gc->SetFont(font, foreground);
                double textWidth = 0;
                double textHeight = 0;
                double descent = 0;
                double leading = 0;
                gc->GetTextExtent(shown, &textWidth, &textHeight, &descent, &leading);
                gc->DrawText(shown, cellX + padding, top + (rowHeight - textHeight) / 2.0);
            }
            cellX += width;
        }
    }
    gc->PopState();
}

} // namespace md::ui
