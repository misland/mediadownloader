#include "MainFrame.h"
#include "I18n.h"
#include "ToolLocator.h"

#include <wx/wx.h>

namespace {

class MediaDownloaderApp final : public wxApp {
public:
    bool OnInit() override {
        SetAppName("MediaDownloader");
        SetVendorName("MediaDownloader");
        try {
            auto* frame = new md::MainFrame(md::ToolLocator::GetExecutablePath());
            frame->Centre();
            frame->Show();
            return true;
        } catch (const std::exception& exception) {
            const wxString message =
                md::I18n::Text("程序启动失败：") + md::I18n::FromUtf8OrLocal(exception.what());
            wxMessageBox(message, "MediaDownloader", wxOK | wxICON_ERROR);
            return false;
        }
    }
};

} // namespace

wxIMPLEMENT_APP(MediaDownloaderApp);
