#pragma once

#include <windows.h>

#include <shellapi.h>

#include <string>

namespace lr {

// 系统托盘图标管理（含运行时绘制的太阳图标）
class TrayIcon {
public:
    TrayIcon() = default;
    ~TrayIcon();

    bool Add(HWND wnd, UINT callback_msg, const std::wstring& tip);
    void Remove();
    void UpdateTip(const std::wstring& tip);

    // 按亮度百分比（0-100）动态重绘托盘图标：8 条光线按比例点亮
    // （内部按条数量化，级别不变时零开销，渐变期间天然去抖）
    void UpdateIcon(int brightness_percent);

    // 弹出右键菜单（阻塞直至选择）；返回选中命令 id，0=未选择
    UINT ShowContextMenu(HWND wnd, const POINT& pt, HMENU menu);

private:
    NOTIFYICONDATAW nid_ = {};
    HICON icon_ = nullptr;
    bool added_ = false;
    int icon_size_ = 0;   // 实际托盘小图标尺寸（SM_CXSMICON）
    int last_level_ = -1; // 已绘制光线级别 0-8（去抖）
};

}  // namespace lr
