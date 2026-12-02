// LightRuler 入口：单实例检查 + 隐藏主窗口 + 消息循环（模块组装见 App::Startup）
#include <windows.h>

#include <string>

#include "app/app.h"
#include "core/gamma_unlock.h"
#include "util/log.h"

namespace {

constexpr wchar_t kMutexName[] = L"Local\\LightRuler.SingleInstance";

// 提权助手实例：托盘菜单「解锁 Gamma 深调」经用户确认后以 runas 拉起，
// 命令行带 --unlock-gamma。本分支在任何单实例检查之前处理，
// 写注册表后弹窗提示重启（可选立即重启），然后直接退出。
bool MaybeRunGammaUnlock(int argc, wchar_t** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::wstring(argv[i]) != L"--unlock-gamma") continue;
        lr::Log::Init();
        lr::Log::Info(L"Gamma 解锁提权实例启动");
        auto result = lr::UnlockGammaRangeElevated();
        if (!result.first) {
            MessageBoxW(nullptr, result.second.c_str(), L"LightRuler · Gamma 深调",
                        MB_ICONERROR);
        } else {
            const int choice = MessageBoxW(
                nullptr,
                L"已成功解锁 Gamma 深调范围（GdiICMGammaRange=256）。\n\n"
                L"重启后生效：届时亮度滑块可拖到最低，屏幕会变暗但仍保持"
                L"可见（约 10% 亮度），且覆盖输入法与全屏游戏。\n\n"
                L"是否立即重启电脑？",
                L"LightRuler · Gamma 深调已解锁", MB_YESNO | MB_ICONINFORMATION);
            if (choice == IDYES) {
                // EWX_RESTART 需要 SE_SHUTDOWN_NAME 特权，管理员令牌已持有但需显式启用
                HANDLE token = nullptr;
                if (OpenProcessToken(GetCurrentProcess(),
                                     TOKEN_ADJUST_PRIVILEGES, &token)) {
                    TOKEN_PRIVILEGES tp = {};
                    tp.PrivilegeCount = 1;
                    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
                    if (LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME,
                                              &tp.Privileges[0].Luid)) {
                        if (!AdjustTokenPrivileges(token, FALSE, &tp, 0,
                                                   nullptr, nullptr) ||
                            GetLastError() != ERROR_SUCCESS) {
                            lr::Log::Warn(L"启用 SE_SHUTDOWN 特权失败 GLE=" +
                                          std::to_wstring(GetLastError()));
                        }
                    }
                    CloseHandle(token);
                }
                const BOOL ok = ExitWindowsEx(EWX_REBOOT | EWX_RESTARTAPPS,
                                              SHTDN_REASON_FLAG_PLANNED);
                if (ok) {
                    lr::Log::Info(L"用户选择立即重启");
                } else {
                    lr::Log::Warn(L"ExitWindowsEx 失败 GLE=" +
                                  std::to_wstring(GetLastError()));
                    MessageBoxW(nullptr,
                                L"自动重启失败，请手动重启电脑后生效。",
                                L"LightRuler", MB_ICONWARNING);
                }
            }
        }
        lr::Log::Info(L"Gamma 解锁提权实例退出");
        return true;
    }
    return false;
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    // 解析命令行：提权助手分支先于单实例检查处理
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv != nullptr && MaybeRunGammaUnlock(argc, argv)) {
        LocalFree(argv);
        return 0;
    }
    if (argv != nullptr) LocalFree(argv);

    // 面板按虚拟屏幕坐标布局，需进程级 Per-Monitor DPI V2 感知
    using SetDpiContextFn = BOOL(WINAPI*)(void*);
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        auto set_dpi = reinterpret_cast<SetDpiContextFn>(
            GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (set_dpi != nullptr) {
            set_dpi(reinterpret_cast<void*>(-4));  // PER_MONITOR_AWARE_V2
        }
    }

    lr::Log::Init();

    const lr::GammaRangeState gamma_state = lr::CheckGammaRange();
    if (gamma_state == lr::GammaRangeState::Unlocked) {
        lr::Log::Info(L"Gamma 深调已解锁（GdiICMGammaRange=256）");
    } else {
        lr::Log::Warn(gamma_state == lr::GammaRangeState::Locked
                          ? L"Gamma 深调未解锁：暗度较深的 ramp 会被 GDI 拒绝，"
                            L"请通过托盘菜单「设置 → 解锁 Gamma 深调」提权并重启"
                          : L"Gamma 范围检测失败，深调可能不可用");
    }

    HANDLE mutex = CreateMutexW(nullptr, TRUE, kMutexName);
    if (mutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        // 激活已有实例的弹出面板后退出
        HWND prev = FindWindowW(lr::kMainWndClass, nullptr);
        if (prev != nullptr) PostMessageW(prev, lr::kWmShowPanel, 0, 0);
        if (mutex != nullptr) CloseHandle(mutex);
        return 0;
    }

    lr::App app;
    const int rc = app.Run(inst);

    if (mutex != nullptr) {
        ReleaseMutex(mutex);
        CloseHandle(mutex);
    }
    return rc;
}
