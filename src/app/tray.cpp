#include "app/tray.h"

#include <algorithm>
#include <cmath>

#include "util/log.h"

namespace lr {
namespace {

// 内存中直接生成太阳图标像素（32bpp 带 alpha），不依赖资源文件。
// size 用系统实际托盘小图标尺寸（SM_CXSMICON），避免大图被缩小后细部丢失。
// level: 点亮的光线条数 0-8（按亮度比例）；未点亮的条保持灰色可见。
HICON CreateSunIcon(int size, int level) {
    BITMAPV5HEADER bi = {};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = size;
    bi.bV5Height = -size;  // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    HDC screen = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP color =
        CreateDIBSection(screen, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits,
                         nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (color == nullptr || bits == nullptr) return nullptr;

    auto* px = static_cast<DWORD*>(bits);
    const double c = (size - 1) / 2.0;
    const double disc_r = size * 0.18;               // 日盘半径
    const double r0 = size * 0.28;                   // 光线内端
    const double r1 = size * 0.47;                   // 光线外端（贴近图标边缘）
    const double half_w = std::max(1.0, size * 0.075);  // 光线半宽（实心矩形条，占比加大）
    const double sector = 3.14159265358979 / 4.0;
    const double kPi2 = 3.14159265358979 * 2;
    // 点亮顺序：上/右/下/左四个正方向先亮，再四条对角线（对称生长）
    const int order[8] = {6, 0, 2, 4, 7, 1, 3, 5};

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const double dx = x - c;
            const double dy = y - c;
            const double dist = std::sqrt(dx * dx + dy * dy);
            DWORD argb = 0;  // 透明

            if (dist <= disc_r) {
                // 日盘：橙色圆（AARRGGBB）
                argb = 0xFFFF9500;
            } else {
                // 光线：8 条 45° 间隔的实心矩形条（比角宽扇区更粗更清晰）
                double angle = std::atan2(dy, dx);  // -pi..pi
                if (angle < 0) angle += kPi2;
                int idx = static_cast<int>(std::lround(angle / sector)) % 8;
                double delta = angle - idx * sector;
                if (delta > sector / 2) delta -= kPi2;
                if (delta < -sector / 2) delta += kPi2;
                const double along = dist * std::cos(delta);
                const double perp = std::fabs(dist * std::sin(delta));
                if (along >= r0 && along <= r1 && perp <= half_w) {
                    bool lit = false;
                    for (int k = 0; k < level; ++k) {
                        if (order[k] == idx) {
                            lit = true;
                            break;
                        }
                    }
                    argb = lit ? 0xFF00E5FF : 0xFF8C8C8C;  // 亮=亮青色（醒目）/ 灭=灰
                }
            }
            px[y * size + x] = argb;
        }
    }

    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii = {};
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = mask;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(color);
    if (mask != nullptr) DeleteObject(mask);
    return icon;
}

}  // namespace

TrayIcon::~TrayIcon() { Remove(); }

bool TrayIcon::Add(HWND wnd, UINT callback_msg, const std::wstring& tip) {
    if (icon_ == nullptr) {
        icon_size_ = std::max(16, GetSystemMetrics(SM_CXSMICON));
        icon_ = CreateSunIcon(icon_size_, 8);  // 初始全亮
        last_level_ = 8;
    }
    if (icon_ == nullptr) {
        Log::Warn(L"托盘图标绘制失败，使用系统默认图标");
        icon_ = LoadIconW(nullptr, IDI_APPLICATION);
    }
    ZeroMemory(&nid_, sizeof(nid_));
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = wnd;
    nid_.uID = 1;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = callback_msg;
    nid_.hIcon = icon_;
    wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
    added_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
    if (!added_) Log::Error(L"托盘图标添加失败");
    return added_;
}

void TrayIcon::Remove() {
    if (added_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
    if (icon_ != nullptr) {
        DestroyIcon(icon_);
        icon_ = nullptr;
    }
    last_level_ = -1;
}

void TrayIcon::UpdateIcon(int brightness_percent) {
    if (!added_) return;
    const int p = std::max(0, std::min(100, brightness_percent));
    const int level = (p * 8 + 50) / 100;  // 0-8 条按比例量化
    if (level == last_level_) return;      // 级别未变零开销（渐变期间天然去抖）
    HICON next = CreateSunIcon(icon_size_, level);
    if (next == nullptr) return;
    if (icon_ != nullptr) DestroyIcon(icon_);
    icon_ = next;
    last_level_ = level;
    nid_.uFlags = NIF_ICON;
    nid_.hIcon = icon_;
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayIcon::UpdateTip(const std::wstring& tip) {
    if (!added_) return;
    nid_.uFlags = NIF_TIP;
    wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

UINT TrayIcon::ShowContextMenu(HWND wnd, const POINT& pt, HMENU menu) {
    SetForegroundWindow(wnd);  // 托盘菜单标准要求，否则点击外部不消失
    UINT cmd = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x,
                              pt.y, 0, wnd, nullptr);
    PostMessageW(wnd, WM_NULL, 0, 0);
    return cmd;
}

}  // namespace lr
