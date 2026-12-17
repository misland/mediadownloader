#include "ProgressParser.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace md {
namespace {

std::vector<std::string> Split(std::string_view text, char delimiter) {
    std::vector<std::string> fields;
    size_t begin = 0;
    while (true) {
        const size_t end = text.find(delimiter, begin);
        fields.emplace_back(text.substr(begin, end == std::string_view::npos ? end : end - begin));
        if (end == std::string_view::npos) {
            break;
        }
        begin = end + 1;
    }
    return fields;
}

bool IsMissing(const std::string& value) {
    return value.empty() || value == "NA" || value == "N/A" || value == "None" ||
           value == "none" || value == "null" || value == "nan" || value == "NaN";
}

std::int64_t ParseInteger(const std::string& value, std::int64_t fallback = 0) {
    if (IsMissing(value)) {
        return fallback;
    }
    char* end = nullptr;
    errno = 0;
    const double parsed = std::strtod(value.c_str(), &end);
    if (errno != 0 || end == value.c_str() || *end != '\0' || !std::isfinite(parsed)) {
        return fallback;
    }
    if (parsed >= static_cast<double>(INT64_MAX)) {
        return INT64_MAX;
    }
    if (parsed <= static_cast<double>(INT64_MIN)) {
        return INT64_MIN;
    }
    return static_cast<std::int64_t>(parsed);
}

double ParseDouble(const std::string& value, double fallback = 0.0) {
    if (IsMissing(value)) {
        return fallback;
    }
    char* end = nullptr;
    errno = 0;
    const double parsed = std::strtod(value.c_str(), &end);
    if (errno != 0 || end == value.c_str() || *end != '\0' || !std::isfinite(parsed)) {
        return fallback;
    }
    return parsed;
}

} // namespace

std::optional<ProgressInfo> ProgressParser::ParseProgressLine(std::string_view line) {
    if (line.compare(0, kProgressPrefix.size(), kProgressPrefix) != 0) {
        return std::nullopt;
    }
    line.remove_prefix(kProgressPrefix.size());
    const auto fields = Split(line, '|');
    if (fields.size() < 6) {
        return std::nullopt;
    }

    ProgressInfo info;
    info.status = fields[0];
    info.downloadedBytes = std::max<std::int64_t>(0, ParseInteger(fields[1]));
    const auto actualTotal = ParseInteger(fields[2], -1);
    const auto estimatedTotal = ParseInteger(fields[3], -1);
    const auto total = actualTotal > 0 ? actualTotal : estimatedTotal;
    if (total > 0) {
        info.totalKnown = true;
        info.totalBytes = total;
    }
    info.speedBytesPerSecond = std::max(0.0, ParseDouble(fields[4]));
    info.etaSeconds = ParseInteger(fields[5], -1);
    return info;
}

std::optional<std::string> ProgressParser::ParseFileLine(std::string_view line) {
    if (line.compare(0, kFilePrefix.size(), kFilePrefix) != 0) {
        return std::nullopt;
    }
    line.remove_prefix(kFilePrefix.size());
    if (line.empty()) {
        return std::nullopt;
    }
    return std::string(line);
}

void ProgressParser::Consume(std::string_view chunk, const LineCallback& callback) {
    for (const char c : chunk) {
        if (skipLeadingLf_) {
            skipLeadingLf_ = false;
            if (c == '\n') {
                continue;
            }
        }
        if (c == '\r' || c == '\n') {
            callback(buffer_);
            buffer_.clear();
            skipLeadingLf_ = c == '\r';
        } else {
            buffer_.push_back(c);
        }
    }
}

void ProgressParser::Flush(const LineCallback& callback) {
    if (!buffer_.empty()) {
        callback(buffer_);
        buffer_.clear();
    }
    skipLeadingLf_ = false;
}

} // namespace md
