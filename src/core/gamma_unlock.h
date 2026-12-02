#pragma once

#include <string>
#include <utility>

namespace lr {

// Gamma 深调解锁：Windows 默认 GdiICMGammaRange 未设置（受限），
// GDI 会拒绝暗度较深的 ramp。写入 HKLM\...\ICM\GdiICMGammaRange=256 并重启后解除。
// 所有写操作需管理员权限；本模块只做检测与提权启动，不自行提权。

enum class GammaRangeState {
    Unlocked,     // 已解锁（GdiICMGammaRange >= 256）
    Locked,       // 未解锁（键不存在或值不足）
    ReadError,    // 读取失败（权限不足等）
};

// 只读检测当前 Gamma 范围状态
GammaRangeState CheckGammaRange();

// 运行时探测深调是否实际可用：向主适配器尝试应用一张 dim=0.4 的 ramp，
// GDI 接受即视为已解锁。注册表已写入但未重启时 GDI 仍会拒绝，故以实测为准。
// 探测后立即恢复原 ramp（屏幕最多闪暗一帧）。
bool ProbeGammaUnlock();

// 提权写入 GdiICMGammaRange=256。
// 内部以 ShellExecuteW("runas") 启动当前 exe 并带 --unlock-gamma 参数；
// 提权实例由 main.cpp 调用 UnlockGammaRangeElevated() 完成实际写入。
// 返回 true 表示已成功拉起提权流程（不代表写入完成）。
bool RequestGammaUnlock(const std::wstring& exe_path);

// 仅供提权实例（--unlock-gamma）调用：实际写注册表。
// 返回 (是否成功, 结果提示文本)。
std::pair<bool, std::wstring> UnlockGammaRangeElevated();

}  // namespace lr
