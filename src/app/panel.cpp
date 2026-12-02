#include "app/panel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lr {
namespace {

const wchar_t kPanelClass[] = L"LightRuler.Panel";

int ClampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

constexpr int kTempMin = 3400;
constexpr int kTempMax = 6500;
constexpr int kTempStep = 100;

void FillRectColor(HDC dc, const RECT& r, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &r, brush);
    DeleteObject(brush);
}

void LineColor(HDC dc, int x1, int y1, int x2, int y2, COLORREF color) {
    HPEN pen = CreatePen(PS_SOLID, 1, color);
    HPEN old = reinterpret_cast<HPEN>(SelectObject(dc, pen));
    MoveToEx(dc, x1, y1, nullptr);
    LineTo(dc, x2, y2);
    SelectObject(dc, old);
    DeleteObject(pen);
}

void RoundRectColor(HDC dc, const RECT& r, int w, int h, COLORREF color) {
    HBRUSH brush = CreateSolidBrush(color);
    HBRUSH old = reinterpret_cast<HBRUSH>(SelectObject(dc, brush));
    RoundRect(dc, r.left, r.top, r.right, r.bottom, w, h);
    SelectObject(dc, old);
    DeleteObject(brush);
}

void EllipseColor(HDC dc, const RECT& r, COLORREF color, int pen_width,
                  COLORREF pen_color) {
    HBRUSH brush = CreateSolidBrush(color);
    HBRUSH old_brush = reinterpret_cast<HBRUSH>(SelectObject(dc, brush));
    HPEN pen = CreatePen(PS_SOLID, pen_width, pen_color);
    HPEN old_pen = reinterpret_cast<HPEN>(SelectObject(dc, pen));
    Ellipse(dc, r.left, r.top, r.right, r.bottom);
    SelectObject(dc, old_pen);
    DeleteObject(pen);
    SelectObject(dc, old_brush);
    DeleteObject(brush);
}

void DrawTextFont(HDC dc, HFONT font, const wchar_t* text, const RECT& r,
                  COLORREF color, UINT flags) {
    HFONT old = reinterpret_cast<HFONT>(SelectObject(dc, font));
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    RECT box = r;
    DrawTextW(dc, text, -1, &box, flags | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    SelectObject(dc, old);
}

int TextWidth(HDC dc, HFONT font, const wchar_t* text) {
    HFONT old = reinterpret_cast<HFONT>(SelectObject(dc, font));
    RECT r = {0, 0, 0, 0};
    DrawTextW(dc, text, -1, &r, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
    SelectObject(dc, old);
    return r.right - r.left;
}

HFONT MakeFont(const LOGFONTW& base, int height, int weight) {
    LOGFONTW lf = base;
    lf.lfHeight = height;
    lf.lfWeight = weight;
    return CreateFontIndirectW(&lf);
}

}  // namespace

bool Panel::SystemUsesLightTheme() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                      0, KEY_READ, &key) != ERROR_SUCCESS) {
        return false;
    }
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LONG ret = RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr,
                                      reinterpret_cast<LPBYTE>(&value), &size);
    RegCloseKey(key);
    return ret == ERROR_SUCCESS && value != 0;
}

Panel::Palette Panel::MakePalette(bool light) {
    Palette p;
    if (light) {
        p.bg = RGB(0xff, 0xff, 0xff);
        p.border = RGB(0xdc, 0xe2, 0xee);
        p.text = RGB(0x1e, 0x24, 0x34);
        p.muted = RGB(0x6d, 0x76, 0x8c);
        p.divider = RGB(0xc9, 0xd2, 0xe3);
        p.soft = RGB(0x8a, 0x4f, 0xd8);
        p.soft_dim = RGB(0xee, 0xe5, 0xfa);
        p.soft_tag_bg = RGB(0xe8, 0xda, 0xfa);
        p.soft_text = RGB(0x7a, 0x3f, 0xc0);
        p.hard = RGB(0x3a, 0x6c, 0xd8);
        p.hard_dim = RGB(0xe2, 0xeb, 0xfb);
        p.hard_tag_bg = RGB(0xdc, 0xe7, 0xfb);
        p.hard_text = RGB(0x2f, 0x5e, 0xc0);
        p.toggle_on = RGB(0x2e, 0xa8, 0x6b);
        p.toggle_off = RGB(0xbd, 0xc4, 0xd4);
        p.thumb = RGB(0xff, 0xff, 0xff);
    } else {
        p.bg = RGB(0x24, 0x27, 0x33);
        p.border = RGB(0x3a, 0x40, 0x55);
        p.text = RGB(0xf0, 0xf2, 0xf9);
        p.muted = RGB(0x98, 0xa0, 0xb8);
        p.divider = RGB(0x3a, 0x40, 0x55);
        p.soft = RGB(0xac, 0x7b, 0xff);
        p.soft_dim = RGB(0x47, 0x38, 0x60);
        p.soft_tag_bg = RGB(0x4a, 0x35, 0x68);
        p.soft_text = RGB(0xc8, 0xaa, 0xff);
        p.hard = RGB(0x5b, 0x8c, 0xff);
        p.hard_dim = RGB(0x2f, 0x3d, 0x5e);
        p.hard_tag_bg = RGB(0x2c, 0x3e, 0x66);
        p.hard_text = RGB(0xa9, 0xc5, 0xff);
        p.toggle_on = RGB(0x49, 0xc9, 0x8b);
        p.toggle_off = RGB(0x4a, 0x50, 0x65);
        p.thumb = RGB(0xff, 0xff, 0xff);
    }
    return p;
}

int Panel::S(int base) const {
    return static_cast<int>(std::lround(base * scale_));
}

void Panel::ApplyTheme() {
    const bool light = theme_ == ThemeMode::Light ||
                       (theme_ == ThemeMode::System && SystemUsesLightTheme());
    pal_ = MakePalette(light);
    if (wnd_ != nullptr && IsWindowVisible(wnd_)) InvalidateRect(wnd_, nullptr, FALSE);
}

void Panel::SetTheme(const std::wstring& theme) {
    if (theme == L"dark") {
        theme_ = ThemeMode::Dark;
    } else if (theme == L"light") {
        theme_ = ThemeMode::Light;
    } else {
        theme_ = ThemeMode::System;
    }
    ApplyTheme();
}

void Panel::Init(HINSTANCE inst, const Callbacks& cb) {
    inst_ = inst;
    cb_ = cb;

    // DPI 缩放基准：96dpi 对应 HTML 预览的 CSS 像素
    HDC screen = GetDC(nullptr);
    const int dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    scale_ = dpi > 0 ? static_cast<double>(dpi) / 96.0 : 1.0;

    pal_ = MakePalette(SystemUsesLightTheme());

    NONCLIENTMETRICSW ncm = {};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
    font_name_ = MakeFont(ncm.lfMessageFont, S(-15), FW_SEMIBOLD);
    font_tag_ = MakeFont(ncm.lfMessageFont, S(-15), FW_SEMIBOLD);
    font_value_ = MakeFont(ncm.lfMessageFont, S(-28), FW_BOLD);
    font_unit_ = MakeFont(ncm.lfMessageFont, S(-14), FW_NORMAL);
    font_tick_ = MakeFont(ncm.lfMessageFont, S(-12), FW_NORMAL);

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &Panel::ProcStatic;
    wc.hInstance = inst_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kPanelClass;
    wc.hbrBackground = nullptr;
    RegisterClassExW(&wc);
}

void Panel::EnsureWindow() {
    if (wnd_ != nullptr) return;
    wnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST, kPanelClass, L"", WS_POPUP,
                           0, 0, S(kWidth), 100, nullptr, nullptr, inst_, this);
    SetWindowLongPtrW(wnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
}

int Panel::Height() const {
    return S(kTopPad) + static_cast<int>(rows_.size()) * S(kRowHeight) + S(kToolsHeight) +
           S(kBottomPad);
}

RECT Panel::SliderRect(int row) const {
    const int y = S(kTopPad) + row * S(kRowHeight) + S(25);
    RECT r = {S(kMargin), y, S(kWidth) - S(kMargin), y + S(18)};
    return r;
}

RECT Panel::ToggleRect(int tools_y) const {
    RECT r = {S(78), tools_y + S(7), S(114), tools_y + S(27)};
    return r;
}

RECT Panel::TempRect(int tools_y) const {
    RECT r = {S(124), tools_y + S(15), S(kWidth) - S(kMargin) - S(48),
              tools_y + S(20)};
    return r;
}

void Panel::PaintRow(HDC dc, size_t index, int row_y) {
    const PanelRow& row = rows_[index];
    const bool soft = row.soft_only || row.value <= kSliderSplit;
    const COLORREF accent = soft ? pal_.soft : pal_.hard;
    const COLORREF tag_text = soft ? pal_.soft_text : pal_.hard_text;
    const int left = S(kMargin);
    const int right = S(kWidth) - S(kMargin);

    // 显示器名称（右侧为数值区预留 S(84)，避免长名称挤压三位数）
    const int name_w = std::min(TextWidth(dc, font_name_, row.name.c_str()),
                                S(kWidth) - S(kMargin) * 2 - S(150));
    RECT name_rect = {left, row_y + S(2), left + name_w, row_y + S(25)};
    DrawTextFont(dc, font_name_, row.name.c_str(), name_rect, pal_.text,
                 DT_LEFT | DT_END_ELLIPSIS);

    // 动态调节类型标签
    const wchar_t* tag = soft ? L"软调节" : L"硬调节";
    const int tag_w = TextWidth(dc, font_tag_, tag) + S(14);
    RECT tag_rect = {left + name_w + S(7), row_y + S(4), left + name_w + S(7) + tag_w,
                     row_y + S(22)};
    RoundRectColor(dc, tag_rect, S(8), S(8), soft ? pal_.soft_tag_bg : pal_.hard_tag_bg);
    DrawTextFont(dc, font_tag_, tag, tag_rect, tag_text, DT_CENTER);

    // 滑块值（原始 0-100）：矩形须容纳三位数，否则 DrawText 裁掉百位（"100"→"00"）
    wchar_t buf[16];
    swprintf_s(buf, L"%d", row.value);
    RECT value_rect = {right - S(84), row_y - S(1), right - S(16), row_y + S(25)};
    DrawTextFont(dc, font_value_, buf, value_rect, accent,
                 DT_RIGHT | DT_SINGLELINE);
    RECT unit_rect = {right - S(14), row_y + S(7), right, row_y + S(23)};
    DrawTextFont(dc, font_unit_, L"%", unit_rect, pal_.muted, DT_RIGHT);

    // 分区轨道（soft_only 全程软调，无 50% 分界）
    const RECT sr = SliderRect(static_cast<int>(index));
    const int mid = (sr.left + sr.right) / 2;
    const int track_y = sr.top + S(5);
    const int track_h = S(8);
    if (row.soft_only) {
        RECT bg = {sr.left, track_y, sr.right, track_y + track_h};
        FillRectColor(dc, bg, pal_.soft_dim);
    } else {
        RECT soft_bg = {sr.left, track_y, mid, track_y + track_h};
        RECT hard_bg = {mid, track_y, sr.right, track_y + track_h};
        FillRectColor(dc, soft_bg, pal_.soft_dim);
        FillRectColor(dc, hard_bg, pal_.hard_dim);
    }

    const int pos = sr.left + (sr.right - sr.left) * row.value / 100;
    RECT fill = soft ? RECT{sr.left, track_y, pos, track_y + track_h}
                     : RECT{mid, track_y, pos, track_y + track_h};
    FillRectColor(dc, fill, accent);

    // 50% 分界刻度（soft_only 不画）与拇指
    if (!row.soft_only) {
        LineColor(dc, mid, sr.top + S(1), mid, sr.bottom - S(1), pal_.thumb);
    }
    const int cy = track_y + track_h / 2;
    const int kr = S(8);
    RECT knob = {pos - kr, cy - kr, pos + kr, cy + kr};
    EllipseColor(dc, knob, pal_.thumb, S(3), accent);

    // 分区说明
    RECT tick_l = {left, row_y + S(46), left + S(130), row_y + S(60)};
    if (row.soft_only) {
        DrawTextFont(dc, font_tick_, L"◀ 全程软调 0–100%", tick_l, pal_.soft_text,
                     DT_LEFT);
    } else {
        DrawTextFont(dc, font_tick_, L"◀ 软调 0–50%", tick_l, pal_.soft_text, DT_LEFT);
        RECT tick_c = {left, row_y + S(46), right, row_y + S(60)};
        DrawTextFont(dc, font_tick_, L"50%", tick_c, pal_.muted, DT_CENTER);
        RECT tick_r = {right - S(130), row_y + S(46), right, row_y + S(60)};
        DrawTextFont(dc, font_tick_, L"硬件 50–100% ▶", tick_r, pal_.hard_text,
                     DT_RIGHT);
    }
}

void Panel::PaintTools(HDC dc, int tools_y) {
    const int left = S(kMargin);
    const int right = S(kWidth) - S(kMargin);

    RECT label = {left, tools_y + S(7), left + S(62), tools_y + S(27)};
    DrawTextFont(dc, font_unit_, L"护眼模式", label, pal_.text, DT_LEFT);

    const RECT toggle = ToggleRect(tools_y);
    RoundRectColor(dc, toggle, S(10), S(10), eyecare_ ? pal_.toggle_on : pal_.toggle_off);
    const int knob_x = eyecare_ ? toggle.right - S(17) : toggle.left + S(3);
    RECT knob = {knob_x, toggle.top + S(3), knob_x + S(14), toggle.bottom - S(3)};
    EllipseColor(dc, knob, RGB(0xff, 0xff, 0xff), 0, pal_.thumb);

    // 色温渐变条（分段近似）
    const RECT bar = TempRect(tools_y);
    constexpr int kSegments = 12;
    for (int i = 0; i < kSegments; ++i) {
        const int x1 = bar.left + (bar.right - bar.left) * i / kSegments;
        const int x2 = bar.left + (bar.right - bar.left) * (i + 1) / kSegments;
        const int g = 0x9c + (0xf5 - 0x9c) * i / (kSegments - 1);
        const int b = 0x55 + (0xe7 - 0x55) * i / (kSegments - 1);
        RECT seg = {x1, bar.top, x2, bar.bottom};
        FillRectColor(dc, seg, RGB(0xff, g, b));
    }
    // 当前色温拇指：位置按 temp 在 3400~6500 间线性映射，白心＋深色描边保证在渐变上可见
    const int ratio = (temp_ - kTempMin) * 100 / (kTempMax - kTempMin);
    const int cx = bar.left + (bar.right - bar.left) * ratio / 100;
    const int cy = (bar.top + bar.bottom) / 2;
    const int tr = S(5);
    RECT temp_knob = {cx - tr, cy - tr, cx + tr, cy + tr};
    EllipseColor(dc, temp_knob, pal_.thumb, S(2), pal_.text);

    wchar_t buf[16];
    swprintf_s(buf, L"%dK", temp_);
    RECT temp_text = {bar.right + S(6), tools_y + S(7), right, tools_y + S(27)};
    DrawTextFont(dc, font_unit_, buf, temp_text, pal_.muted, DT_RIGHT);
}

void Panel::Paint(HWND wnd) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(wnd, &ps);

    RECT rc;
    GetClientRect(wnd, &rc);
    FillRectColor(dc, rc, pal_.bg);

    HPEN border = CreatePen(PS_SOLID, 1, pal_.border);
    HPEN old_pen = reinterpret_cast<HPEN>(SelectObject(dc, border));
    HBRUSH old_brush = reinterpret_cast<HBRUSH>(
        SelectObject(dc, GetStockObject(NULL_BRUSH)));
    Rectangle(dc, rc.left, rc.top, rc.right - 1, rc.bottom - 1);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    DeleteObject(border);

    for (size_t i = 0; i < rows_.size(); ++i) {
        const int y = S(kTopPad) + static_cast<int>(i) * S(kRowHeight);
        PaintRow(dc, i, y);
        if (i + 1 < rows_.size()) {
            LineColor(dc, S(kMargin), y + S(kRowHeight) - 1,
                      S(kWidth) - S(kMargin), y + S(kRowHeight) - 1, pal_.divider);
        }
    }

    const int tools_y = S(kTopPad) + static_cast<int>(rows_.size()) * S(kRowHeight);
    LineColor(dc, S(kMargin), tools_y, S(kWidth) - S(kMargin), tools_y, pal_.divider);
    PaintTools(dc, tools_y);

    EndPaint(wnd, &ps);
}

Panel::Hit Panel::HitTest(POINT pt) const {
    for (size_t i = 0; i < rows_.size(); ++i) {
        const RECT r = SliderRect(static_cast<int>(i));
        RECT hit = {r.left - S(6), r.top - S(12), r.right + S(6), r.bottom + S(12)};
        if (PtInRect(&hit, pt)) return {Hit::Type::Slider, static_cast<int>(i)};
    }
    const int tools_y = S(kTopPad) + static_cast<int>(rows_.size()) * S(kRowHeight);
    const RECT toggle = ToggleRect(tools_y);
    if (PtInRect(&toggle, pt)) return {Hit::Type::Toggle, -1};
    const RECT bar = TempRect(tools_y);
    RECT temp_hit = {bar.left - S(6), bar.top - S(10), bar.right + S(6), bar.bottom + S(10)};
    if (PtInRect(&temp_hit, pt)) return {Hit::Type::Temp, -1};
    return {};
}

void Panel::SetSliderFromPoint(int row, int x) {
    if (row < 0 || row >= static_cast<int>(rows_.size())) return;
    const RECT r = SliderRect(row);
    const int v = ClampInt((x - r.left) * 100 / (r.right - r.left), 0, 100);
    if (rows_[static_cast<size_t>(row)].value == v) return;
    rows_[static_cast<size_t>(row)].value = v;
    InvalidateRect(wnd_, nullptr, FALSE);
    if (cb_.on_brightness) cb_.on_brightness(row, v);
}

void Panel::SetTempFromPoint(int x) {
    const int tools_y = S(kTopPad) + static_cast<int>(rows_.size()) * S(kRowHeight);
    const RECT r = TempRect(tools_y);
    const int ratio = ClampInt((x - r.left) * 100 / (r.right - r.left), 0, 100);
    const int v = kTempMin + (kTempMax - kTempMin) * ratio / 100;
    if (temp_ == v) return;
    temp_ = v;
    InvalidateRect(wnd_, nullptr, FALSE);
    if (cb_.on_temperature) cb_.on_temperature(v);
}

void Panel::ShowAt(POINT pt, const std::vector<PanelRow>& rows, bool eyecare, int temp) {
    EnsureWindow();
    rows_ = rows;
    eyecare_ = eyecare;
    temp_ = temp;
    const int height = Height();

    HMONITOR hmon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hmon, &mi);
    int x = pt.x;
    int y = pt.y;
    if (x + S(kWidth) > mi.rcWork.right) x = mi.rcWork.right - S(kWidth);
    if (y + height > mi.rcWork.bottom) y = mi.rcWork.bottom - height;
    if (x < mi.rcWork.left) x = mi.rcWork.left;
    if (y < mi.rcWork.top) y = mi.rcWork.top;

    SetWindowPos(wnd_, HWND_TOPMOST, x, y, S(kWidth), height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    SetForegroundWindow(wnd_);
    InvalidateRect(wnd_, nullptr, TRUE);
}

void Panel::Hide() {
    if (wnd_ == nullptr) return;
    drag_row_ = -1;
    drag_temp_ = false;
    ShowWindow(wnd_, SW_HIDE);
}

void Panel::RefreshValues(const std::vector<PanelRow>& rows, bool eyecare, int temp) {
    if (!IsVisible()) return;
    rows_ = rows;
    eyecare_ = eyecare;
    temp_ = temp;
    InvalidateRect(wnd_, nullptr, FALSE);
}

LRESULT CALLBACK Panel::ProcStatic(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<Panel*>(GetWindowLongPtrW(wnd, GWLP_USERDATA));
    if (self == nullptr && msg == WM_NCCREATE) {
        self = reinterpret_cast<Panel*>(
            reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        if (self != nullptr) {
            SetWindowLongPtrW(wnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
    }
    return self != nullptr ? self->Proc(wnd, msg, wp, lp) : DefWindowProcW(wnd, msg, wp, lp);
}

LRESULT Panel::Proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            Paint(wnd);
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) Hide();
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) Hide();
            return 0;
        case WM_MOUSEWHEEL: {
            // lParam 是屏幕坐标；滚轮命中色温条按 100K/格，命中滑块行按 1%/格
            POINT pt = {LOWORD(lp), HIWORD(lp)};
            ScreenToClient(wnd, &pt);
            const Hit hit = HitTest(pt);
            if (hit.type == Hit::Type::Temp) {
                const int step = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? kTempStep : -kTempStep;
                const int v = ClampInt(temp_ + step, kTempMin, kTempMax);
                if (v == temp_) return 0;
                temp_ = v;
                InvalidateRect(wnd, nullptr, FALSE);
                if (cb_.on_temperature) cb_.on_temperature(v);
                return 0;
            }
            if (hit.type != Hit::Type::Slider) return 0;
            const int delta = GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 1 : -1;
            const int v = ClampInt(rows_[static_cast<size_t>(hit.index)].value + delta,
                                   0, 100);
            if (v == rows_[static_cast<size_t>(hit.index)].value) return 0;
            rows_[static_cast<size_t>(hit.index)].value = v;
            InvalidateRect(wnd, nullptr, FALSE);
            if (cb_.on_brightness) cb_.on_brightness(hit.index, v);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT pt = {LOWORD(lp), HIWORD(lp)};
            const Hit hit = HitTest(pt);
            if (hit.type == Hit::Type::Slider) {
                drag_row_ = hit.index;
                SetCapture(wnd);
                SetSliderFromPoint(drag_row_, pt.x);
            } else if (hit.type == Hit::Type::Toggle) {
                eyecare_ = !eyecare_;
                InvalidateRect(wnd, nullptr, FALSE);
                if (cb_.on_eyecare) cb_.on_eyecare(eyecare_);
            } else if (hit.type == Hit::Type::Temp) {
                drag_temp_ = true;
                SetCapture(wnd);
                SetTempFromPoint(pt.x);
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (drag_row_ < 0 && !drag_temp_) return 0;
            POINT pt = {LOWORD(lp), HIWORD(lp)};
            if (drag_row_ >= 0) {
                SetSliderFromPoint(drag_row_, pt.x);
            } else {
                SetTempFromPoint(pt.x);
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (drag_row_ >= 0 || drag_temp_) {
                ReleaseCapture();
                drag_row_ = -1;
                drag_temp_ = false;
            }
            return 0;
        default:
            break;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

}  // namespace lr
