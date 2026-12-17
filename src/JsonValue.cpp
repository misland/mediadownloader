#include "JsonValue.h"

#include <cstdlib>
#include <limits>

namespace md {

class JsonParser {
public:
    explicit JsonParser(std::string_view text) : text_(text) {}

    bool ParseDocument(JsonValue& out, std::string& error) {
        SkipByteOrderMark();
        SkipWhitespace();
        if (!ParseValue(out, 0)) {
            error = error_;
            return false;
        }
        SkipWhitespace();
        if (position_ != text_.size()) {
            error = "JSON 解析失败：文档末尾存在多余内容（位置 " + std::to_string(position_) + "）。";
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaximumDepth = 256;

    void SkipByteOrderMark() {
        if (text_.size() >= 3 && static_cast<unsigned char>(text_[0]) == 0xEF &&
            static_cast<unsigned char>(text_[1]) == 0xBB && static_cast<unsigned char>(text_[2]) == 0xBF) {
            position_ = 3;
        }
    }

    void SkipWhitespace() {
        while (position_ < text_.size()) {
            const char c = text_[position_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++position_;
                continue;
            }
            break;
        }
    }

    bool Fail(const std::string& message) {
        if (error_.empty()) {
            error_ = "JSON 解析失败：" + message + "（位置 " + std::to_string(position_) + "）。";
        }
        return false;
    }

    bool Match(char expected) {
        if (position_ < text_.size() && text_[position_] == expected) {
            ++position_;
            return true;
        }
        return false;
    }

    bool ParseLiteral(std::string_view literal, JsonValue& out, bool booleanValue) {
        if (text_.compare(position_, literal.size(), literal) != 0) {
            return Fail("无法识别的字面量");
        }
        position_ += literal.size();
        out.type_ = JsonValue::Type::Bool;
        out.boolean_ = booleanValue;
        return true;
    }

    bool ParseValue(JsonValue& out, int depth) {
        if (depth > kMaximumDepth) {
            return Fail("嵌套层数超过上限");
        }
        if (position_ >= text_.size()) {
            return Fail("内容意外结束");
        }
        const char c = text_[position_];
        switch (c) {
        case '{':
            return ParseObject(out, depth);
        case '[':
            return ParseArray(out, depth);
        case '"': {
            std::string value;
            if (!ParseString(value)) {
                return false;
            }
            out.type_ = JsonValue::Type::String;
            out.string_ = std::move(value);
            return true;
        }
        case 't':
            return ParseLiteral("true", out, true);
        case 'f':
            return ParseLiteral("false", out, false);
        case 'n':
            if (text_.compare(position_, 4, "null") != 0) {
                return Fail("无法识别的字面量");
            }
            position_ += 4;
            out.type_ = JsonValue::Type::Null;
            return true;
        default:
            return ParseNumber(out);
        }
    }

    bool ParseNumber(JsonValue& out) {
        const size_t start = position_;
        if (position_ < text_.size() && (text_[position_] == '-' || text_[position_] == '+')) {
            ++position_;
        }
        bool hasDigits = false;
        while (position_ < text_.size()) {
            const char c = text_[position_];
            if (c >= '0' && c <= '9') {
                hasDigits = true;
                ++position_;
                continue;
            }
            if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
                ++position_;
                continue;
            }
            break;
        }
        if (!hasDigits) {
            return Fail("数字格式无效");
        }
        const std::string token(text_.substr(start, position_ - start));
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end == nullptr || *end != '\0') {
            position_ = start;
            return Fail("数字格式无效");
        }
        out.type_ = JsonValue::Type::Number;
        out.number_ = value;
        return true;
    }

    static void AppendUtf8(std::string& out, unsigned int codePoint) {
        if (codePoint < 0x80) {
            out.push_back(static_cast<char>(codePoint));
        } else if (codePoint < 0x800) {
            out.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
            out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        } else if (codePoint < 0x10000) {
            out.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
            out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
            out.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
        }
    }

    bool ParseHex4(unsigned int& value) {
        if (position_ + 4 > text_.size()) {
            return Fail("\\u 转义不完整");
        }
        value = 0;
        for (int index = 0; index < 4; ++index) {
            const char c = text_[position_ + static_cast<size_t>(index)];
            value <<= 4;
            if (c >= '0' && c <= '9') {
                value |= static_cast<unsigned int>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                value |= static_cast<unsigned int>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                value |= static_cast<unsigned int>(c - 'A' + 10);
            } else {
                return Fail("\\u 转义包含非法字符");
            }
        }
        position_ += 4;
        return true;
    }

    bool ParseString(std::string& out) {
        if (!Match('"')) {
            return Fail("缺少字符串起始引号");
        }
        out.clear();
        while (true) {
            if (position_ >= text_.size()) {
                return Fail("字符串未结束");
            }
            const char c = text_[position_];
            if (c == '"') {
                ++position_;
                return true;
            }
            if (c != '\\') {
                out.push_back(c);
                ++position_;
                continue;
            }
            ++position_;
            if (position_ >= text_.size()) {
                return Fail("转义序列不完整");
            }
            const char escape = text_[position_++];
            switch (escape) {
            case '"': out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/': out.push_back('/'); break;
            case 'b': out.push_back('\b'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                unsigned int codePoint = 0;
                if (!ParseHex4(codePoint)) {
                    return false;
                }
                if (codePoint >= 0xD800 && codePoint <= 0xDBFF) {
                    if (position_ + 1 < text_.size() && text_[position_] == '\\' && text_[position_ + 1] == 'u') {
                        position_ += 2;
                        unsigned int low = 0;
                        if (!ParseHex4(low)) {
                            return false;
                        }
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            codePoint = 0x10000 + ((codePoint - 0xD800) << 10) + (low - 0xDC00);
                        } else {
                            codePoint = 0xFFFD;
                        }
                    } else {
                        codePoint = 0xFFFD;
                    }
                } else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF) {
                    codePoint = 0xFFFD;
                }
                AppendUtf8(out, codePoint);
                break;
            }
            default:
                return Fail("不支持的转义序列");
            }
        }
    }

    bool ParseArray(JsonValue& out, int depth) {
        if (!Match('[')) {
            return Fail("缺少数组起始括号");
        }
        out.type_ = JsonValue::Type::Array;
        out.items_.clear();
        SkipWhitespace();
        if (Match(']')) {
            return true;
        }
        while (true) {
            SkipWhitespace();
            JsonValue item;
            if (!ParseValue(item, depth + 1)) {
                return false;
            }
            out.items_.push_back(std::move(item));
            SkipWhitespace();
            if (Match(',')) {
                continue;
            }
            if (Match(']')) {
                return true;
            }
            return Fail("数组元素之间缺少逗号或结束括号");
        }
    }

    bool ParseObject(JsonValue& out, int depth) {
        if (!Match('{')) {
            return Fail("缺少对象起始括号");
        }
        out.type_ = JsonValue::Type::Object;
        out.members_.clear();
        SkipWhitespace();
        if (Match('}')) {
            return true;
        }
        while (true) {
            SkipWhitespace();
            std::string key;
            if (!ParseString(key)) {
                return false;
            }
            SkipWhitespace();
            if (!Match(':')) {
                return Fail("对象键之后缺少冒号");
            }
            SkipWhitespace();
            JsonValue value;
            if (!ParseValue(value, depth + 1)) {
                return false;
            }
            out.members_.emplace_back(std::move(key), std::move(value));
            SkipWhitespace();
            if (Match(',')) {
                continue;
            }
            if (Match('}')) {
                return true;
            }
            return Fail("对象成员之间缺少逗号或结束括号");
        }
    }

    std::string_view text_;
    size_t position_{0};
    std::string error_;
};

bool JsonValue::Parse(std::string_view text, JsonValue& out, std::string& error) {
    error.clear();
    out = JsonValue();
    JsonParser parser(text);
    return parser.ParseDocument(out, error);
}

bool JsonValue::AsBool(bool fallback) const {
    if (type_ == Type::Bool) {
        return boolean_;
    }
    if (type_ == Type::Number) {
        return number_ != 0.0;
    }
    return fallback;
}

double JsonValue::AsNumber(double fallback) const {
    if (type_ == Type::Number) {
        return number_;
    }
    if (type_ == Type::Bool) {
        return boolean_ ? 1.0 : 0.0;
    }
    return fallback;
}

std::int64_t JsonValue::AsInteger(std::int64_t fallback) const {
    if (type_ != Type::Number) {
        return fallback;
    }
    if (number_ >= static_cast<double>(std::numeric_limits<std::int64_t>::max())) {
        return std::numeric_limits<std::int64_t>::max();
    }
    if (number_ <= static_cast<double>(std::numeric_limits<std::int64_t>::min())) {
        return std::numeric_limits<std::int64_t>::min();
    }
    return static_cast<std::int64_t>(number_);
}

const std::string& JsonValue::AsString() const {
    static const std::string empty;
    return type_ == Type::String ? string_ : empty;
}

const JsonValue* JsonValue::Find(std::string_view key) const {
    if (type_ != Type::Object) {
        return nullptr;
    }
    for (const auto& member : members_) {
        if (member.first == key) {
            return &member.second;
        }
    }
    return nullptr;
}

std::string JsonValue::GetString(std::string_view key, std::string fallback) const {
    const auto* value = Find(key);
    if (value == nullptr || !value->IsString()) {
        return fallback;
    }
    return value->string_;
}

double JsonValue::GetNumber(std::string_view key, double fallback) const {
    const auto* value = Find(key);
    if (value == nullptr) {
        return fallback;
    }
    return value->AsNumber(fallback);
}

} // namespace md
