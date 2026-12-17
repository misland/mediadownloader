#include "ProbeDialog.h"

#include "I18n.h"

#include <wx/button.h>
#include <wx/msgdlg.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>

#include <algorithm>
#include <array>

namespace md {
namespace {

wxString Text(std::string_view value) {
    return I18n::Text(value);
}

wxString FromUtf8(const std::string& value) {
    return I18n::FromUtf8OrLocal(value);
}

wxString FormatBytes(std::int64_t bytes) {
    if (bytes <= 0) {
        return "-";
    }
    static const wchar_t* units[] = {L"B", L"KiB", L"MiB", L"GiB", L"TiB"};
    double value = static_cast<double>(bytes);
    size_t unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    return wxString::Format(unit == 0 ? L"%.0f %s" : L"%.2f %s", value, units[unit]);
}

wxString FormatDuration(double seconds) {
    if (seconds <= 0.0) {
        return "-";
    }
    const auto total = static_cast<long long>(seconds);
    const auto hours = total / 3600;
    const auto minutes = (total % 3600) / 60;
    const auto secs = total % 60;
    if (hours > 0) {
        return wxString::Format("%lld:%02lld:%02lld", hours, minutes, secs);
    }
    return wxString::Format("%02lld:%02lld", minutes, secs);
}

} // namespace

ProbeDialog::ProbeDialog(wxWindow* parent, const ProbeResult& result, bool ffmpegAvailable,
                         bool fromCache, const wxString& cachedAtText)
    : wxDialog(parent, wxID_ANY, Text("选择分辨率与字幕"), wxDefaultPosition, wxSize(980, 600),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER) {
    SetBackgroundColour(ui::WindowBg());
    // Without FFmpeg only formats that already carry an audio track can be downloaded.
    for (const auto& format : result.formats) {
        if (!ffmpegAvailable && !format.hasAudio) {
            continue;
        }
        formats_.push_back(format);
    }
    subtitles_ = result.subtitles;

    auto* root = new wxBoxSizer(wxVERTICAL);
    const int padding = FromDIP(16);

    // Narrow literals must be converted explicitly: wxString's char* operators use the
    // local code page, which mangles non-ASCII punctuation.
    const wxString separator = FromUtf8("  ·  ");
    wxString summary = FromUtf8(result.title.empty() ? std::string("-") : result.title);
    if (!result.uploader.empty()) {
        summary += separator + FromUtf8(result.uploader);
    }
    summary += separator + Text("时长") + " " + FormatDuration(result.duration);
    if (result.viewCount > 0) {
        summary += separator + Text("播放量") + " " + wxString::Format("%lld",
                                                                   static_cast<long long>(result.viewCount));
    }
    auto* summaryLabel = new wxStaticText(this, wxID_ANY, summary);
    summaryLabel->SetFont(ui::BoldFont());
    summaryLabel->SetForegroundColour(ui::TextPrimary());
    summaryLabel->Wrap(940);
    root->Add(summaryLabel, 0, wxEXPAND | wxALL, padding);

    if (fromCache) {
        auto* cacheLabel = new wxStaticText(
            this, wxID_ANY,
            Text("以下为上次探测的结果（") + cachedAtText + Text("）。如需更新，请点击“重新探测”。"));
        cacheLabel->SetFont(ui::SmallFont());
        cacheLabel->SetForegroundColour(ui::StatusFg());
        root->Add(cacheLabel, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, padding);
    }

    auto* columns = new wxBoxSizer(wxHORIZONTAL);

    auto* formatCard = new ui::CardPanel(this);
    auto* formatRoot = new wxBoxSizer(wxVERTICAL);
    auto* formatCaption = new wxStaticText(formatCard, wxID_ANY, Text("视频格式"));
    formatCaption->SetFont(ui::HeaderFont());
    formatCaption->SetForegroundColour(ui::HeaderFg());
    formatRoot->Add(formatCaption, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
    formatList_ = new ui::ThemedList(formatCard, wxID_ANY);
    formatList_->SetNewestRowHighlight(false);
    formatList_->SetMinSize(wxSize(560, 420));
    const std::array<std::pair<const char*, int>, 6> formatColumns = {{
        {"分辨率", 90}, {"编码", 80}, {"帧率", 70}, {"大小", 110}, {"格式 ID", 100}, {"音轨", 110}
    }};
    for (size_t index = 0; index < formatColumns.size(); ++index) {
        formatList_->InsertColumn(static_cast<long>(index), Text(formatColumns[index].first),
                                  wxLIST_FORMAT_LEFT, formatColumns[index].second);
    }
    for (size_t index = 0; index < formats_.size(); ++index) {
        const auto& format = formats_[index];
        const long row = formatList_->InsertItem(static_cast<long>(index), FromUtf8(format.ResolutionLabel()));
        formatList_->SetItem(row, 1, FromUtf8(format.CodecLabel()));
        formatList_->SetItem(row, 2,
                             format.fps > 0.0 ? wxString::Format("%.0f", format.fps) : wxString("-"));
        formatList_->SetItem(row, 3, FormatBytes(format.filesize));
        formatList_->SetItem(row, 4, FromUtf8(format.formatId));
        formatList_->SetItem(row, 5, format.hasAudio ? Text("含音频") : Text("需合并音轨"));
    }
    const int defaultFormat = VideoProbe::SelectDefaultFormatIndex(formats_, !ffmpegAvailable);
    if (defaultFormat >= 0) {
        formatList_->SetItemState(defaultFormat, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
        formatList_->EnsureVisible(defaultFormat);
    }
    formatRoot->Add(formatList_, 1, wxEXPAND | wxALL, FromDIP(10));
    formatCard->SetSizer(formatRoot);
    columns->Add(formatCard, 1, wxEXPAND | wxRIGHT, FromDIP(12));

    auto* subtitleCard = new ui::CardPanel(this);
    auto* subtitleRoot = new wxBoxSizer(wxVERTICAL);
    auto* subtitleCaption = new wxStaticText(subtitleCard, wxID_ANY, Text("字幕（可多选）"));
    subtitleCaption->SetFont(ui::HeaderFont());
    subtitleCaption->SetForegroundColour(ui::HeaderFg());
    subtitleRoot->Add(subtitleCaption, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(12));
    // 注意参数顺序：wxCheckListBox 的第 5、6 个参数是 nStrings / choices，样式在第 7 个。
    subtitleList_ = new wxCheckListBox(subtitleCard, wxID_ANY, wxDefaultPosition, wxSize(280, 420),
                                       0, nullptr, wxBORDER_NONE);
    subtitleList_->SetFont(ui::BodyFont());
    subtitleList_->SetBackgroundColour(ui::WindowBg());
    subtitleList_->SetForegroundColour(ui::TextPrimary());
    for (const auto& subtitle : subtitles_) {
        wxString label = FromUtf8(subtitle.code);
        if (!subtitle.name.empty() && subtitle.name != subtitle.code) {
            label += FromUtf8(" — ") + FromUtf8(subtitle.name);
        }
        label += subtitle.automatic ? Text("（自动）") : Text("（人工）");
        subtitleList_->Append(label);
    }
    for (const auto& code : VideoProbe::SelectDefaultSubtitleCodes(subtitles_)) {
        for (size_t index = 0; index < subtitles_.size(); ++index) {
            if (subtitles_[index].code == code) {
                subtitleList_->Check(static_cast<unsigned>(index), true);
            }
        }
    }
    if (subtitles_.empty()) {
        subtitleList_->Append(Text("该视频没有可用字幕"));
        subtitleList_->Disable();
    }
    subtitleRoot->Add(subtitleList_, 1, wxEXPAND | wxALL, FromDIP(10));
    subtitleCard->SetSizer(subtitleRoot);
    columns->Add(subtitleCard, 0, wxEXPAND);
    root->Add(columns, 1, wxEXPAND | wxLEFT | wxRIGHT, padding);

    if (!ffmpegAvailable) {
        auto* ffmpegNote = new wxStaticText(this, wxID_ANY,
                                            Text("未检测到 FFmpeg：仅列出自带音轨的格式。"));
        ffmpegNote->SetFont(ui::SmallFont());
        ffmpegNote->SetForegroundColour(ui::StatusFg());
        root->Add(ffmpegNote, 0, wxLEFT | wxRIGHT | wxTOP, padding);
    }

    auto* buttons = new wxBoxSizer(wxHORIZONTAL);
    if (fromCache) {
        auto* refreshButton = new ui::ThemedButton(this, RefreshResultId(), Text("重新探测"),
                                                   ui::ButtonKind::Ghost);
        refreshButton->SetCompact(true);
        buttons->Add(refreshButton, 0);
    }
    buttons->AddStretchSpacer();
    auto* okButton = new ui::ThemedButton(this, wxID_OK, Text("确定"), ui::ButtonKind::Primary);
    auto* cancelButton = new ui::ThemedButton(this, wxID_CANCEL, Text("取消"), ui::ButtonKind::Ghost);
    buttons->Add(okButton, 0, wxRIGHT, FromDIP(8));
    buttons->Add(cancelButton, 0);
    root->Add(buttons, 0, wxEXPAND | wxALL, padding);

    SetSizer(root);
    Bind(wxEVT_BUTTON, &ProbeDialog::OnOk, this, wxID_OK);
    Bind(wxEVT_BUTTON, &ProbeDialog::OnRefresh, this, RefreshResultId());
    okButton->SetDefault();
    // 自绘按钮没有原生的“默认按钮”行为，这里用字符钩子补上回车=确定、Esc=取消。
    Bind(wxEVT_CHAR_HOOK, [this, okButton](wxKeyEvent& event) {
        const int code = event.GetKeyCode();
        if (code == WXK_RETURN || code == WXK_NUMPAD_ENTER) {
            okButton->Click();
            return;
        }
        if (code == WXK_ESCAPE) {
            EndModal(wxID_CANCEL);
            return;
        }
        event.Skip();
    });
    Centre();
}

void ProbeDialog::OnRefresh(wxCommandEvent&) {
    EndModal(RefreshResultId());
}

void ProbeDialog::OnOk(wxCommandEvent&) {
    const long row = formatList_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (row < 0 || static_cast<size_t>(row) >= formats_.size()) {
        wxMessageBox(Text("请先选择一个视频格式。"), Text("输入检查"), wxOK | wxICON_INFORMATION, this);
        return;
    }
    const auto& format = formats_[static_cast<size_t>(row)];
    selection_.formatSelector = format.FormatSelector();
    formatLabel_ = format.ResolutionLabel() + " " + format.CodecLabel();
    selection_.subtitleLanguages.clear();
    for (unsigned index = 0; index < subtitleList_->GetCount() && index < subtitles_.size(); ++index) {
        if (subtitleList_->IsChecked(index)) {
            selection_.subtitleLanguages.push_back(subtitles_[index].code);
        }
    }
    EndModal(wxID_OK);
}

} // namespace md
