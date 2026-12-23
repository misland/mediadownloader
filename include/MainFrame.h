#pragma once

#include "AppConfig.h"
#include "AppLogger.h"
#include "DownloadManager.h"
#include "DownloadOptions.h"
#include "NetworkOptions.h"
#include "ProbeCache.h"
#include "ToolLocator.h"
#include "UiTheme.h"
#include "VideoProbe.h"

#include <atomic>
#include <filesystem>
#include <map>
#include <thread>
#include <wx/wx.h>
#include <wx/listctrl.h>
#include <wx/timer.h>

namespace md {

wxDECLARE_EVENT(mdEVT_TASK_UPDATE, wxThreadEvent);
wxDECLARE_EVENT(mdEVT_PROBE_DONE, wxThreadEvent);

class MainFrame final : public wxFrame {
public:
    explicit MainFrame(const std::filesystem::path& executablePath);
    ~MainFrame() override;

private:
    AppLogger logger_;
    AppConfig config_;
    ProbeCache probeCache_;
    ToolPaths tools_;
    DownloadManager manager_;

    wxTextCtrl* urlText_{nullptr};
    wxTextCtrl* directoryText_{nullptr};
    wxTextCtrl* fileNameText_{nullptr};
    wxStaticText* urlLabel_{nullptr};
    wxStaticText* directoryLabel_{nullptr};
    wxStaticText* fileNameLabel_{nullptr};
    wxStaticText* concurrencyLabel_{nullptr};
    wxStaticText* selectionLabel_{nullptr};
    ui::ThemedButton* browseButton_{nullptr};
    ui::ThemedButton* startButton_{nullptr};
    ui::ThemedButton* cancelButton_{nullptr};
    ui::ThemedButton* errorButton_{nullptr};
    ui::ThemedList* taskList_{nullptr};
    wxStaticText* toolStatus_{nullptr};
    wxTimer timer_;
    std::map<std::uint64_t, int> taskRows_;
    std::map<std::uint64_t, std::uint64_t> taskSequences_;
    std::atomic<bool> closing_{false};

    std::thread probeThread_;
    std::atomic<bool> probing_{false};
    std::string probingUrl_;
    bool hasPendingSelection_{false};
    std::string pendingUrl_;
    std::string pendingFormatLabel_;
    DownloadOptions pendingOptions_;
    NetworkOptions pendingNetwork_;
    // 由“开始下载”触发的探测：用户选好格式后直接开始下载，不再等待第二次点击。
    bool downloadAfterProbe_{false};

    void BuildUi();
    void ApplyAppIcon();
    void ApplyTranslations();
    void CheckTools(bool showMissingWarning = true);
    void OnStart(wxCommandEvent&);
    void OnProbeDone(wxThreadEvent& event);
    bool StartProbe(const std::string& url, bool forceRefresh);
    void ShowProbeDialog(const ProbeResult& result, bool fromCache);
    void HandleProbeFailure(const wxString& message);
    bool StartDownload(const wxString& url);
    void ApplySuggestedFileName(const std::string& title);
    void OnUrlChanged(wxCommandEvent&);
    void OnLanguage(wxCommandEvent&);
    void OnBrowse(wxCommandEvent&);
    void OnCancel(wxCommandEvent&);
    void OnShowError(wxCommandEvent&);
    void OnTaskActivated(wxListEvent& event);
    void OnOpenVideoEditor(wxCommandEvent& event);
    bool ResolveEditableSource(std::uint64_t taskId, std::filesystem::path& source);
    void OpenVideoEditor(const std::filesystem::path& source);
    void OnTaskUpdate(wxThreadEvent& event);
    void OnTimer(wxTimerEvent&);
    void OnClose(wxCloseEvent& event);
    void OnListSelection(wxListEvent&);
    std::optional<std::uint64_t> GetSelectedTaskId() const;
    void UpdateTaskRow(const DownloadTaskSnapshot& task);
    void UpdateSelectionLabel();
    void JoinProbeThread();
    bool ReadValidatedUrl(wxString& url);
};

} // namespace md
