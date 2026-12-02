#pragma once

#include <string>

namespace lr {

// UTF-8 与 UTF-16（wstring）互转；用于 JSON（UTF-8）与 Win32 API（宽字符）边界
std::wstring Utf8ToWide(const std::string& utf8);
std::string WideToUtf8(const std::wstring& wide);

}  // namespace lr
