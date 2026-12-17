#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace md {

#ifdef _WIN32

// Shared Windows process helpers. All narrow strings are UTF-8.
std::wstring Utf8ToWide(const std::string& value);
std::wstring QuoteWindowsArgument(const std::wstring& argument);
std::vector<wchar_t> CreateUtf8EnvironmentBlock();
std::string WindowsErrorText(unsigned long code, const std::string& operation);

// Converts child-process output to UTF-8, falling back to the local code page.
std::string ChildTextToUtf8(const std::string& value);

#endif

} // namespace md
