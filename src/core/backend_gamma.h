#pragma once

#include <windows.h>

#include <string>

namespace lr {

// Gamma 通道（SetDeviceGammaRamp，按适配器 DC）。
// 合并承担护眼色温与软件调暗：作用于扫描输出末端，覆盖所有窗口层级。
// 深调需注册表 GdiICMGammaRange=256（管理员写入 + 重启），否则 GDI 拒绝暗度较深的 ramp。
class GammaController {
public:
    GammaController() = default;
    ~GammaController();
    GammaController(const GammaController&) = delete;
    GammaController& operator=(const GammaController&) = delete;

    bool Attach(const std::wstring& adapter_name);  // CreateDC（如 \\.\DISPLAY5）
    void Detach();                                  // 恢复默认 ramp 并释放 DC

    // dim: 0.10~1.0 软调亮度系数（0.10=最暗但仍可见）；warmth: 0~1（0=6500K，1=3400K）
    // 每通道 ramp = 线性基准 × dim × 色温系数；失败时保留上一张有效 ramp 并告警
    // 返回 true 表示 ramp 已成功应用，false 表示驱动拒绝（调用方可据此提示用户）
    bool Apply(double dim, double warmth);

private:
    HDC dc_ = nullptr;
    std::wstring adapter_;
    bool active_ = false;  // 当前是否应用了非恒等 ramp
};

}  // namespace lr
