#include "MainFrame.h"

#include "EditPlan.h"
#include "I18n.h"
#include "MediaProbe.h"
#include "ProbeDialog.h"
#include "VideoEditorDialog.h"

#include <wx/datetime.h>
#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/iconbndl.h>
#include <wx/image.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/utils.h>

#include <algorithm>
#include <array>
#include <ctime>
#include <fstream>
#include <system_error>

namespace md {
namespace {

constexpr int kLanguageChineseId = wxID_HIGHEST + 100;
constexpr int kLanguageEnglishId = wxID_HIGHEST + 101;
constexpr int kVideoEditorMenuId = wxID_HIGHEST + 110;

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

wxString StatusText(const DownloadTaskSnapshot& task) {
    switch (task.status) {
    case DownloadStatus::Queued: return Text("排队中");
    case DownloadStatus::Starting: return Text("正在启动");
    case DownloadStatus::Downloading: return Text("下载中");
    case DownloadStatus::PostProcessing: return Text("后处理");
    case DownloadStatus::Completed:
        return task.warningMessage.empty() ? Text("下载成功") : Text("下载成功（有警告）");
    case DownloadStatus::Failed: return Text(task.timedOut ? "下载失败（超时）" : "下载失败");
    case DownloadStatus::Cancelling: return Text(task.timedOut ? "超时终止中" : "取消中");
    case DownloadStatus::Cancelled: return Text("已取消");
    }
    return Text("未知");
}

wxString FormatBytes(std::int64_t bytes) {
    static const wchar_t* units[] = {L"B", L"KiB", L"MiB", L"GiB", L"TiB"};
    double value = static_cast<double>(std::max<std::int64_t>(bytes, 0));
    size_t unit = 0;
    while (value >= 1024.0 && unit < 4) {
        value /= 1024.0;
        ++unit;
    }
    return wxString::Format(unit == 0 ? L"%.0f %s" : L"%.2f %s", value, units[unit]);
}

wxString FormatEta(std::int64_t seconds) {
    if (seconds < 0) {
        return "-";
    }
    const auto hours = seconds / 3600;
    const auto minutes = (seconds % 3600) / 60;
    const auto secs = seconds % 60;
    if (hours > 0) {
        return wxString::Format("%lld:%02lld:%02lld", hours, minutes, secs);
    }
    return wxString::Format("%02lld:%02lld", minutes, secs);
}

bool ContainsWhitespace(const wxString& value) {
    return std::any_of(value.begin(), value.end(), [](wxUniChar c) {
        return c == ' ' || c == '\t' || c == '\r' || c == '\n';
    });
}

// 直链判断：去掉 ?查询 与 #片段 后，路径以常见媒体扩展名结尾即视为可直接下载。
bool IsDirectMediaUrl(const wxString& url) {
    wxString path = url;
    const int fragment = path.Find('#');
    if (fragment != wxNOT_FOUND) {
        path = path.Left(fragment);
    }
    const int query = path.Find('?');
    if (query != wxNOT_FOUND) {
        path = path.Left(query);
    }
    const wxString lower = path.Lower();
    static const wxString extensions[] = {
        ".mp4", ".m4v", ".mov", ".mkv", ".webm", ".flv", ".avi", ".wmv", ".ts", ".m3u8", ".mpd",
        ".mp3", ".m4a", ".aac", ".wav", ".flac", ".ogg", ".opus", ".wma"
    };
    for (const auto& extension : extensions) {
        if (lower.EndsWith(extension)) {
            return true;
        }
    }
    return false;
}

} // namespace

wxDEFINE_EVENT(mdEVT_TASK_UPDATE, wxThreadEvent);
wxDEFINE_EVENT(mdEVT_PROBE_DONE, wxThreadEvent);

MainFrame::MainFrame(const std::filesystem::path& executablePath)
    : wxFrame(nullptr, wxID_ANY, "MediaDownloader", wxDefaultPosition, wxSize(1120, 640)),
      logger_(executablePath.parent_path()),
      config_(executablePath.parent_path()),
      probeCache_(config_.GetConfigPath().parent_path() / "probe-cache.json",
                  AppConfig::FallbackDirectory() / "probe-cache.json"),
      // Locate() 在程序目录找不到工具时会退回 PATH（仅非 Windows 平台），方便 Linux 上的系统级安装。
      tools_(ToolLocator::Locate()),
      manager_(tools_, &logger_),
      timer_(this) {
    I18n::SetLanguageCode(config_.GetLanguage());
    ApplyAppIcon();
    probeCache_.Load();
    logger_.Info("探测缓存已加载，条目数：" + std::to_string(probeCache_.Size()));

    auto* languageMenu = new wxMenu;
    languageMenu->AppendRadioItem(kLanguageChineseId, wxString::FromUTF8("简体中文"));
    languageMenu->AppendRadioItem(kLanguageEnglishId, "English");
    languageMenu->Check(I18n::GetLanguage() == UiLanguage::English ? kLanguageEnglishId : kLanguageChineseId, true);
    auto* editorMenu = new wxMenu;
    editorMenu->Append(kVideoEditorMenuId, Text("打开视频裁剪窗口…"));
    auto* menuBar = new wxMenuBar;
    menuBar->Append(languageMenu, Text("语言(&L)"));
    menuBar->Append(editorMenu, Text("视频裁剪(&V)"));
    SetMenuBar(menuBar);
    Bind(wxEVT_MENU, &MainFrame::OnLanguage, this, kLanguageChineseId);
    Bind(wxEVT_MENU, &MainFrame::OnLanguage, this, kLanguageEnglishId);
    Bind(wxEVT_MENU, &MainFrame::OnOpenVideoEditor, this, kVideoEditorMenuId);

    BuildUi();
    manager_.SetEventSink([this](const DownloadTaskSnapshot& snapshot) {
        if (closing_.load()) {
            return;
        }
        auto* event = new wxThreadEvent(mdEVT_TASK_UPDATE);
        event->SetPayload(snapshot);
        wxQueueEvent(this, event);
    });
    Bind(mdEVT_TASK_UPDATE, &MainFrame::OnTaskUpdate, this);
    Bind(mdEVT_PROBE_DONE, &MainFrame::OnProbeDone, this);
    timer_.Start(250);
    logger_.Info("MediaDownloader v0.0.2 启动。日志目录：" + logger_.GetLogDirectory().u8string());
    CheckTools();
}

MainFrame::~MainFrame() {
    closing_.store(true);
    timer_.Stop();
    manager_.SetEventSink({});
    manager_.Shutdown();
    JoinProbeThread();
}

void MainFrame::ApplyAppIcon() {
#ifdef __WXMSW__
    // 从嵌入的 APP_ICON 资源读取多种尺寸，供标题栏、任务栏和 Alt+Tab 分别取用
    wxIconBundle icons;
    for (const int size : {16, 24, 32, 48, 64, 128, 256}) {
        wxIcon icon("APP_ICON", wxBITMAP_TYPE_ICO_RESOURCE, size, size);
        if (icon.IsOk()) {
            icons.AddIcon(icon);
        }
    }
    if (icons.GetIconCount() > 0) {
        SetIcons(icons);
    }
#else
    // 非 Windows 没有资源脚本：从程序目录或安装目录读取 PNG 图标。
    wxInitAllImageHandlers();
    const auto directory = ToolLocator::GetExecutablePath().parent_path();
    const std::filesystem::path candidates[] = {
        directory / "icons" / "app-256.png",
        directory / "app-256.png",
        directory / ".." / "share" / "mediadownloader" / "app-256.png",
        directory / ".." / ".." / "resources" / "icons" / "app-256.png",
    };
    wxIconBundle icons;
    for (const auto& candidate : candidates) {
        std::error_code ec;
        if (!std::filesystem::is_regular_file(candidate, ec)) {
            continue;
        }
        wxIcon icon(wxString::FromUTF8(candidate.u8string().c_str()), wxBITMAP_TYPE_PNG);
        if (icon.IsOk()) {
            icons.AddIcon(icon);
            break;
        }
    }
    if (icons.GetIconCount() > 0) {
        SetIcons(icons);
    }
#endif
}

void MainFrame::BuildUi() {
    SetBackgroundColour(ui::WindowBg());
    auto* panel = new wxPanel(this);
    panel->SetBackgroundColour(ui::WindowBg());
    auto* root = new wxBoxSizer(wxVERTICAL);
    const int outer = panel->FromDIP(16);
    const int cardPadding = panel->FromDIP(14);

    auto* formCard = new ui::CardPanel(panel);
    auto* formRoot = new wxBoxSizer(wxVERTICAL);
    auto* form = new wxFlexGridSizer(3, 2, panel->FromDIP(8), panel->FromDIP(10));
    form->AddGrowableCol(1, 1);
    const int buttonGap = panel->FromDIP(10);

    const auto makeLabel = [formCard](const wxString& text) {
        auto* label = new wxStaticText(formCard, wxID_ANY, text);
        label->SetFont(ui::BoldFont());
        label->SetForegroundColour(ui::TextSecondary());
        return label;
    };

    // URL 行没有按钮，输入框独占整行；其余两行在输入框右侧放按钮。
    urlLabel_ = makeLabel(Text("媒体 URL"));
    auto* urlField = new ui::FieldPanel(formCard, wxID_ANY, wxTE_PROCESS_ENTER);
    urlText_ = urlField->GetTextCtrl();
    urlText_->SetHint(Text("https://example.com/video.mp4 或普通网页地址"));
    form->Add(urlLabel_, 0, wxALIGN_CENTER_VERTICAL);
    form->Add(urlField, 1, wxEXPAND);

    fileNameLabel_ = makeLabel(Text("文件名"));
    auto* fileNameField = new ui::FieldPanel(formCard, wxID_ANY, wxTE_PROCESS_ENTER);
    fileNameText_ = fileNameField->GetTextCtrl();
    fileNameText_->SetValue("video");
    fileNameText_->SetHint(Text("不含扩展名；重名时自动追加 -1、-2"));
    startButton_ = new ui::ThemedButton(formCard, wxID_ANY, Text("开始下载"), ui::ButtonKind::Primary);

    directoryLabel_ = makeLabel(Text("保存目录"));
    directoryLabel_->SetMinSize(wxSize(140, -1));
    auto* directoryField = new ui::FieldPanel(formCard, wxID_ANY, 0);
    directoryText_ = directoryField->GetTextCtrl();
    directoryText_->SetValue(FromUtf8(config_.GetLastSaveDirectory().u8string()));
    browseButton_ = new ui::ThemedButton(formCard, wxID_ANY, Text("浏览…"), ui::ButtonKind::Ghost);

    // 两个按钮保持等宽，这样两行输入框的右边缘对齐。
    const int buttonWidth = std::max(startButton_->GetBestSize().x, browseButton_->GetBestSize().x);
    startButton_->SetMinSize(wxSize(buttonWidth, -1));
    browseButton_->SetMinSize(wxSize(buttonWidth, -1));

    auto* fileNameRow = new wxBoxSizer(wxHORIZONTAL);
    fileNameRow->Add(fileNameField, 1, wxEXPAND);
    fileNameRow->Add(startButton_, 0, wxLEFT, buttonGap);
    form->Add(fileNameLabel_, 0, wxALIGN_CENTER_VERTICAL);
    form->Add(fileNameRow, 1, wxEXPAND);

    auto* directoryRow = new wxBoxSizer(wxHORIZONTAL);
    directoryRow->Add(directoryField, 1, wxEXPAND);
    directoryRow->Add(browseButton_, 0, wxLEFT, buttonGap);
    form->Add(directoryLabel_, 0, wxALIGN_CENTER_VERTICAL);
    form->Add(directoryRow, 1, wxEXPAND);

    formRoot->Add(form, 0, wxEXPAND | wxALL, cardPadding);
    selectionLabel_ = new wxStaticText(formCard, wxID_ANY, wxEmptyString);
    selectionLabel_->SetFont(ui::SmallFont());
    selectionLabel_->SetForegroundColour(ui::Accent());
    formRoot->Add(selectionLabel_, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, cardPadding);
    formCard->SetSizer(formRoot);
    UpdateSelectionLabel();
    root->Add(formCard, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, outer);

    auto* listCard = new ui::CardPanel(panel);
    auto* listRoot = new wxBoxSizer(wxVERTICAL);
    taskList_ = new ui::ThemedList(listCard, wxID_ANY);
    taskList_->SetProgressColumn(2);
    const std::array<std::pair<const char*, int>, 7> columns = {{
        {"文件名", 230}, {"状态", 180}, {"进度", 180}, {"已下载 / 总大小", 170},
        {"速度", 100}, {"剩余时间", 90}, {"进程 PID", 90}
    }};
    for (size_t index = 0; index < columns.size(); ++index) {
        taskList_->InsertColumn(static_cast<long>(index), Text(columns[index].first), wxLIST_FORMAT_LEFT,
                                columns[index].second);
    }
    listRoot->Add(taskList_, 1, wxEXPAND | wxALL, panel->FromDIP(10));
    listCard->SetSizer(listRoot);
    root->Add(listCard, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, outer);

    auto* actions = new wxBoxSizer(wxHORIZONTAL);
    cancelButton_ = new ui::ThemedButton(panel, wxID_ANY, Text("取消选中任务"), ui::ButtonKind::Ghost);
    errorButton_ = new ui::ThemedButton(panel, wxID_ANY, Text("查看错误"), ui::ButtonKind::Ghost);
    cancelButton_->SetCompact(true);
    errorButton_->SetCompact(true);
    cancelButton_->Disable();
    errorButton_->Disable();
    actions->Add(cancelButton_, 0, wxRIGHT, 8);
    actions->Add(errorButton_, 0);
    actions->AddStretchSpacer();
    concurrencyLabel_ = new wxStaticText(panel, wxID_ANY, Text("最多同时下载 2 个任务"));
    concurrencyLabel_->SetFont(ui::SmallFont());
    concurrencyLabel_->SetForegroundColour(ui::TextSecondary());
    actions->Add(concurrencyLabel_, 0, wxALIGN_CENTER_VERTICAL);
    root->Add(actions, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, outer);

    toolStatus_ = new wxStaticText(panel, wxID_ANY, Text("正在检测下载工具…"));
    toolStatus_->SetFont(ui::SmallFont());
    toolStatus_->SetForegroundColour(ui::TextSecondary());
    root->Add(toolStatus_, 0, wxEXPAND | wxALL, outer);
    panel->SetSizer(root);

    startButton_->Bind(wxEVT_BUTTON, &MainFrame::OnStart, this);
    browseButton_->Bind(wxEVT_BUTTON, &MainFrame::OnBrowse, this);
    cancelButton_->Bind(wxEVT_BUTTON, &MainFrame::OnCancel, this);
    errorButton_->Bind(wxEVT_BUTTON, &MainFrame::OnShowError, this);
    urlText_->Bind(wxEVT_TEXT_ENTER, &MainFrame::OnStart, this);
    urlText_->Bind(wxEVT_TEXT, &MainFrame::OnUrlChanged, this);
    fileNameText_->Bind(wxEVT_TEXT_ENTER, &MainFrame::OnStart, this);
    taskList_->Bind(wxEVT_LIST_ITEM_SELECTED, &MainFrame::OnListSelection, this);
    taskList_->Bind(wxEVT_LIST_ITEM_DESELECTED, &MainFrame::OnListSelection, this);
    taskList_->Bind(wxEVT_LIST_ITEM_ACTIVATED, &MainFrame::OnTaskActivated, this);
    Bind(wxEVT_TIMER, &MainFrame::OnTimer, this);
    Bind(wxEVT_CLOSE_WINDOW, &MainFrame::OnClose, this);
    if (!GetStatusBar()) {
        CreateStatusBar();
    }
    GetStatusBar()->SetBackgroundColour(ui::StatusBg());
    GetStatusBar()->SetForegroundColour(ui::StatusFg());
    GetStatusBar()->SetStatusText(Text("仅下载你有权访问和保存的媒体内容。"));
}

void MainFrame::ApplyTranslations() {
    urlLabel_->SetLabel(Text("媒体 URL"));
    directoryLabel_->SetLabel(Text("保存目录"));
    fileNameLabel_->SetLabel(Text("文件名"));
    concurrencyLabel_->SetLabel(Text("最多同时下载 2 个任务"));
    urlText_->SetHint(Text("https://example.com/video.mp4 或普通网页地址"));
    fileNameText_->SetHint(Text("不含扩展名；重名时自动追加 -1、-2"));
    startButton_->SetLabel(Text("开始下载"));
    browseButton_->SetLabel(Text("浏览…"));
    cancelButton_->SetLabel(Text("取消选中任务"));
    errorButton_->SetLabel(Text("查看错误"));

    const std::array<const char*, 7> columns = {
        "文件名", "状态", "进度", "已下载 / 总大小", "速度", "剩余时间", "进程 PID"
    };
    for (size_t index = 0; index < columns.size(); ++index) {
        wxListItem column;
        column.SetMask(wxLIST_MASK_TEXT);
        column.SetText(Text(columns[index]));
        taskList_->SetColumn(static_cast<long>(index), column);
    }
    if (auto* menuBar = GetMenuBar(); menuBar != nullptr) {
        if (menuBar->GetMenuCount() > 0) {
            menuBar->SetMenuLabel(0, Text("语言(&L)"));
        }
        if (menuBar->GetMenuCount() > 1) {
            menuBar->SetMenuLabel(1, Text("视频裁剪(&V)"));
        }
        menuBar->SetLabel(kVideoEditorMenuId, Text("打开视频裁剪窗口…"));
    }
    GetStatusBar()->SetStatusText(Text("仅下载你有权访问和保存的媒体内容。"));
    CheckTools(false);
    UpdateSelectionLabel();

    taskSequences_.clear();
    for (const auto& task : manager_.GetTasks()) {
        UpdateTaskRow(task);
    }
    Layout();
    Refresh();
}

void MainFrame::OnLanguage(wxCommandEvent& event) {
    const auto language = event.GetId() == kLanguageEnglishId ? UiLanguage::English : UiLanguage::ChineseSimplified;
    if (I18n::GetLanguage() == language) {
        return;
    }
    I18n::SetLanguage(language);
    config_.SetLanguage(I18n::GetLanguageCode());
    std::string configError;
    if (!config_.Save(&configError)) {
        logger_.Warning("保存语言配置失败：" + configError);
    }
    ApplyTranslations();
}

void MainFrame::CheckTools(bool showMissingWarning) {
    const bool hasYtDlp = tools_.HasYtDlp();
    const bool hasFfmpeg = tools_.HasFfmpeg();
    const bool hasFfprobe = tools_.HasFfprobe();
    startButton_->Enable(hasYtDlp);

    wxString message;
    if (hasYtDlp) {
        const auto version = ToolLocator::QueryYtDlpVersion(tools_.ytDlp);
        message = Text("yt-dlp 已就绪");
        if (!version.empty()) {
            message += " (" + FromUtf8(version) + ")";
        }
        logger_.Info("yt-dlp 检测成功，版本：" + (version.empty() ? std::string("未知") : version));
    } else {
        message = Text("缺少 yt-dlp.exe，下载已禁用");
        logger_.Error("未找到 yt-dlp.exe：" + tools_.ytDlp.u8string());
    }
    if (hasFfmpeg && hasFfprobe) {
        message += " | " + Text("FFmpeg/FFprobe 已就绪");
        logger_.Info("FFmpeg 与 FFprobe 检测成功。");
    } else {
        message += " | " + Text("FFmpeg 配套不完整，部分任务可能失败");
        logger_.Warning("FFmpeg 或 FFprobe 缺失，仍允许不需要后处理的直链任务。");
    }
    toolStatus_->SetLabel(message);
    toolStatus_->Wrap(650);
    if (!hasYtDlp && showMissingWarning) {
        wxMessageBox(Text("请将 yt-dlp.exe 放在 MediaDownloader.exe 同一目录后重新启动程序。"),
                     Text("下载工具缺失"), wxOK | wxICON_WARNING, this);
    }
}

bool MainFrame::ReadValidatedUrl(wxString& url) {
    url = urlText_->GetValue();
    url.Trim(true).Trim(false);
    const auto lower = url.Lower();
    const bool http = lower.StartsWith("http://");
    const bool https = lower.StartsWith("https://");
    const size_t schemeLength = https ? 8 : 7;
    if ((!http && !https) || url.size() <= schemeLength || ContainsWhitespace(url)) {
        wxMessageBox(Text("请输入一个有效、不含空白的 HTTP/HTTPS 媒体 URL。"), Text("输入检查"),
                     wxOK | wxICON_INFORMATION, this);
        urlText_->SetFocus();
        return false;
    }
    return true;
}

void MainFrame::OnStart(wxCommandEvent&) {
    wxString url;
    if (!ReadValidatedUrl(url)) {
        return;
    }
    const std::string urlUtf8 = ToUtf8(url);

    // 直链（.mp4/.m3u8 等）直接下载；普通网页先探测，再让用户选择格式。
    if (IsDirectMediaUrl(url)) {
        logger_.Info("识别为直链，直接下载：" + urlUtf8);
        StartDownload(url);
        return;
    }
    if (hasPendingSelection_ && pendingUrl_ == urlUtf8) {
        logger_.Info("沿用已选择的格式直接下载：" + urlUtf8);
        StartDownload(url);
        return;
    }
    if (probing_.load()) {
        logger_.Info("探测进行中，忽略重复的下载请求：" + urlUtf8);
        return;
    }
    logger_.Info("识别为普通 URL，先探测视频信息：" + urlUtf8);
    downloadAfterProbe_ = true;
    if (!StartProbe(urlUtf8, false)) {
        downloadAfterProbe_ = false;
    }
}

bool MainFrame::StartDownload(const wxString& url) {
    wxString directoryValue = directoryText_->GetValue();
    directoryValue.Trim(true).Trim(false);
    if (directoryValue.empty()) {
        wxMessageBox(Text("请选择保存目录。"), Text("输入检查"), wxOK | wxICON_INFORMATION, this);
        return false;
    }
    const auto directory = std::filesystem::u8path(ToUtf8(directoryValue));
    std::error_code ec;
    std::filesystem::create_directories(directory, ec);
    if (ec || !std::filesystem::is_directory(directory, ec)) {
        wxMessageBox(Text("保存目录不存在且无法创建，请检查路径和权限。"), Text("目录不可用"),
                     wxOK | wxICON_ERROR, this);
        return false;
    }
    const auto probe = directory / (".md-write-test-" + std::to_string(wxGetProcessId()) + ".tmp");
    {
        std::ofstream output(probe, std::ios::binary | std::ios::trunc);
        if (!output.is_open()) {
            wxMessageBox(Text("保存目录不可写，请选择其他目录。"), Text("目录不可用"), wxOK | wxICON_ERROR, this);
            return false;
        }
        output << "test";
    }
    std::filesystem::remove(probe, ec);

    wxString fileName = fileNameText_->GetValue();
    fileName.Trim(true).Trim(false);
    std::string validationError;
    if (!ValidateRequestedFileName(ToUtf8(fileName), validationError)) {
        wxMessageBox(Text(validationError), Text("文件名不可用"), wxOK | wxICON_INFORMATION, this);
        fileNameText_->SetFocus();
        return false;
    }

    DownloadRequest request;
    request.url = ToUtf8(url);
    request.saveDirectory = directory;
    request.requestedFileName = ToUtf8(fileName);
    if (hasPendingSelection_ && pendingUrl_ == request.url) {
        request.options = pendingOptions_;
        request.network = pendingNetwork_;
    } else {
        const auto attempts = BuildNetworkAttempts(config_.GetProxyHost(), config_.GetProxyPort(),
                                                   config_.GetCookies());
        if (!attempts.empty()) {
            request.network = attempts.front();
        }
    }

    manager_.AddTask(request);
    config_.SetLastSaveDirectory(directory);
    std::string configError;
    if (!config_.Save(&configError)) {
        logger_.Warning("保存配置失败：" + configError);
    }
    hasPendingSelection_ = false;
    pendingUrl_.clear();
    pendingFormatLabel_.clear();
    urlText_->Clear();
    fileNameText_->Clear();
    UpdateSelectionLabel();
    urlText_->SetFocus();
    manager_.Tick();
    return true;
}

void MainFrame::HandleProbeFailure(const wxString& message) {
    if (!downloadAfterProbe_) {
        wxMessageBox(message, Text("探测失败"), wxOK | wxICON_ERROR, this);
        return;
    }
    // 由“开始下载”触发的探测失败时，保留原来“直接交给 yt-dlp 下载”的能力。
    downloadAfterProbe_ = false;
    const wxString question = message + "\n\n" + Text("是否仍按 yt-dlp 默认格式直接下载？");
    if (wxMessageBox(question, Text("探测失败"), wxYES_NO | wxICON_WARNING, this) == wxYES) {
        StartDownload(FromUtf8(probingUrl_));
    }
}

bool MainFrame::StartProbe(const std::string& url, bool forceRefresh) {
    if (probing_.exchange(true)) {
        return false;
    }
    probingUrl_ = url;

    if (!forceRefresh) {
        if (const ProbeResult* cached = probeCache_.Find(url)) {
            probing_.store(false);
            logger_.Info("使用缓存的探测结果：" + url);
            ShowProbeDialog(*cached, true);
            return true;
        }
    }

    GetStatusBar()->SetStatusText(Text("正在探测视频信息，请稍候…"));
    logger_.Info("开始探测：" + probingUrl_);

    const auto attempts = BuildNetworkAttempts(config_.GetProxyHost(), config_.GetProxyPort(),
                                               config_.GetCookies());
    const auto tools = tools_;
    const std::string urlUtf8 = probingUrl_;
    JoinProbeThread();
    try {
        probeThread_ = std::thread([this, urlUtf8, attempts, tools] {
            VideoProbe probe(tools);
            ProbeResult result = probe.Probe(urlUtf8, attempts);
            if (closing_.load()) {
                return;
            }
            auto* event = new wxThreadEvent(mdEVT_PROBE_DONE);
            event->SetPayload(result);
            wxQueueEvent(this, event);
        });
    } catch (const std::exception& exception) {
        probing_.store(false);
        GetStatusBar()->SetStatusText(Text("仅下载你有权访问和保存的媒体内容。"));
        logger_.Error(std::string("创建探测线程失败：") + exception.what());
        HandleProbeFailure(Text("无法启动探测线程。"));
        return false;
    }
    return true;
}

void MainFrame::OnProbeDone(wxThreadEvent& event) {
    probing_.store(false);
    GetStatusBar()->SetStatusText(Text("仅下载你有权访问和保存的媒体内容。"));

    const auto result = event.GetPayload<ProbeResult>();
    if (!result.ok) {
        logger_.Error("探测失败：" + result.errorMessage);
        wxString message = Text(result.errorMessage);
        if (!result.hint.empty()) {
            message += "\n\n" + Text(result.hint);
        }
        HandleProbeFailure(message);
        return;
    }
    logger_.Info("探测成功：" + result.title + "，格式 " + std::to_string(result.formats.size()) +
                 " 个，字幕 " + std::to_string(result.subtitles.size()) + " 条，代理 " +
                 result.usedNetwork.DescribeProxy() + "，" + result.usedNetwork.DescribeCookies());

    probeCache_.Put(probingUrl_, result, NowEpochMs());
    if (!probeCache_.Save()) {
        logger_.Warning("保存探测缓存失败。");
    }
    ShowProbeDialog(result, false);
}

void MainFrame::ShowProbeDialog(const ProbeResult& result, bool fromCache) {
    wxString cachedAtText;
    if (fromCache) {
        const auto cachedAtMs = probeCache_.GetCachedAtMs(probingUrl_);
        if (cachedAtMs > 0) {
            cachedAtText = wxDateTime(static_cast<time_t>(cachedAtMs / 1000)).Format("%Y-%m-%d %H:%M");
        } else {
            cachedAtText = "-";
        }
    }

    ProbeDialog dialog(this, result, tools_.HasFfmpeg(), fromCache, cachedAtText);
    const int response = dialog.ShowModal();
    if (response == ProbeDialog::RefreshResultId()) {
        // 重新探测：downloadAfterProbe_ 保持不变，探测完成后仍然继续下载。
        StartProbe(probingUrl_, true);
        return;
    }
    if (response != wxID_OK) {
        downloadAfterProbe_ = false;
        return;
    }
    pendingOptions_ = dialog.GetSelection();
    pendingNetwork_ = result.usedNetwork;
    pendingFormatLabel_ = dialog.GetFormatLabel();
    pendingUrl_ = probingUrl_;
    hasPendingSelection_ = true;
    ApplySuggestedFileName(result.title);
    UpdateSelectionLabel();
    const bool startNow = downloadAfterProbe_;
    downloadAfterProbe_ = false;
    if (startNow) {
        StartDownload(FromUtf8(probingUrl_));
    } else {
        startButton_->SetFocus();
    }
}

void MainFrame::ApplySuggestedFileName(const std::string& title) {
    const auto sanitized = SanitizeFileName(title);
    fileNameText_->SetValue(FromUtf8(sanitized));
    logger_.Info("已按视频标题填入文件名：" + sanitized);
}

void MainFrame::OnUrlChanged(wxCommandEvent&) {
    if (!hasPendingSelection_) {
        return;
    }
    wxString url = urlText_->GetValue();
    url.Trim(true).Trim(false);
    if (ToUtf8(url) != pendingUrl_) {
        hasPendingSelection_ = false;
        UpdateSelectionLabel();
    }
}

void MainFrame::UpdateSelectionLabel() {
    if (selectionLabel_ == nullptr) {
        return;
    }
    if (!hasPendingSelection_) {
        selectionLabel_->SetLabel(Text("直链（.mp4/.m3u8 等）直接下载；普通网页会先探测并让你选择格式。"));
        return;
    }
    wxString label = Text("已选择格式：") + FromUtf8(pendingFormatLabel_) + "   |   " + Text("字幕：");
    if (pendingOptions_.subtitleLanguages.empty()) {
        label += Text("无");
    } else {
        for (size_t index = 0; index < pendingOptions_.subtitleLanguages.size(); ++index) {
            if (index > 0) {
                label += ", ";
            }
            label += FromUtf8(pendingOptions_.subtitleLanguages[index]);
        }
    }
    selectionLabel_->SetLabel(label);
}

void MainFrame::JoinProbeThread() {
    if (probeThread_.joinable()) {
        probeThread_.join();
    }
}

void MainFrame::OnBrowse(wxCommandEvent&) {
    wxDirDialog dialog(this, Text("选择媒体保存目录"), directoryText_->GetValue(),
                       wxDD_DEFAULT_STYLE | wxDD_DIR_MUST_EXIST);
    if (dialog.ShowModal() == wxID_OK) {
        directoryText_->SetValue(dialog.GetPath());
    }
}

std::optional<std::uint64_t> MainFrame::GetSelectedTaskId() const {
    const long row = taskList_->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
    if (row < 0) {
        return std::nullopt;
    }
    for (const auto& [id, taskRow] : taskRows_) {
        if (taskRow == row) {
            return id;
        }
    }
    return std::nullopt;
}

void MainFrame::OnCancel(wxCommandEvent&) {
    const auto selected = GetSelectedTaskId();
    if (selected) {
        manager_.CancelTask(*selected);
    }
}

void MainFrame::OnShowError(wxCommandEvent&) {
    const auto selected = GetSelectedTaskId();
    if (!selected) {
        return;
    }
    const auto task = manager_.GetTask(*selected);
    if (!task || (task->errorMessage.empty() && task->warningMessage.empty())) {
        wxMessageBox(Text("该任务没有可显示的错误信息。"), Text("任务详情"), wxOK | wxICON_INFORMATION, this);
        return;
    }
    wxString message;
    if (!task->errorMessage.empty()) {
        message = Text(task->errorMessage);
    }
    if (!task->warningMessage.empty()) {
        if (!message.empty()) {
            message += "\n\n";
        }
        message += Text(task->warningMessage);
    }
    const bool isError = !task->errorMessage.empty();
    wxMessageBox(message, Text(isError ? "任务失败原因" : "任务警告"),
                 wxOK | (isError ? wxICON_ERROR : wxICON_WARNING), this);
}

bool MainFrame::ResolveEditableSource(std::uint64_t taskId, std::filesystem::path& source) {
    const auto task = manager_.GetTask(taskId);
    if (!task) {
        return false;
    }
    if (!IsTerminalStatus(task->status)) {
        wxMessageBox(Text("任务尚未结束，请等待下载完成后再裁剪。"), Text("视频裁剪"),
                     wxOK | wxICON_INFORMATION, this);
        return false;
    }
    if (task->outputFilePath.empty()) {
        wxMessageBox(Text("该任务没有可编辑的文件。"), Text("视频裁剪"),
                     wxOK | wxICON_INFORMATION, this);
        return false;
    }
    std::error_code error;
    std::filesystem::path candidate = std::filesystem::u8path(task->outputFilePath);
    if (!std::filesystem::is_regular_file(candidate, error)) {
        // 任务记录的文件不在了：按“保存目录 + 解析出的文件名”再试一次。
        std::filesystem::path fallback;
        if (!task->saveDirectory.empty() && !task->resolvedFileName.empty()) {
            fallback = std::filesystem::u8path(task->saveDirectory) /
                       std::filesystem::u8path(task->resolvedFileName + ".mp4");
        }
        if (fallback.empty() || !std::filesystem::is_regular_file(fallback, error)) {
            logger_.Warning("视频裁剪：文件不存在 " + task->outputFilePath);
            wxMessageBox(Text("文件不存在：") + "\n" + FromUtf8(task->outputFilePath), Text("视频裁剪"),
                         wxOK | wxICON_WARNING, this);
            return false;
        }
        candidate = fallback;
    }
    source = candidate;
    return true;
}

void MainFrame::OpenVideoEditor(const std::filesystem::path& source) {
    if (!IsSupportedEditSource(source)) {
        wxMessageBox(Text("目前仅支持 mp4 格式的视频文件。"), Text("视频裁剪"),
                     wxOK | wxICON_INFORMATION, this);
        return;
    }
    if (!tools_.HasFfprobe()) {
        wxMessageBox(Text("未找到 ffprobe.exe，无法读取视频信息。"), Text("视频裁剪"),
                     wxOK | wxICON_WARNING, this);
        return;
    }
    const MediaInfo info = ProbeMediaFile(tools_.ffprobe, source);
    if (!info.ok) {
        logger_.Error("读取视频信息失败：" + source.u8string() + "；" + info.errorMessage);
        wxMessageBox(Text(info.errorMessage), Text("无法打开视频编辑窗口"), wxOK | wxICON_ERROR, this);
        return;
    }
    logger_.Info("打开视频裁剪窗口：" + source.u8string() + "，时长 " + FormatTimeLabel(info.duration) + "。");
    VideoEditorDialog dialog(this, source, info, tools_, &logger_);
    dialog.ShowModal();
}

void MainFrame::OnTaskActivated(wxListEvent&) {
    const auto selected = GetSelectedTaskId();
    if (!selected) {
        return;
    }
    std::filesystem::path source;
    if (ResolveEditableSource(*selected, source)) {
        OpenVideoEditor(source);
    }
}

void MainFrame::OnOpenVideoEditor(wxCommandEvent&) {
    const auto selected = GetSelectedTaskId();
    if (selected) {
        std::filesystem::path source;
        if (ResolveEditableSource(*selected, source)) {
            OpenVideoEditor(source);
        }
        return;
    }
    // 菜单进入且没有选中任务：让用户自己挑一个 mp4 文件。
    wxFileDialog dialog(this, Text("选择要裁剪的 MP4 视频"), directoryText_->GetValue(), wxString(),
                        Text("MP4 视频 (*.mp4)|*.mp4"), wxFD_OPEN | wxFD_FILE_MUST_EXIST);
    if (dialog.ShowModal() != wxID_OK) {
        return;
    }
    OpenVideoEditor(std::filesystem::u8path(ToUtf8(dialog.GetPath())));
}

void MainFrame::OnTaskUpdate(wxThreadEvent& event) {
    UpdateTaskRow(event.GetPayload<DownloadTaskSnapshot>());
}

void MainFrame::UpdateTaskRow(const DownloadTaskSnapshot& task) {
    const auto sequence = taskSequences_.find(task.id);
    if (sequence != taskSequences_.end() && task.eventSequence < sequence->second) {
        return;
    }
    taskSequences_[task.id] = task.eventSequence;
    auto rowIt = taskRows_.find(task.id);
    int row;
    if (rowIt == taskRows_.end()) {
        for (auto& [id, existingRow] : taskRows_) {
            ++existingRow;
        }
        row = 0;
        taskList_->InsertItem(row, "");
        taskRows_[task.id] = row;
    } else {
        row = rowIt->second;
    }
    const auto& baseName = task.resolvedFileName.empty() ? task.requestedFileName : task.resolvedFileName;
    taskList_->SetItem(row, 0, FromUtf8(baseName));
    taskList_->SetItem(row, 1, StatusText(task));

    wxString progress = Text("未知");
    if (task.status == DownloadStatus::Completed) {
        progress = "100%";
    } else if (task.progressKnown) {
        progress = wxString::Format("%.1f%%", task.progress);
    }
    taskList_->SetItem(row, 2, progress);
    wxString size = FormatBytes(task.downloadedBytes);
    if (task.totalBytes > 0) {
        size += " / " + FormatBytes(task.totalBytes);
    }
    taskList_->SetItem(row, 3, size);
    const wxString speed = task.speedBytesPerSecond > 0.0 && !IsTerminalStatus(task.status)
        ? FormatBytes(static_cast<std::int64_t>(task.speedBytesPerSecond)) + "/s"
        : wxString("-");
    const wxString eta = task.status == DownloadStatus::Downloading ? FormatEta(task.etaSeconds) : wxString("-");
    const wxString process = task.processId > 0 ? wxString::Format("%ld", task.processId) : wxString("-");
    taskList_->SetItem(row, 4, speed);
    taskList_->SetItem(row, 5, eta);
    taskList_->SetItem(row, 6, process);
    if (task.status == DownloadStatus::Failed) {
        taskList_->SetItemTextColour(row, ui::Fail());
    } else {
        taskList_->SetItemTextColour(row, ui::TextPrimary());
    }
    wxListEvent selectionEvent;
    OnListSelection(selectionEvent);
}

void MainFrame::OnTimer(wxTimerEvent&) {
    manager_.Tick();
}

void MainFrame::OnListSelection(wxListEvent&) {
    const auto selected = GetSelectedTaskId();
    if (!selected) {
        cancelButton_->Disable();
        errorButton_->Disable();
        return;
    }
    const auto task = manager_.GetTask(*selected);
    cancelButton_->Enable(task && !IsTerminalStatus(task->status) && task->status != DownloadStatus::Cancelling);
    errorButton_->Enable(task && (!task->errorMessage.empty() || !task->warningMessage.empty()));
}

void MainFrame::OnClose(wxCloseEvent&) {
    if (closing_.exchange(true)) {
        return;
    }
    timer_.Stop();
    manager_.SetEventSink({});
    logger_.Info("主窗口关闭，正在清理下载进程。");
    manager_.Shutdown();
    JoinProbeThread();
    std::string configError;
    if (!config_.Save(&configError)) {
        logger_.Warning("退出时保存配置失败：" + configError);
    }
    Destroy();
}

} // namespace md
