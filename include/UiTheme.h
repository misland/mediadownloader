#pragma once

// 界面主题（方案 A · 晴空蓝）：自绘的扁平按钮、圆角输入框、卡片与任务列表。
// 只改变外观，不改变任何交互逻辑。

#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/scrolwin.h>
#include <wx/textctrl.h>

#include <vector>

namespace md::ui {

// ---- 配色 ----
wxColour WindowBg();        // #FFFFFF
wxColour CardBorder();      // #E3ECFB
wxColour FieldBg();         // #F6F9FF
wxColour FieldBorder();     // #D8E4FA
wxColour Accent();          // #2563EB
wxColour AccentStrong();    // #1D4ED8
wxColour PrimaryStart();    // #3B82F6
wxColour PrimaryEnd();      // #22D3EE
wxColour GhostBg();         // #EEF4FF
wxColour GhostBorder();     // #D5E3FD
wxColour HeaderBg();        // #F3F8FF
wxColour HeaderFg();        // #5B7AA8
wxColour RowHover();        // #F7FAFF
wxColour RowNew();          // #F2F8FF
wxColour RowSelected();     // #E6F0FF
wxColour Track();           // #E8F0FE
wxColour TextPrimary();     // #111827
wxColour TextSecondary();   // #64748B
wxColour Fail();            // #E5484D
wxColour StatusBg();        // #F3F8FF
wxColour StatusFg();        // #6B7F9E

// ---- 字体 ----
wxFont BodyFont();
wxFont BoldFont();
wxFont SmallFont();
wxFont HeaderFont();

enum class ButtonKind { Primary, Ghost };

// 扁平圆角按钮：主按钮为蓝→青渐变，次要按钮为浅蓝底 + 蓝色文字。
class ThemedButton final : public wxControl {
public:
    ThemedButton(wxWindow* parent, int id, const wxString& label, ButtonKind kind);

    void SetLabel(const wxString& label) override;
    wxString GetLabel() const override { return label_; }
    bool Enable(bool enable = true) override;
    void SetDefault(bool isDefault = true);
    void SetCompact(bool compact);
    // 以编程方式触发一次点击（对话框的回车/快捷键用）。
    void Click();

private:
    wxSize DoGetBestSize() const override;
    void OnPaint(wxPaintEvent& event);
    void OnLeftDown(wxMouseEvent& event);
    void OnLeftUp(wxMouseEvent& event);
    void OnEnterWindow(wxMouseEvent& event);
    void OnLeaveWindow(wxMouseEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnSetFocus(wxFocusEvent& event);
    void OnKillFocus(wxFocusEvent& event);
    void EmitClick();

    wxString label_;
    ButtonKind kind_;
    bool hover_{false};
    bool pressed_{false};
    bool isDefault_{false};
    bool compact_{false};
};

// 白色圆角卡片：圆角 14px、1px 描边、极淡投影。
class CardPanel final : public wxPanel {
public:
    explicit CardPanel(wxWindow* parent, int id = wxID_ANY);

private:
    void OnPaint(wxPaintEvent& event);
    void OnEraseBackground(wxEraseEvent& event);
};

// 圆角输入框：内部是原生 wxTextCtrl，外层负责圆角底色、描边与焦点光圈。
class FieldPanel final : public wxPanel {
public:
    FieldPanel(wxWindow* parent, int id, long textStyle = 0);

    wxTextCtrl* GetTextCtrl() const { return text_; }
    void SetHint(const wxString& hint) { text_->SetHint(hint); }

private:
    void OnPaint(wxPaintEvent& event);
    void OnEraseBackground(wxEraseEvent& event);
    void OnFocus(wxFocusEvent& event);
    void OnKillFocus(wxFocusEvent& event);

    wxTextCtrl* text_{nullptr};
    bool focused_{false};
};

// 主题化列表：自绘表头与行，支持单选、悬停、最新行底色与进度条列。
// 只实现 MainFrame / ProbeDialog 用到的 wxListCtrl 接口子集。
class ThemedList final : public wxScrolledWindow {
public:
    ThemedList(wxWindow* parent, int id);

    long InsertColumn(long index, const wxString& title, int format, int width);
    void SetColumn(long index, const wxListItem& item);
    int GetColumnWidth(long index) const;
    void SetColumnWidth(long index, int width);
    long InsertItem(long index, const wxString& text);
    void SetItem(long row, long col, const wxString& text);
    void SetItemTextColour(long row, const wxColour& colour);
    void SetItemState(long row, long state, long mask);
    long GetNextItem(long start, int geometry, int state) const;
    long GetItemCount() const { return static_cast<long>(rows_.size()); }
    void EnsureVisible(long row);
    void Clear();

    // 进度条列：文本形如 "42.0%" / "100%" 时绘制进度条。
    void SetProgressColumn(long column) { progressColumn_ = column; }
    // 最新一行（索引 0）使用浅蓝底色。
    void SetNewestRowHighlight(bool enabled) { highlightNewest_ = enabled; }

private:
    struct Column {
        wxString title;
        int width{100};
    };
    struct Row {
        std::vector<wxString> cells;
        wxColour colour;
    };

    void OnPaint(wxPaintEvent& event);
    void OnEraseBackground(wxEraseEvent& event);
    void OnLeftDown(wxMouseEvent& event);
    void OnLeftDClick(wxMouseEvent& event);
    void OnMotion(wxMouseEvent& event);
    void OnLeave(wxMouseEvent& event);
    void OnKeyDown(wxKeyEvent& event);
    void OnSize(wxSizeEvent& event);
    void UpdateVirtualSize();
    int HeaderHeight() const;
    int RowHeight() const;
    long RowAt(int y) const;
    void Select(long row, bool notify);
    void EmitListEvent(wxEventType type, long row);
    static double ParsePercent(const wxString& text, bool* found);

    std::vector<Column> columns_;
    std::vector<Row> rows_;
    std::vector<bool> selected_;
    long progressColumn_{-1};
    bool highlightNewest_{true};
    long hoverRow_{-1};
};

} // namespace md::ui
