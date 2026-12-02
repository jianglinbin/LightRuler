#include "core/gamma_unlock.h"

#include <windows.h>
#include <shellapi.h>

#include <utility>

#include "util/log.h"

namespace lr {
namespace {

constexpr wchar_t kIcmPath[] =
    L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\ICM";
constexpr wchar_t kRangeName[] = L"GdiICMGammaRange";
constexpr DWORD kUnlockedValue = 256;

}  // namespace

GammaRangeState CheckGammaRange() {
    HKEY key = nullptr;
    LONG rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, kIcmPath, 0, KEY_READ, &key);
    if (rc != ERROR_SUCCESS) {
        // 键不存在视为未解锁；其他错误也保守视为未解锁并记日志
        if (rc != ERROR_FILE_NOT_FOUND) {
            Log::Warn(L"Gamma 范围检测失败：RegOpenKeyEx rc=" + std::to_wstring(rc));
            return GammaRangeState::ReadError;
        }
        return GammaRangeState::Locked;
    }

    DWORD value = 0;
    DWORD type = REG_NONE;
    DWORD size = sizeof(value);
    rc = RegQueryValueExW(key, kRangeName, nullptr, &type,
                          reinterpret_cast<BYTE*>(&value), &size);
    RegCloseKey(key);

    if (rc == ERROR_FILE_NOT_FOUND || type != REG_DWORD || size < sizeof(value)) {
        return GammaRangeState::Locked;
    }
    if (rc != ERROR_SUCCESS) {
        Log::Warn(L"Gamma 范围读取失败：RegQueryValueEx rc=" + std::to_wstring(rc));
        return GammaRangeState::ReadError;
    }
    return value >= kUnlockedValue ? GammaRangeState::Unlocked
                                   : GammaRangeState::Locked;
}

bool ProbeGammaUnlock() {
    // 主适配器（第 0 个显示适配器）；枚举失败则用默认 DC
    DISPLAY_DEVICEW dd = {};
    dd.cb = sizeof(dd);
    std::wstring adapter;
    if (EnumDisplayDevicesW(nullptr, 0, &dd, 0)) {
        adapter = dd.DeviceName;
    }
    HDC dc = CreateDCW(nullptr, adapter.c_str(), nullptr, nullptr);
    if (dc == nullptr) {
        Log::Warn(L"Gamma 深调探测失败：无法创建适配器 DC");
        return false;
    }

    WORD saved[3][256] = {};
    const bool have_saved = GetDeviceGammaRamp(dc, saved) != FALSE;

    // dim=0.4 深处未解锁的拒绝区（<0.5）：GDI 接受即已解锁，拒绝即未解锁
    WORD probe[3][256];
    for (int i = 0; i < 256; ++i) {
        const WORD v = static_cast<WORD>(i * 257 * 0.4 + 0.5);
        probe[0][i] = probe[1][i] = probe[2][i] = v;
    }
    const bool unlocked = SetDeviceGammaRamp(dc, probe) != FALSE;
    if (have_saved) SetDeviceGammaRamp(dc, saved);  // 立即恢复，不留残暗
    DeleteDC(dc);

    Log::Info(unlocked ? L"Gamma 深调探测：可用（dim=0.4 ramp 被接受）"
                       : L"Gamma 深调探测：不可用（dim=0.4 ramp 被拒绝）");
    return unlocked;
}

bool RequestGammaUnlock(const std::wstring& exe_path) {
    // runas 触发 UAC；失败（用户取消）返回 false
    HINSTANCE result = ShellExecuteW(nullptr, L"runas", exe_path.c_str(),
                                     L"--unlock-gamma", nullptr, SW_SHOW);
    const INT_PTR rc = reinterpret_cast<INT_PTR>(result);
    if (rc <= 32) {
        Log::Warn(L"Gamma 解锁提权失败或被取消：ShellExecute rc=" +
                  std::to_wstring(rc));
        return false;
    }
    return true;
}

std::pair<bool, std::wstring> UnlockGammaRangeElevated() {
    HKEY key = nullptr;
    LONG rc = RegCreateKeyExW(HKEY_LOCAL_MACHINE, kIcmPath, 0, nullptr,
                              REG_OPTION_NON_VOLATILE, KEY_SET_VALUE, nullptr,
                              &key, nullptr);
    if (rc != ERROR_SUCCESS) {
        const std::wstring msg =
            L"无法打开注册表项（权限不足？）：rc=" + std::to_wstring(rc);
        Log::Error(L"Gamma 解锁失败：" + msg);
        return {false, msg};
    }

    const DWORD value = kUnlockedValue;
    rc = RegSetValueExW(key, kRangeName, 0, REG_DWORD,
                        reinterpret_cast<const BYTE*>(&value), sizeof(value));
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS) {
        const std::wstring msg =
            L"写入 GdiICMGammaRange 失败：rc=" + std::to_wstring(rc);
        Log::Error(L"Gamma 解锁失败：" + msg);
        return {false, msg};
    }

    Log::Info(L"Gamma 深调已解锁：GdiICMGammaRange=256，需重启生效");
    return {true, L"已成功解锁 Gamma 深调范围（GdiICMGammaRange=256）。\n\n"
                  L"请重启电脑后生效，重启后可将亮度滑块拖到最低，"
                  L"屏幕会变暗但仍保持可见（约 10% 亮度）。"};
}

}  // namespace lr
