#include "ProbeCache.h"

#include "JsonValue.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>
#include <vector>

namespace md {
namespace {

std::string EscapeJson(const std::string& value) {
    std::string result;
    result.reserve(value.size() + 8);
    for (const unsigned char c : value) {
        switch (c) {
        case '"':
            result += "\\\"";
            break;
        case '\\':
            result += "\\\\";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            if (c < 0x20) {
                static const char* digits = "0123456789abcdef";
                result += "\\u00";
                result.push_back(digits[(c >> 4) & 0xF]);
                result.push_back(digits[c & 0xF]);
            } else {
                result.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return result;
}

void AppendString(std::ostringstream& out, const char* key, const std::string& value, bool comma = true) {
    out << "\"" << key << "\":\"" << EscapeJson(value) << "\"" << (comma ? "," : "");
}

void AppendNumber(std::ostringstream& out, const char* key, double value, bool comma = true) {
    out << "\"" << key << "\":" << value << (comma ? "," : "");
}

void AppendInteger(std::ostringstream& out, const char* key, std::int64_t value, bool comma = true) {
    out << "\"" << key << "\":" << value << (comma ? "," : "");
}

void AppendBool(std::ostringstream& out, const char* key, bool value, bool comma = true) {
    out << "\"" << key << "\":" << (value ? "true" : "false") << (comma ? "," : "");
}

std::string SerializeEntry(const std::string& url, const ProbeResult& result, std::int64_t cachedAtMs) {
    std::ostringstream out;
    out << "{";
    AppendString(out, "url", url);
    AppendInteger(out, "cached_at_ms", cachedAtMs);
    AppendString(out, "title", result.title);
    AppendString(out, "uploader", result.uploader);
    AppendString(out, "upload_date", result.uploadDate);
    AppendNumber(out, "duration", result.duration);
    AppendInteger(out, "view_count", result.viewCount);
    AppendString(out, "proxy", result.usedNetwork.proxy);
    AppendString(out, "cookies_browser", result.usedNetwork.cookiesBrowser);
    AppendString(out, "cookies_file", result.usedNetwork.cookiesFile);

    out << "\"formats\":[";
    for (size_t index = 0; index < result.formats.size(); ++index) {
        const auto& format = result.formats[index];
        if (index > 0) {
            out << ",";
        }
        out << "{";
        AppendString(out, "format_id", format.formatId);
        AppendString(out, "ext", format.ext);
        AppendInteger(out, "width", format.width);
        AppendInteger(out, "height", format.height);
        AppendNumber(out, "fps", format.fps);
        AppendString(out, "vcodec", format.vcodec);
        AppendString(out, "acodec", format.acodec);
        AppendNumber(out, "tbr", format.tbr);
        AppendInteger(out, "filesize", format.filesize);
        AppendString(out, "format_note", format.formatNote);
        AppendString(out, "language", format.language);
        AppendString(out, "protocol", format.protocol);
        AppendInteger(out, "language_preference", format.languagePreference);
        AppendBool(out, "has_video", format.hasVideo);
        AppendBool(out, "has_audio", format.hasAudio, false);
        out << "}";
    }
    out << "],";

    out << "\"subtitles\":[";
    for (size_t index = 0; index < result.subtitles.size(); ++index) {
        const auto& subtitle = result.subtitles[index];
        if (index > 0) {
            out << ",";
        }
        out << "{";
        AppendString(out, "code", subtitle.code);
        AppendString(out, "name", subtitle.name);
        AppendBool(out, "automatic", subtitle.automatic, false);
        out << "}";
    }
    out << "]";
    out << "}";
    return out.str();
}

ProbeFormat ReadFormat(const JsonValue& value) {
    ProbeFormat format;
    format.formatId = value.GetString("format_id");
    format.ext = value.GetString("ext");
    format.width = static_cast<int>(value.GetNumber("width", 0));
    format.height = static_cast<int>(value.GetNumber("height", 0));
    format.fps = value.GetNumber("fps", 0.0);
    format.vcodec = value.GetString("vcodec");
    format.acodec = value.GetString("acodec");
    format.tbr = value.GetNumber("tbr", 0.0);
    if (const JsonValue* size = value.Find("filesize")) {
        format.filesize = size->AsInteger(0);
    }
    format.formatNote = value.GetString("format_note");
    format.language = value.GetString("language");
    format.protocol = value.GetString("protocol");
    if (const JsonValue* preference = value.Find("language_preference")) {
        format.languagePreference = static_cast<int>(preference->AsNumber(0));
    }
    format.hasVideo = value.Find("has_video") != nullptr && value.Find("has_video")->AsBool(false);
    format.hasAudio = value.Find("has_audio") != nullptr && value.Find("has_audio")->AsBool(false);
    return format;
}

} // namespace

ProbeCache::ProbeCache(std::filesystem::path primaryPath, std::filesystem::path fallbackPath)
    : primaryPath_(std::move(primaryPath)), fallbackPath_(std::move(fallbackPath)) {}

bool ProbeCache::Load() {
    entries_.clear();
    std::ifstream input(primaryPath_, std::ios::binary);
    if (!input.is_open()) {
        return false;
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    const std::string text = buffer.str();

    JsonValue root;
    std::string error;
    if (!JsonValue::Parse(text, root, error) || !root.IsObject()) {
        return false;
    }
    const JsonValue* entries = root.Find("entries");
    if (entries == nullptr || !entries->IsArray()) {
        return false;
    }
    for (const JsonValue& item : entries->Items()) {
        if (!item.IsObject()) {
            continue;
        }
        const std::string url = item.GetString("url");
        if (url.empty()) {
            continue;
        }
        Entry entry;
        entry.cachedAtMs = item.Find("cached_at_ms") != nullptr ? item.Find("cached_at_ms")->AsInteger(0) : 0;
        entry.result.ok = true;
        entry.result.title = item.GetString("title");
        entry.result.uploader = item.GetString("uploader");
        entry.result.uploadDate = item.GetString("upload_date");
        entry.result.duration = item.GetNumber("duration", 0.0);
        if (const JsonValue* views = item.Find("view_count")) {
            entry.result.viewCount = views->AsInteger(0);
        }
        entry.result.usedNetwork.proxy = item.GetString("proxy");
        entry.result.usedNetwork.cookiesBrowser = item.GetString("cookies_browser");
        entry.result.usedNetwork.cookiesFile = item.GetString("cookies_file");
        if (const JsonValue* formats = item.Find("formats")) {
            if (formats->IsArray()) {
                for (const JsonValue& format : formats->Items()) {
                    if (format.IsObject()) {
                        entry.result.formats.push_back(ReadFormat(format));
                    }
                }
            }
        }
        if (const JsonValue* subtitles = item.Find("subtitles")) {
            if (subtitles->IsArray()) {
                for (const JsonValue& subtitle : subtitles->Items()) {
                    if (!subtitle.IsObject()) {
                        continue;
                    }
                    ProbeSubtitle parsed;
                    parsed.code = subtitle.GetString("code");
                    parsed.name = subtitle.GetString("name");
                    if (const JsonValue* automatic = subtitle.Find("automatic")) {
                        parsed.automatic = automatic->AsBool(false);
                    }
                    if (!parsed.code.empty()) {
                        entry.result.subtitles.push_back(parsed);
                    }
                }
            }
        }
        if (!entry.result.formats.empty()) {
            entries_[url] = std::move(entry);
        }
    }
    return true;
}

bool ProbeCache::WriteTo(const std::filesystem::path& path) const {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    const auto temporary = path.string() + ".tmp";
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output.is_open()) {
            return false;
        }
        output << "{\"version\":1,\"entries\":[";
        bool first = true;
        for (const auto& [url, entry] : entries_) {
            if (!first) {
                output << ",";
            }
            first = false;
            output << SerializeEntry(url, entry.result, entry.cachedAtMs);
        }
        output << "]}";
        output.flush();
        if (!output.good()) {
            return false;
        }
    }
    std::filesystem::rename(temporary, path, ec);
    if (ec) {
        std::filesystem::remove(path, ec);
        ec.clear();
        std::filesystem::rename(temporary, path, ec);
    }
    if (ec) {
        std::filesystem::remove(temporary, ec);
        return false;
    }
    return true;
}

bool ProbeCache::Save() const {
    if (WriteTo(primaryPath_)) {
        return true;
    }
    if (!fallbackPath_.empty() && fallbackPath_ != primaryPath_) {
        return WriteTo(fallbackPath_);
    }
    return false;
}

const ProbeResult* ProbeCache::Find(const std::string& url) const {
    const auto it = entries_.find(url);
    return it == entries_.end() ? nullptr : &it->second.result;
}

std::int64_t ProbeCache::GetCachedAtMs(const std::string& url) const {
    const auto it = entries_.find(url);
    return it == entries_.end() ? 0 : it->second.cachedAtMs;
}

void ProbeCache::Put(const std::string& url, const ProbeResult& result, std::int64_t cachedAtMs) {
    if (url.empty() || !result.ok || result.formats.empty()) {
        return;
    }
    Entry entry;
    entry.result = result;
    entry.result.ok = true;
    entry.cachedAtMs = cachedAtMs;
    entries_[url] = std::move(entry);

    while (entries_.size() > kMaximumEntries) {
        auto oldest = entries_.begin();
        for (auto it = entries_.begin(); it != entries_.end(); ++it) {
            if (it->second.cachedAtMs < oldest->second.cachedAtMs) {
                oldest = it;
            }
        }
        entries_.erase(oldest);
    }
}

void ProbeCache::Remove(const std::string& url) {
    entries_.erase(url);
}

void ProbeCache::Clear() {
    entries_.clear();
}

} // namespace md
