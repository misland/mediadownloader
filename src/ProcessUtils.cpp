#include "ProcessUtils.h"

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cwchar>

namespace md {

std::wstring Utf8ToWide(const std::string& value) {
    if (value.empty()) {
        return {};
    }
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(),
                                           static_cast<int>(value.size()), nullptr, 0);
    if (length <= 0) {
        return std::filesystem::u8path(value).native();
    }
    std::wstring result(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()),
                        result.data(), length);
    return result;
}

std::wstring QuoteWindowsArgument(const std::wstring& argument) {
    std::wstring result = L"\"";
    size_t backslashes = 0;
    for (const wchar_t c : argument) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        if (c == L'"') {
            result.append(backslashes * 2 + 1, L'\\');
            result.push_back(L'"');
        } else {
            result.append(backslashes, L'\\');
            result.push_back(c);
        }
        backslashes = 0;
    }
    result.append(backslashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

std::vector<wchar_t> CreateUtf8EnvironmentBlock() {
    std::vector<wchar_t> block;
    auto append = [&](const wchar_t* value) {
        const auto length = std::wcslen(value);
        block.insert(block.end(), value, value + length);
        block.push_back(L'\0');
    };
    if (const auto current = GetEnvironmentStringsW()) {
        for (const wchar_t* entry = current; *entry; entry += std::wcslen(entry) + 1) {
            if (wcsncmp(entry, L"PYTHONIOENCODING=", 17) == 0 ||
                wcsncmp(entry, L"PYTHONUTF8=", 11) == 0) {
                continue;
            }
            append(entry);
        }
        FreeEnvironmentStringsW(const_cast<wchar_t*>(current));
    }
    append(L"PYTHONIOENCODING=utf-8");
    append(L"PYTHONUTF8=1");
    block.push_back(L'\0');
    return block;
}

std::string WindowsErrorText(unsigned long code, const std::string& operation) {
    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<wchar_t*>(&buffer),
        0, nullptr);
    std::wstring wide = length != 0 && buffer ? buffer : L"未知错误";
    if (buffer) {
        LocalFree(buffer);
    }
    while (!wide.empty() && (wide.back() == L'\r' || wide.back() == L'\n' || wide.back() == L' ')) {
        wide.pop_back();
    }
    const int utf8Length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
                                               nullptr, 0, nullptr, nullptr);
    std::string message(static_cast<size_t>(std::max(0, utf8Length)), '\0');
    if (utf8Length > 0) {
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), message.data(),
                            utf8Length, nullptr, nullptr);
    }
    return operation + "失败（Windows 错误 " + std::to_string(code) + "）：" + message;
}

std::string ChildTextToUtf8(const std::string& value) {
    if (value.empty()) {
        return {};
    }
    const int inputLength = static_cast<int>(value.size());
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), inputLength, nullptr, 0) > 0) {
        return value;
    }
    const int wideLength = MultiByteToWideChar(CP_ACP, 0, value.data(), inputLength, nullptr, 0);
    if (wideLength <= 0) {
        return {};
    }
    std::wstring wide(static_cast<size_t>(wideLength), L'\0');
    MultiByteToWideChar(CP_ACP, 0, value.data(), inputLength, wide.data(), wideLength);
    const int utf8Length = WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideLength, nullptr, 0,
                                               nullptr, nullptr);
    std::string result(static_cast<size_t>(std::max(0, utf8Length)), '\0');
    if (utf8Length > 0) {
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideLength, result.data(), utf8Length,
                            nullptr, nullptr);
    }
    return result;
}

} // namespace md

#endif
