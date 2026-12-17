#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace md {

inline constexpr std::string_view kProgressPrefix = "__MD_PROGRESS__";
inline constexpr std::string_view kFilePrefix = "__MD_FILE__";

struct ProgressInfo {
    std::string status;
    std::int64_t downloadedBytes{0};
    std::int64_t totalBytes{0};
    bool totalKnown{false};
    double speedBytesPerSecond{0.0};
    std::int64_t etaSeconds{-1};
};

class ProgressParser {
public:
    using LineCallback = std::function<void(const std::string&)>;

    static std::optional<ProgressInfo> ParseProgressLine(std::string_view line);
    static std::optional<std::string> ParseFileLine(std::string_view line);

    // Splits arbitrary stdout chunks on LF, CRLF, or CR and returns complete lines.
    void Consume(std::string_view chunk, const LineCallback& callback);
    void Flush(const LineCallback& callback);

private:
    std::string buffer_;
    bool skipLeadingLf_{false};
};

} // namespace md
