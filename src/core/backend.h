#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <vector>

#include "core/display_manager.h"

namespace lr {

enum class BrightnessChannel { None, Wmi, Ddc, Gamma };

// 每台显示器的目标状态（UI 线程维护，快照投递给工作线程 diff 应用）。
// 软调（继续变暗）走 gamma ramp，与色温合并；gamma 作用于扫描输出末端，
// 覆盖所有窗口层级。深调需 GdiICMGammaRange=256 注册表解锁（见 MVP_PLAN §三.9）。
struct DisplayTargets {
    HMONITOR monitor = nullptr;
    std::wstring adapter_name;
    int target = 100;         // 真实通道目标亮度 0-100（WMI/DDC；Gamma 通道不使用）
    double dim = 1.0;         // 软调亮度系数 0.10-1.0（0.10=最暗但仍可见）
    bool eyecare = false;     // 护眼色温开关
    int temperature = 4500;   // 目标色温 3400-6500
    bool adopt = false;       // 仅同步状态不写设备（探测后采用当前亮度时用）
};

// 亮度设备 IO 工作线程：所有 WMI/DDC/Gamma 调用都在此线程串行执行，
// UI 线程只投递任务，绝不等待设备 IO（AGENTS.md §3.1）。
class BrightnessWorker {
public:
    // WM_APP+1：探测完成通知，WPARAM/LPARAM=0，堆上 vector<Detected>* 由 UI 线程释放
    static constexpr UINT kDetectedMsg = WM_APP + 1;

    struct Detected {
        HMONITOR monitor = nullptr;
        BrightnessChannel channel = BrightnessChannel::None;
        int current = -1;  // 探测到的当前亮度 0-100；-1 未知
        bool upgraded = false;  // 即插即用：本次为 Gamma→DDC 动态升级通知
    };

    explicit BrightnessWorker(HWND notify_wnd);
    ~BrightnessWorker();
    BrightnessWorker(const BrightnessWorker&) = delete;
    BrightnessWorker& operator=(const BrightnessWorker&) = delete;

    void SetNotifyWnd(HWND wnd);  // 启动前设置通知窗口
    void Start();
    void Stop();

    // UI 线程接口（均异步）
    void DetectAll(std::vector<DisplayInfo> displays);   // 全量探测（值拷贝）
    void ReprobeGamma();  // 即插即用：定向重探 Gamma 通道屏，可升级则通知 UI
    void ApplyTargets(std::vector<DisplayTargets> state); // 应用目标状态（diff 后写设备）
    void PostTask(std::function<void()> task);            // 通用任务

private:
    void Run();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace lr
