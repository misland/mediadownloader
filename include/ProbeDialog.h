#pragma once

#include "DownloadOptions.h"
#include "UiTheme.h"
#include "VideoProbe.h"

#include <wx/checklst.h>
#include <wx/dialog.h>
#include <wx/listctrl.h>

#include <string>
#include <vector>

namespace md {

// Modal dialog that lists the probed resolutions and subtitles.
// Subtitles are multi-select and default to English.
class ProbeDialog final : public wxDialog {
public:
    // Returned by ShowModal() when the user asks for a fresh probe.
    static int RefreshResultId() { return wxID_HIGHEST + 301; }

    ProbeDialog(wxWindow* parent, const ProbeResult& result, bool ffmpegAvailable,
                bool fromCache = false, const wxString& cachedAtText = wxEmptyString);

    // Valid after the dialog returned wxID_OK.
    const DownloadOptions& GetSelection() const { return selection_; }
    const std::string& GetFormatLabel() const { return formatLabel_; }

private:
    ui::ThemedList* formatList_{nullptr};
    wxCheckListBox* subtitleList_{nullptr};
    std::vector<ProbeFormat> formats_;
    std::vector<ProbeSubtitle> subtitles_;
    DownloadOptions selection_;
    std::string formatLabel_;

    void OnOk(wxCommandEvent& event);
    void OnRefresh(wxCommandEvent& event);
};

} // namespace md
