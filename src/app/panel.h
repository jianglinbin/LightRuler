#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace lr {

// 面板只呈现滑块的原始值 0-100；左侧标签由 value 与 soft_only 实时推导，暗化换算由后端负责
struct PanelRow {
    std::wstring name;
    int value = 100;
    bool soft_only = false;  // 无硬件通道（Gamma）：全程软调节，无 50% 分界
};

// 自绘弹出面板：单一外框，显示器条目无圆角／无底色、以 1px 分割线分区；
// 每台显示器一行（名称＋动态软/硬调节标签＋数值）与一条分区滑块；
// 底部护眼工具区（开关＋色温条）。尺寸按 DPI 缩放以匹配 HTML 预览。
class Panel {
public:
    struct Callbacks {
        std::function<void(int index, int value)> on_brightness;
        std::function<void(bool)> on_eyecare;
        std::function<void(int)> on_temperature;
    };

    void Init(HINSTANCE inst, const Callbacks& cb);

    // 主题：system（跟随系统）／dark／light
    void SetTheme(const std::wstring& theme);

    void ShowAt(POINT pt, const std::vector<PanelRow>& rows, bool eyecare, int temp);
    void Hide();
    bool IsVisible() const { return wnd_ != nullptr && IsWindowVisible(wnd_) != FALSE; }

    // 外部状态变化（热键／调度／配置重载）时同步显示
    void RefreshValues(const std::vector<PanelRow>& rows, bool eyecare, int temp);

private:
    enum class ThemeMode { System, Dark, Light };

    struct Hit {
        enum class Type { None, Slider, Toggle, Temp } type = Type::None;
        int index = -1;
    };

    struct Palette {
        COLORREF bg = 0;
        COLORREF border = 0;
        COLORREF text = 0;
        COLORREF muted = 0;
        COLORREF divider = 0;
        COLORREF soft = 0;
        COLORREF soft_dim = 0;
        COLORREF soft_tag_bg = 0;
        COLORREF soft_text = 0;
        COLORREF hard = 0;
        COLORREF hard_dim = 0;
        COLORREF hard_tag_bg = 0;
        COLORREF hard_text = 0;
        COLORREF toggle_on = 0;
        COLORREF toggle_off = 0;
        COLORREF thumb = 0;
    };

    static Palette MakePalette(bool light);
    static bool SystemUsesLightTheme();
    static LRESULT CALLBACK ProcStatic(HWND wnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Proc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp);

    void ApplyTheme();
    int S(int base) const;  // 按 DPI 缩放尺寸

    void EnsureWindow();
    void Paint(HWND wnd);
    void PaintRow(HDC dc, size_t index, int row_y);
    void PaintTools(HDC dc, int tools_y);

    RECT SliderRect(int row) const;
    RECT ToggleRect(int tools_y) const;
    RECT TempRect(int tools_y) const;
    int Height() const;

    Hit HitTest(POINT pt) const;
    void SetSliderFromPoint(int row, int x);
    void SetTempFromPoint(int x);

    HINSTANCE inst_ = nullptr;
    Callbacks cb_;
    HWND wnd_ = nullptr;
    Palette pal_;
    ThemeMode theme_ = ThemeMode::System;
    double scale_ = 1.0;

    std::vector<PanelRow> rows_;
    bool eyecare_ = false;
    int temp_ = 4500;
    int drag_row_ = -1;
    bool drag_temp_ = false;

    HFONT font_name_ = nullptr;
    HFONT font_tag_ = nullptr;
    HFONT font_value_ = nullptr;
    HFONT font_unit_ = nullptr;
    HFONT font_tick_ = nullptr;

    // 基准尺寸（96dpi，对应 HTML 预览的 CSS 像素），运行时按 DPI 缩放
    static constexpr int kWidth = 430;
    static constexpr int kMargin = 10;
    static constexpr int kTopPad = 3;
    static constexpr int kRowHeight = 62;
    static constexpr int kToolsHeight = 34;
    static constexpr int kBottomPad = 5;
    static constexpr int kSliderSplit = 50;
};

}  // namespace lr
