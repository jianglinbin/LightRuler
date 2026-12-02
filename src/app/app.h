#pragma once

#include <windows.h>

#include <memory>
#include <string>
#include <vector>

#include "app/panel.h"
#include "app/tray.h"
#include "core/backend.h"
#include "core/config.h"
#include "core/display_manager.h"

namespace lr {

// 单实例激活 / 托盘回调消息（WM_APP 区段）
inline constexpr UINT kWmShowPanel = WM_APP + 2;
inline constexpr UINT kWmTray = WM_APP + 3;
extern const wchar_t kMainWndClass[];

class App {
public:
    int Run(HINSTANCE inst);

private:
    static LRESULT CALLBACK WndProcStatic(HWND wnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT WndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp);

    // 生命周期
    void Startup();
    void Shutdown();

    // 显示器状态
    struct UIDisplay {
        DisplayInfo info;
        int slider = 100;          // 面板唯一滑块 0-100（分区映射见 MVP_PLAN §三.8）
        int target = 100;          // 由 slider 映射出的真实硬件目标（Gamma 通道不用）
        double soft_factor = 1.0;  // 由 slider 映射出的 gamma 软调系数 0.10-1.0
        BrightnessChannel channel = BrightnessChannel::Gamma;
        bool adopt_once = false;  // 下一次 ApplyAll 仅同步状态不写设备
        // 渐变过渡（渐变对象是 slider）
        bool fading = false;
        int fade_from = 100;
        int fade_to = 100;
        DWORD fade_start = 0;
        DWORD fade_len = 0;
    };

    // 滑块 <-> 状态映射（规格 MVP_PLAN §三.8）
    void ApplySliderToState(UIDisplay& d) const;
    int BrightnessToSlider(const UIDisplay& d, int brightness) const;
    int SliderFromConfig(const UIDisplay& d, const Config::Display& saved) const;

    void RefreshDisplays();
    void ApplyAll();
    void ApplySchedule(bool fade);
    void StartFade(size_t idx, int to, int duration_ms);
    void TickFade();

    // 配置
    void SaveConfigSoon();
    void SaveConfigNow();
    void ReloadConfig();
    void RegisterAllHotkeys();
    void ApplyTheme();

    // 滑块步进（热键/长按共用）
    void StepAllSliders(int delta);

    // UI
    void ShowPanel();
    void SyncPanel();
    void ShowTrayMenu();
    void OnDetected(std::vector<BrightnessWorker::Detected>* results);

    HINSTANCE inst_ = nullptr;
    HWND wnd_ = nullptr;
    DisplayManager dm_;
    std::vector<UIDisplay> displays_;
    Config config_;
    BrightnessWorker worker_{nullptr};  // notify 窗口在 Startup 中赋值后 Start
    TrayIcon tray_;
    Panel panel_;
    unsigned long long last_config_mtime_ = 0;

    // Gamma 深调实际可用（启动时运行时探测；决定滑块软调下限映射，见 §三.16）
    bool gamma_unlocked_ = false;

    // 热键长按连续调节
    int hold_dir_ = 0;     // +1 增加 / -1 减少 / 0 未按
    UINT hold_vk_ = 0;     // 当前按住热键的虚键码
    DWORD hold_next_ = 0;  // 下一次重复时刻（ms）
};

}  // namespace lr
