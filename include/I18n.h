#pragma once

#include <string>
#include <string_view>
#include <wx/string.h>

namespace md {

enum class UiLanguage { ChineseSimplified, English };

class I18n {
public:
    static void SetLanguage(UiLanguage language);
    static void SetLanguageCode(const std::string& languageCode);
    static UiLanguage GetLanguage();
    static std::string GetLanguageCode();

    // Keys and fallback text are UTF-8. Never pass a locale-encoded narrow string.
    static wxString Text(std::string_view utf8Text);

    // UTF-8 优先；遇到非 UTF-8 字节时按本地代码页兜底，避免整段文本被丢弃。
    // 用于子进程输出、异常信息等来源不确定的动态文本。
    static wxString FromUtf8OrLocal(std::string_view value);
};

} // namespace md
