#pragma once

#include "NetworkOptions.h"
#include "ToolLocator.h"

#include <cstdint>
#include <string>
#include <vector>

namespace md {

struct ProbeFormat {
    std::string formatId;
    std::string ext;
    int width{0};
    int height{0};
    double fps{0.0};
    std::string vcodec;
    std::string acodec;
    double tbr{0.0};
    std::int64_t filesize{0};
    std::string formatNote;
    std::string language;
    std::string protocol;
    int languagePreference{0};
    bool hasVideo{false};
    bool hasAudio{false};

    std::string ResolutionLabel() const;   // "1080p" or "仅音频"
    std::string CodecLabel() const;        // "H.264", "VP9", "AV1", ...
    std::string FormatSelector() const;    // "<id>" or "<id>+bestaudio"
};

struct ProbeSubtitle {
    std::string code;
    std::string name;
    bool automatic{false};
};

struct ProbeResult {
    bool ok{false};
    std::string errorMessage;
    std::string hint;  // localized-friendly follow-up advice shown under the error
    std::string title;
    std::string uploader;
    std::string uploadDate;
    double duration{0.0};
    std::int64_t viewCount{0};
    std::vector<ProbeFormat> formats;
    std::vector<ProbeSubtitle> subtitles;
    NetworkOptions usedNetwork;
};

class VideoProbe {
public:
    explicit VideoProbe(ToolPaths tools);

    // Tries each network attempt in order and returns the first usable result.
    ProbeResult Probe(const std::string& url, const std::vector<NetworkOptions>& attempts) const;

    static std::vector<std::string> BuildArguments(const std::string& url, const NetworkOptions& network);
    static bool ParseMetadata(const std::string& json, ProbeResult& result, std::string& error);
    static int SelectDefaultFormatIndex(const std::vector<ProbeFormat>& formats, bool preferMuxedAudio);
    static std::vector<std::string> SelectDefaultSubtitleCodes(const std::vector<ProbeSubtitle>& subtitles);

private:
    ToolPaths tools_;
};

} // namespace md
