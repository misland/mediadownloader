#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace md {

// Minimal read-only JSON document model. It is intentionally small: yt-dlp metadata
// is parsed once per probe, so a straightforward recursive-descent parser is enough.
class JsonValue {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    JsonValue() = default;

    // Parses a complete JSON document. Returns false and fills `error` on failure.
    static bool Parse(std::string_view text, JsonValue& out, std::string& error);

    Type GetType() const { return type_; }
    bool IsNull() const { return type_ == Type::Null; }
    bool IsBool() const { return type_ == Type::Bool; }
    bool IsNumber() const { return type_ == Type::Number; }
    bool IsString() const { return type_ == Type::String; }
    bool IsArray() const { return type_ == Type::Array; }
    bool IsObject() const { return type_ == Type::Object; }

    bool AsBool(bool fallback = false) const;
    double AsNumber(double fallback = 0.0) const;
    std::int64_t AsInteger(std::int64_t fallback = 0) const;
    const std::string& AsString() const;

    const std::vector<JsonValue>& Items() const { return items_; }
    const std::vector<std::pair<std::string, JsonValue>>& Members() const { return members_; }

    // Returns nullptr when this value is not an object or the key is absent.
    const JsonValue* Find(std::string_view key) const;

    std::string GetString(std::string_view key, std::string fallback = {}) const;
    double GetNumber(std::string_view key, double fallback = 0.0) const;

private:
    friend class JsonParser;

    Type type_{Type::Null};
    bool boolean_{false};
    double number_{0.0};
    std::string string_;
    std::vector<JsonValue> items_;
    std::vector<std::pair<std::string, JsonValue>> members_;
};

} // namespace md
