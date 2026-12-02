#include "core/hotkeys.h"

#include <map>
#include <vector>

#include "util/log.h"

namespace lr {
namespace {

std::wstring Trim(const std::wstring& s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && iswspace(s[b])) ++b;
    while (e > b && iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::wstring ToLower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(towlower(c));
    return s;
}

bool TryVkName(const std::wstring& raw, UINT& vk) {
    const std::wstring k = ToLower(raw);
    static const std::map<std::wstring, UINT> kNamed = {
        {L"up", VK_UP},         {L"down", VK_DOWN},     {L"left", VK_LEFT},
        {L"right", VK_RIGHT},   {L"pgup", VK_PRIOR},    {L"pgdn", VK_NEXT},
        {L"home", VK_HOME},     {L"end", VK_END},       {L"ins", VK_INSERT},
        {L"del", VK_DELETE},    {L"space", VK_SPACE},   {L"tab", VK_TAB},
        {L"enter", VK_RETURN},  {L"return", VK_RETURN}, {L"esc", VK_ESCAPE},
        {L"escape", VK_ESCAPE}, {L"plus", VK_OEM_PLUS}, {L"minus", VK_OEM_MINUS},
    };
    const auto it = kNamed.find(k);
    if (it != kNamed.end()) {
        vk = it->second;
        return true;
    }
    if (k.size() == 1) {
        const wchar_t c = k[0];
        if (c >= L'0' && c <= L'9') {
            vk = static_cast<UINT>(c);
            return true;
        }
        if (c >= L'a' && c <= L'z') {
            vk = static_cast<UINT>(c);
            return true;
        }
    }
    // F1-F24
    if (k.size() >= 2 && k[0] == L'f') {
        int n = 0;
        size_t i = 1;
        for (; i < k.size(); ++i) {
            if (k[i] < L'0' || k[i] > L'9') break;
            n = n * 10 + (k[i] - L'0');
        }
        if (i == k.size() && n >= 1 && n <= 24) {
            vk = static_cast<UINT>(VK_F1 + n - 1);
            return true;
        }
    }
    return false;
}

}  // namespace

HotkeySpec ParseHotkey(const std::wstring& text) {
    HotkeySpec spec;
    std::vector<std::wstring> parts;
    size_t start = 0;
    for (size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == L'+') {
            if (i > start) parts.push_back(Trim(text.substr(start, i - start)));
            start = i + 1;
        }
    }
    if (parts.empty()) return spec;

    for (size_t i = 0; i < parts.size(); ++i) {
        const std::wstring p = ToLower(parts[i]);
        if (i + 1 == parts.size()) {
            if (!TryVkName(parts[i], spec.vk)) return HotkeySpec{};
            spec.valid = true;
            return spec;
        }
        if (p == L"ctrl" || p == L"control") {
            spec.mods |= MOD_CONTROL;
        } else if (p == L"alt") {
            spec.mods |= MOD_ALT;
        } else if (p == L"shift") {
            spec.mods |= MOD_SHIFT;
        } else if (p == L"win" || p == L"windows") {
            spec.mods |= MOD_WIN;
        } else {
            return HotkeySpec{};  // 修饰键区出现非法项
        }
    }
    return spec;
}

bool RegisterAppHotkey(HWND wnd, int id, const std::wstring& text) {
    const HotkeySpec spec = ParseHotkey(text);
    if (!spec.valid) {
        Log::Warn(L"热键解析失败，未注册：" + text);
        return false;
    }
    if (!RegisterHotKey(wnd, id, spec.mods, spec.vk)) {
        Log::Warn(L"热键注册失败（可能被占用）：" + text +
                  L" GLE=" + std::to_wstring(GetLastError()));
        return false;
    }
    return true;
}

void UnregisterAppHotkey(HWND wnd, int id) { UnregisterHotKey(wnd, id); }

}  // namespace lr
