#include "VideoEditorDialog.h"

#include "I18n.h"
#include "ProcessCapture.h"
#include "ProcessUtils.h"

#include <wx/log.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/utils.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <system_error>

namespace md {
namespace {

constexpr int kPlayId = wxID_HIGHEST + 300;
constexpr int kStopId = wxID_HIGHEST + 301;
constexpr int kRemoveId = wxID_HIGHEST + 302;
constexpr int kTrimId = wxID_HIGHEST + 303;
constexpr int kCloseId = wxID_HIGHEST + 304;

// 单个片段裁剪或合并的超时：流复制很快，10 分钟足够兜底。
constexpr int kTrimTimeoutMs = 600000;

wxString Text(std::string_view value) {
    return I18n::Text(value);
}

wxString FromUtf8(const std::string& value) {
    return I18n::FromUtf8OrLocal(value);
}

std::string ToUtf8(const wxString& value) {
    const auto buffer = value.ToUTF8();
    return buffer.data() ? std::string(buffer.data()) : std::string();
}

std::string DecodeChildText(const std::string& text) {
#ifdef _WIN32
    return ChildTextToUtf8(text);
#else
    return text;
#endif
}

// ffmpeg 的报错通常在最后一行，只保留最后一行非空文本。
std::string TailLine(const std::string& text) {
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

std::string UniqueSuffix() {
    const auto now = std::chrono::system_clock::now().time_since_epoch();
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
}

std::string SegmentFileName(std::size_t index) {
    char buffer[32];
    std::snprintf(buffer, sizeof(buffer), "seg_%03zu.mp4", index + 1);
    return buffer;
}

} // namespace

VideoEditorDialog::VideoEditorDialog(wxWindow* parent,
                                     const std::filesystem::path& source,
                                     const MediaInfo& info,
                                     ToolPaths tools,
                                     AppLogger* logger)
    : wxDialog(parent, wxID_ANY, Text("视频裁剪"), wxDefaultPosition, wxSize(1000, 720),
               wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER),
      source_(std::move(source)),
      info_(info),
      tools_(std::move(tools)),
      logger_(logger),
      timer_(this) {
    SetBackgroundColour(ui::WindowBg());
    BuildUi();
    timeline_->SetDuration(info_.duration);
    RefreshSegmentViews();
    // 底部状态栏先留空：操作提示已经在播放控制行里，避免同一句话出现两次。
    SetStatus(wxString());

    Bind(wxEVT_BUTTON, &VideoEditorDialog::OnPlayPause, this, kPlayId);
    Bind(wxEVT_BUTTON, &VideoEditorDialog::OnStop, this, kStopId);
    Bind(wxEVT_BUTTON, &VideoEditorDialog::OnRemoveSegment, this, kRemoveId);
    Bind(wxEVT_BUTTON, &VideoEditorDialog::OnTrim, this, kTrimId);
    Bind(wxEVT_BUTTON, &VideoEditorDialog::OnCloseButton, this, kCloseId);
    Bind(mdEVT_TIMELINE_CLICK, &VideoEditorDialog::OnTimelineClick, this);
    Bind(wxEVT_CHAR_HOOK, &VideoEditorDialog::OnCharHook, this);
    Bind(wxEVT_CLOSE_WINDOW, &VideoEditorDialog::OnClose, this);
    Bind(wxEVT_TIMER, &VideoEditorDialog::OnTimer, this, timer_.GetId());

    timer_.Start(120);
    Centre();
}

VideoEditorDialog::~VideoEditorDialog() {
    timer_.Stop();
    CancelAndJoin();
}

void VideoEditorDialog::BuildUi() {
    auto* root = new wxBoxSizer(wxVERTICAL);
    const int margin = FromDIP(14);

    fileLabel_ = new wxStaticText(this, wxID_ANY, wxString());
    fileLabel_->SetFont(ui::BodyFont());
    fileLabel_->SetForegroundColour(ui::TextSecondary());
    fileLabel_->SetLabel(wxString::Format(Text("文件：%s    时长：%s"),
                                          FromUtf8(source_.u8string()),
                                          FromUtf8(FormatTimeLabel(info_.duration))));
    root->Add(fileLabel_, 0, wxLEFT | wxRIGHT | wxTOP, margin);

    // 播放区
    auto* mediaCard = new ui::CardPanel(this);
    auto* mediaSizer = new wxBoxSizer(wxVERTICAL);
    playbackHint_ = new wxStaticText(mediaCard, wxID_ANY, wxString());
    playbackHint_->SetFont(ui::SmallFont());
    playbackHint_->SetForegroundColour(ui::Fail());
    playbackHint_->Hide();
    mediaSizer->Add(playbackHint_, 0, wxALL, FromDIP(10));
    const bool mediaCreated = CreateMediaControl(mediaCard);
    if (mediaCreated) {
        playbackAvailable_ = true;
#ifndef MD_NO_WXMEDIA
        mediaSizer->Add(media_, 1, wxEXPAND | wxALL, FromDIP(8));
#endif
    } else {
#ifdef MD_NO_WXMEDIA
        playbackHint_->SetLabel(Text("当前构建的 wxWidgets 不含 media 组件，无法预览；仍可打标记并裁剪。"));
#elif defined(__WXMSW__)
        playbackHint_->SetLabel(Text("系统缺少 Windows Media Player 组件，无法预览；仍可打标记并裁剪。"));
#else
        playbackHint_->SetLabel(Text("未检测到可用的媒体后端，无法预览；请安装 GStreamer 相关插件（含 libav）。仍可打标记并裁剪。"));
#endif
        playbackHint_->Show();
        auto* placeholder = new wxPanel(mediaCard, wxID_ANY);
        placeholder->SetBackgroundColour(ui::FieldBg());
        placeholder->SetMinSize(wxSize(FromDIP(640), FromDIP(360)));
        mediaSizer->Add(placeholder, 1, wxEXPAND | wxALL, FromDIP(8));
    }
    mediaCard->SetSizer(mediaSizer);
    root->Add(mediaCard, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, margin);

    // 播放控制 + 操作提示
    auto* controlRow = new wxBoxSizer(wxHORIZONTAL);
    playButton_ = new ui::ThemedButton(this, kPlayId, Text("播放"), ui::ButtonKind::Ghost);
    playButton_->SetCompact(true);
    stopButton_ = new ui::ThemedButton(this, kStopId, Text("停止"), ui::ButtonKind::Ghost);
    stopButton_->SetCompact(true);
    helpLabel_ = new wxStaticText(this, wxID_ANY,
                                  Text("点击时间轴标记起点，再点一次标记终点；按 ESC 取消待定起点。"));
    helpLabel_->SetFont(ui::SmallFont());
    helpLabel_->SetForegroundColour(ui::TextSecondary());
    controlRow->Add(playButton_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(8));
    controlRow->Add(stopButton_, 0, wxALIGN_CENTER_VERTICAL | wxRIGHT, FromDIP(12));
    controlRow->Add(helpLabel_, 1, wxALIGN_CENTER_VERTICAL);
    root->Add(controlRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, margin);

    // 时间轴
    timeline_ = new TimelinePanel(this, wxID_ANY);
    root->Add(timeline_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(8));

    // 片段列表 + 操作按钮
    auto* bottomRow = new wxBoxSizer(wxHORIZONTAL);
    auto* listCard = new ui::CardPanel(this);
    auto* listSizer = new wxBoxSizer(wxVERTICAL);
    segmentList_ = new ui::ThemedList(listCard, wxID_ANY);
    segmentList_->SetNewestRowHighlight(false);
    segmentList_->InsertColumn(0, Text("序号"), wxLIST_FORMAT_LEFT, FromDIP(70));
    segmentList_->InsertColumn(1, Text("起点"), wxLIST_FORMAT_LEFT, FromDIP(110));
    segmentList_->InsertColumn(2, Text("终点"), wxLIST_FORMAT_LEFT, FromDIP(110));
    segmentList_->InsertColumn(3, Text("时长"), wxLIST_FORMAT_LEFT, FromDIP(110));
    segmentList_->SetMinSize(wxSize(FromDIP(440), FromDIP(150)));
    segmentList_->Bind(wxEVT_LIST_ITEM_SELECTED, &VideoEditorDialog::OnSegmentSelection, this);
    segmentList_->Bind(wxEVT_LIST_ITEM_DESELECTED, &VideoEditorDialog::OnSegmentSelection, this);
    listSizer->Add(segmentList_, 1, wxEXPAND | wxALL, FromDIP(6));
    listCard->SetSizer(listSizer);
    bottomRow->Add(listCard, 1, wxEXPAND | wxRIGHT, FromDIP(12));

    auto* buttonColumn = new wxBoxSizer(wxVERTICAL);
    removeButton_ = new ui::ThemedButton(this, kRemoveId, Text("删除选中片段"), ui::ButtonKind::Ghost);
    trimButton_ = new ui::ThemedButton(this, kTrimId, Text("裁剪"), ui::ButtonKind::Primary);
    trimButton_->SetDefault(true);
    closeButton_ = new ui::ThemedButton(this, kCloseId, Text("关闭"), ui::ButtonKind::Ghost);
    buttonColumn->Add(removeButton_, 0, wxEXPAND | wxBOTTOM, FromDIP(8));
    buttonColumn->Add(trimButton_, 0, wxEXPAND | wxBOTTOM, FromDIP(8));
    buttonColumn->Add(closeButton_, 0, wxEXPAND);
    buttonColumn->AddStretchSpacer(1);
    bottomRow->Add(buttonColumn, 0, wxALIGN_TOP);
    root->Add(bottomRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(8));

    statusLabel_ = new wxStaticText(this, wxID_ANY, wxString());
    statusLabel_->SetFont(ui::SmallFont());
    statusLabel_->SetForegroundColour(ui::TextPrimary());
    root->Add(statusLabel_, 0, wxEXPAND | wxALL, margin);

    SetSizer(root);

    playButton_->Enable(playbackAvailable_);
    stopButton_->Enable(playbackAvailable_);
    // 窗口还没显示时媒体控件可能起不来，首帧预览推迟到第一次定时器回调。
    initialPrimePending_ = playbackAvailable_;
}

// 让画面停在当前定位的那一帧：媒体控件“停止”时定位不出画面，
// 所以先静音播放、下一拍由定时器暂停，暂停后再补一次定位。
void VideoEditorDialog::PrimeFramePreview(double seconds) {
#ifndef MD_NO_WXMEDIA
    if (!playbackAvailable_ || media_ == nullptr) {
        return;
    }
    primeVolume_ = media_->GetVolume();
    primeSeekMs_ = seconds < 0.0 ? -1 : static_cast<long long>(seconds * 1000.0);
    primeTicks_ = 0;
    media_->SetVolume(0);
    media_->Play();
    primePending_ = true;
#else
    (void)seconds;
#endif
}

void VideoEditorDialog::CancelPrime() {
    if (!primePending_) {
        return;
    }
    primePending_ = false;
    primeIsInitial_ = false;
#ifndef MD_NO_WXMEDIA
    if (media_ != nullptr) {
        media_->SetVolume(primeVolume_);
    }
#endif
}

// 先试 WMP10（能放 mp4），失败再退回默认后端顺序（Linux 上是 GStreamer）。
bool VideoEditorDialog::CreateMediaControl(wxWindow* parent) {
#ifdef MD_NO_WXMEDIA
    (void)parent;
    if (logger_ != nullptr) {
        logger_->Warning("当前构建的 wxWidgets 不含 media 组件，视频预览不可用：" + source_.u8string());
    }
    return false;
#else
    const wxSize size(FromDIP(640), FromDIP(360));
    const wxString file = FromUtf8(source_.u8string());
#ifdef __WXMSW__
    const wxString backends[] = {wxMEDIABACKEND_WMP10, wxString()};
#else
    // 非 Windows 只有 GStreamer 后端；指定 WMP10 只会白白多失败一次。
    const wxString backends[] = {wxString()};
#endif
    for (const auto& backend : backends) {
        auto* control = new wxMediaCtrl();
        bool created = false;
        bool loaded = false;
        {
            // 后端不可用时 wxWidgets 会记错误日志，这里静默处理，改为界面提示。
            wxLogNull silence;
            created = control->Create(parent, wxID_ANY, wxEmptyString, wxDefaultPosition, size, 0, backend);
            if (created) {
                loaded = control->Load(file);
            }
        }
        if (created && loaded) {
            media_ = control;
            return true;
        }
        control->Destroy();
    }
    if (logger_ != nullptr) {
        logger_->Warning("视频编辑窗口无法创建可用的播放后端：" + source_.u8string());
    }
    return false;
#endif
}

void VideoEditorDialog::RefreshSegmentViews() {
    const auto& segments = tracker_.Segments();
    segmentList_->Clear();
    for (std::size_t index = 0; index < segments.size(); ++index) {
        const long row = segmentList_->InsertItem(
            static_cast<long>(index),
            wxString::Format("%llu", static_cast<unsigned long long>(index + 1)));
        segmentList_->SetItem(row, 1, FromUtf8(FormatTimeLabel(segments[index].start)));
        segmentList_->SetItem(row, 2, FromUtf8(FormatTimeLabel(segments[index].end)));
        segmentList_->SetItem(row, 3, FromUtf8(FormatTimeLabel(segments[index].end - segments[index].start)));
    }
    timeline_->SetSegments(segments);
    timeline_->SetPendingStart(tracker_.HasPending(), tracker_.PendingStart());

    const bool selected = segmentList_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED) >= 0;
    removeButton_->Enable(!busy_.load() && selected);
    trimButton_->Enable(!busy_.load() && !segments.empty());
}

void VideoEditorDialog::SetStatus(const wxString& text) {
    if (statusLabel_->GetLabel() == text) {
        return;
    }
    statusLabel_->SetLabel(text);
    const int width = GetClientSize().x;
    if (width > FromDIP(80)) {
        statusLabel_->Wrap(width - FromDIP(28));
    }
    Layout();
}

void VideoEditorDialog::SetBusy(bool busy) {
    busy_.store(busy);
    const bool selected = segmentList_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED) >= 0;
    playButton_->Enable(!busy && playbackAvailable_);
    stopButton_->Enable(!busy && playbackAvailable_);
    removeButton_->Enable(!busy && selected);
    trimButton_->Enable(!busy && !tracker_.Segments().empty());
    closeButton_->SetLabel(busy ? Text("取消裁剪") : Text("关闭"));
    Layout();
}

void VideoEditorDialog::CancelPendingStart() {
    if (tracker_.CancelPending()) {
        SetStatus(Text("已取消待定起点。"));
        RefreshSegmentViews();
    }
}

void VideoEditorDialog::CancelAndJoin() {
    cancel_.store(true);
    if (trimThread_.joinable()) {
        trimThread_.join();
    }
    busy_.store(false);
}

void VideoEditorDialog::OnTimelineClick(TimelineClickEvent& event) {
    if (busy_.load() || info_.duration <= 0.0) {
        return;
    }
    const double seconds = std::clamp(event.GetSeconds(), 0.0, info_.duration);
#ifndef MD_NO_WXMEDIA
    if (playbackAvailable_ && media_ != nullptr) {
        media_->Seek(static_cast<wxFileOffset>(seconds * 1000.0));
        if (media_->GetState() != wxMEDIASTATE_PLAYING) {
            // 停在“停止/暂停”时定位后补一帧画面，方便对着画面挑点。
            PrimeFramePreview(seconds);
        }
    }
#endif
    timeline_->SetPlayhead(seconds);

    switch (tracker_.Click(seconds)) {
    case SegmentTracker::ClickResult::StartMarked:
        SetStatus(wxString::Format(Text("已标记起点 %s，请点击结束点（按 ESC 取消）。"),
                                   FromUtf8(FormatTimeLabel(seconds))));
        break;
    case SegmentTracker::ClickResult::SegmentAdded:
        SetStatus(wxString::Format(Text("已添加片段 %llu。"),
                                   static_cast<unsigned long long>(tracker_.Segments().size())));
        break;
    case SegmentTracker::ClickResult::Ignored:
        SetStatus(Text("结束点必须晚于起点，本次点击已忽略。"));
        break;
    }
    RefreshSegmentViews();
}

void VideoEditorDialog::OnSegmentSelection(wxListEvent&) {
    const bool selected = segmentList_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED) >= 0;
    removeButton_->Enable(!busy_.load() && selected);
}

void VideoEditorDialog::OnPlayPause(wxCommandEvent&) {
#ifndef MD_NO_WXMEDIA
    if (!playbackAvailable_ || media_ == nullptr) {
        return;
    }
    CancelPrime();
    if (media_->GetState() == wxMEDIASTATE_PLAYING) {
        media_->Pause();
    } else {
        media_->Play();
    }
#endif
}

void VideoEditorDialog::OnStop(wxCommandEvent&) {
#ifndef MD_NO_WXMEDIA
    if (!playbackAvailable_ || media_ == nullptr) {
        return;
    }
    CancelPrime();
    media_->Stop();
    timeline_->SetPlayhead(0.0);
#endif
}

void VideoEditorDialog::OnRemoveSegment(wxCommandEvent&) {
    if (busy_.load()) {
        return;
    }
    const long row = segmentList_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (row < 0) {
        return;
    }
    tracker_.Remove(static_cast<std::size_t>(row));
    SetStatus(Text("已删除选中的片段。"));
    RefreshSegmentViews();
}

void VideoEditorDialog::OnTrim(wxCommandEvent&) {
    StartTrim();
}

void VideoEditorDialog::StartTrim() {
    if (busy_.load()) {
        return;
    }
    if (tracker_.HasPending()) {
        wxMessageBox(Text("请先完成或取消待定起点（按 ESC 取消）。"), Text("视频裁剪"),
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    const auto segments = tracker_.Segments();
    if (segments.empty()) {
        wxMessageBox(Text("请先在时间轴上标记至少一个片段。"), Text("视频裁剪"),
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    if (!tools_.HasFfmpeg()) {
        wxMessageBox(Text("未找到 ffmpeg.exe，无法裁剪。"), Text("视频裁剪"),
                     wxOK | wxICON_WARNING, this);
        return;
    }
#ifndef MD_NO_WXMEDIA
    if (playbackAvailable_ && media_ != nullptr && media_->GetState() == wxMEDIASTATE_PLAYING) {
        media_->Pause();
    }
#endif
    if (trimThread_.joinable()) {
        trimThread_.join();
    }
    {
        std::lock_guard<std::mutex> lock(progressMutex_);
        progressIndex_ = 0;
        progressTotal_ = static_cast<int>(segments.size());
        resultReady_ = false;
        result_ = EditResult{};
    }
    cancel_.store(false);
    SetBusy(true);
    SetStatus(Text("正在准备裁剪…"));
    trimThread_ = std::thread(&VideoEditorDialog::RunTrim, this, segments);
}

void VideoEditorDialog::RunTrim(std::vector<EditSegment> segments) {
    EditResult result;
    result.totalSegments = static_cast<int>(segments.size());
    const std::filesystem::path output = BuildEditOutputPath(source_);

    std::error_code error;
    std::filesystem::path base = std::filesystem::temp_directory_path(error);
    if (error || base.empty()) {
        base = output.parent_path();
    }
    const std::filesystem::path tempDirectory = base / "MediaDownloader" / ("edit-" + UniqueSuffix());
    std::filesystem::create_directories(tempDirectory, error);
    if (error) {
        result.tempDirectory = tempDirectory.u8string();
        std::lock_guard<std::mutex> lock(progressMutex_);
        result_ = result;
        resultReady_ = true;
        return;
    }

    const auto publish = [this](const EditResult& value) {
        std::lock_guard<std::mutex> lock(progressMutex_);
        result_ = value;
        resultReady_ = true;
    };
    const auto publishProgress = [this](int index, int total) {
        std::lock_guard<std::mutex> lock(progressMutex_);
        progressIndex_ = index;
        progressTotal_ = total;
    };

    std::vector<std::filesystem::path> parts;
    bool failed = false;
    for (std::size_t index = 0; index < segments.size(); ++index) {
        if (cancel_.load()) {
            result.cancelled = true;
            failed = true;
            break;
        }
        publishProgress(static_cast<int>(index) + 1, result.totalSegments);
        const std::filesystem::path part = tempDirectory / SegmentFileName(index);
        // 第一个参数必须是可执行文件路径（子进程的 argv[0]），详见 ProcessCapture.cpp 的说明。
        std::vector<std::string> arguments{tools_.ffmpeg.u8string()};
        const auto trimArguments = BuildTrimArguments(source_, segments[index].start, segments[index].end,
                                                      part, info_.videoStreamIndex, info_.audioStreamIndex);
        arguments.insert(arguments.end(), trimArguments.begin(), trimArguments.end());
        const auto capture = RunProcessCapture(tools_.ffmpeg, arguments, tempDirectory, kTrimTimeoutMs);
        if (!capture.started) {
            result.startError = capture.startError;
            failed = true;
            break;
        }
        if (capture.timedOut) {
            result.timedOut = true;
            result.failedSegment = static_cast<int>(index) + 1;
            failed = true;
            break;
        }
        if (capture.exitCode != 0) {
            result.failedSegment = static_cast<int>(index) + 1;
            result.errorText = TailLine(DecodeChildText(capture.standardError));
            failed = true;
            break;
        }
        parts.push_back(part);
    }

    if (!failed && cancel_.load()) {
        // 最后一个片段裁剪期间点了取消：不再合并。
        result.cancelled = true;
        failed = true;
    }

    if (!failed) {
        const std::filesystem::path listFile = tempDirectory / "segments.txt";
        const std::string content = BuildConcatListContent(parts);
        std::ofstream stream(listFile, std::ios::binary | std::ios::trunc);
        stream.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!stream) {
            result.errorText = listFile.u8string();
            failed = true;
        } else {
            stream.close();
            publishProgress(-1, result.totalSegments);
            std::vector<std::string> arguments{tools_.ffmpeg.u8string()};
            const auto concatArguments = BuildConcatArguments(listFile, output);
            arguments.insert(arguments.end(), concatArguments.begin(), concatArguments.end());
            const auto capture = RunProcessCapture(tools_.ffmpeg, arguments, tempDirectory, kTrimTimeoutMs);
            if (!capture.started) {
                result.startError = capture.startError;
            } else if (capture.timedOut) {
                result.timedOut = true;
            } else if (capture.exitCode != 0) {
                result.errorText = TailLine(DecodeChildText(capture.standardError));
            } else {
                result.ok = true;
                result.outputPath = output.u8string();
            }
        }
    }

    std::error_code cleanupError;
    std::filesystem::remove_all(tempDirectory, cleanupError);
    publish(result);
}

void VideoEditorDialog::HandleEditResult(const EditResult& result) {
    SetBusy(false);
    if (result.ok) {
        const wxString path = FromUtf8(result.outputPath);
        if (logger_ != nullptr) {
            logger_->Info("视频裁剪完成：" + result.outputPath);
        }
        SetStatus(Text("裁剪完成：") + path);
        wxMessageBox(Text("裁剪完成，已保存到：") + "\n" + path, Text("视频裁剪"),
                     wxOK | wxICON_INFORMATION, this);
        return;
    }

    wxString message;
    if (result.cancelled) {
        message = Text("已取消裁剪。");
    } else if (!result.tempDirectory.empty()) {
        message = Text("无法创建临时目录：") + FromUtf8(result.tempDirectory);
    } else if (!result.startError.empty()) {
        message = Text("无法启动 ffmpeg：") + Text(result.startError);
    } else if (result.timedOut) {
        message = Text("裁剪超时（10 分钟），已终止。");
    } else if (result.failedSegment > 0) {
        message = wxString::Format(Text("裁剪第 %d 个片段失败。"), result.failedSegment);
        if (!result.errorText.empty()) {
            message += "\n" + FromUtf8(result.errorText);
        }
    } else {
        message = Text("合并片段失败。");
        if (!result.errorText.empty()) {
            message += "\n" + FromUtf8(result.errorText);
        }
    }
    if (logger_ != nullptr) {
        logger_->Error("视频裁剪失败：" + ToUtf8(message));
    }
    SetStatus(message.BeforeFirst('\n'));
    wxMessageBox(message, Text("视频裁剪"), wxOK | wxICON_ERROR, this);
}

void VideoEditorDialog::OnCloseButton(wxCommandEvent&) {
    if (busy_.load()) {
        cancel_.store(true);
        SetStatus(Text("正在取消裁剪…"));
        return;
    }
    EndModal(wxID_CLOSE);
}

void VideoEditorDialog::OnTimer(wxTimerEvent&) {
    if (!playbackAvailable_ && !playbackWarningShown_ && IsShown()) {
        // 播放后端缺失：窗口显示后弹一次安装提示（Windows 上保留内联提示，不再打扰）。
        playbackWarningShown_ = true;
#ifndef __WXMSW__
#ifdef MD_NO_WXMEDIA
        const wxString message =
            Text("当前构建的 wxWidgets 不含 media 组件，无法预览；请安装 wxWidgets 的 media 开发包后重新构建。仍可打标记并裁剪。");
#else
        wxString message =
            Text("未检测到可用的媒体后端，无法预览；请安装 GStreamer 相关插件（含 libav）。仍可打标记并裁剪。");
        message += "\n\nDebian/Ubuntu: sudo apt install gstreamer1.0-libav gstreamer1.0-plugins-good\n";
        message += "Fedora: sudo dnf install gstreamer1-plugins-good gstreamer1-libav";
#endif
        wxMessageBox(message, Text("视频裁剪"), wxOK | wxICON_WARNING, this);
#endif
    }
#ifndef MD_NO_WXMEDIA
    if (playbackAvailable_ && media_ != nullptr) {
        if (initialPrimePending_ && IsShown() && !primePending_) {
            // 刚打开时媒体控件可能还没准备好，最多试三次把首帧画面顶出来。
            if (initialPrimeAttempts_ < 3) {
                ++initialPrimeAttempts_;
                primeIsInitial_ = true;
                PrimeFramePreview(0.0);
            } else {
                initialPrimePending_ = false;
            }
        }
        if (primePending_) {
            // 静音播放起来后立刻暂停并补定位，画面就停在被点击的那一帧；
            // 超过约 1.5 秒还没开始播放就放弃，恢复音量。
            ++primeTicks_;
            if (media_->GetState() == wxMEDIASTATE_PLAYING) {
                media_->Pause();
                if (primeSeekMs_ >= 0) {
                    media_->Seek(static_cast<wxFileOffset>(primeSeekMs_));
                }
                primePending_ = false;
                media_->SetVolume(primeVolume_);
                if (primeIsInitial_) {
                    primeIsInitial_ = false;
                    initialPrimePending_ = false;
                }
            } else if (primeTicks_ > 12) {
                CancelPrime();
            }
        }
        const auto state = media_->GetState();
        if (state == wxMEDIASTATE_PLAYING) {
            timeline_->SetPlayhead(static_cast<double>(media_->Tell()) / 1000.0);
        }
        const wxString wanted = state == wxMEDIASTATE_PLAYING ? Text("暂停") : Text("播放");
        if (playButton_->GetLabel() != wanted) {
            playButton_->SetLabel(wanted);
        }
    }
#endif

    if (busy_.load()) {
        int index = 0;
        int total = 0;
        bool ready = false;
        EditResult result;
        {
            std::lock_guard<std::mutex> lock(progressMutex_);
            index = progressIndex_;
            total = progressTotal_;
            ready = resultReady_;
            if (ready) {
                result = result_;
            }
        }
        if (ready) {
            HandleEditResult(result);
            return;
        }
        if (index < 0) {
            SetStatus(Text("正在合并片段…"));
        } else if (index > 0) {
            SetStatus(wxString::Format(Text("正在裁剪片段 %d/%d…"), index, total));
        }
    }

    // ESC 兜底：媒体控件（ActiveX）拿到焦点时，按键事件可能到不了对话框。
    if (tracker_.HasPending() && wxGetKeyState(WXK_ESCAPE)) {
        CancelPendingStart();
    }
}

void VideoEditorDialog::OnCharHook(wxKeyEvent& event) {
    if (event.GetKeyCode() == WXK_ESCAPE) {
        // ESC 只用于取消待定起点，不关闭窗口。
        CancelPendingStart();
        return;
    }
    event.Skip();
}

void VideoEditorDialog::OnClose(wxCloseEvent& event) {
    CancelAndJoin();
    event.Skip();
}

} // namespace md
