#pragma once

#include <windows.h>

#include <string>

namespace lr {

struct HotkeySpec {
    UINT mods = 0;  // MOD_CONTROL 等
    UINT vk = 0;
    bool valid = false;
};

// 解析 "Ctrl+Alt+Up" 形式的热键描述
HotkeySpec ParseHotkey(const std::wstring& text);

// 在窗口上注册/注销热键（失败记日志并返回 false）
bool RegisterAppHotkey(HWND wnd, int id, const std::wstring& text);
void UnregisterAppHotkey(HWND wnd, int id);

}  // namespace lr
