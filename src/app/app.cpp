#include "app/app.h"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>

#include "core/gamma_unlock.h"
#include "core/hotkeys.h"
#include "core/scheduler.h"
#include "util/log.h"

namespace lr {

const wchar_t kMainWndClass[] = L"LightRuler.MainWnd";

namespace {

// 定时器 id
constexpr UINT_PTR kTimerDebounce = 1;     // 亮度写入去抖 100ms
constexpr UINT_PTR kTimerSave = 2;         // 配置保存去抖 600ms
constexpr UINT_PTR kTimerSchedule = 3;     // 调度评估 30s
constexpr UINT_PTR kTimerFade = 4;         // 渐变步进 60ms
constexpr UINT_PTR kTimerPoll = 5;         // 配置文件轮询 2s
constexpr UINT_PTR kTimerReDisplay = 6;    // 显示器事件去抖 500ms
constexpr UINT_PTR kTimerHoldRepeat = 7;   // 热键长按连续调节 60ms
constexpr UINT_PTR kTimerReprobe = 8;      // 即插即用定向重探 1s（§三.17）

// 托盘菜单命令 id
constexpr int kCmdOpenPanel = 4001;
constexpr int kCmdAutostart = 4002;
constexpr int kCmdEyecare = 4003;
constexpr int kCmdReload = 4004;
constexpr int kCmdExit = 4005;
constexpr int kCmdThemeSystem = 4006;
constexpr int kCmdThemeDark = 4007;
constexpr int kCmdThemeLight = 4008;
constexpr int kCmdUnlockGamma = 4009;

constexpr int kFadingMs = 2000;

int ClampInt(int v, int lo, int hi) { return std::max(lo, std::min(hi, v)); }

// 滑块 50% 为硬件/软调分界（规格 MVP_PLAN §三.8）
constexpr int kSliderSplit = 50;

// 通道语义字符串（配置持久化；空串=旧配置按当前语义处理）
std::wstring ChannelToKey(BrightnessChannel ch) {
    switch (ch) {
        case BrightnessChannel::Wmi: return L"wmi";
        case BrightnessChannel::Ddc: return L"ddc";
        case BrightnessChannel::Gamma: return L"gamma";
        default: return L"";
    }
}

bool IsHardwareChannel(BrightnessChannel ch) {
    return ch == BrightnessChannel::Wmi || ch == BrightnessChannel::Ddc;
}

// 滑块跨通道语义换算（规格 §三.8）：按「软件调节比例」对齐——
// 硬件屏软件区 [0,50] ↔ 纯软件屏 [0,100]：hw→gamma ×2（>50 封顶 100）、
// gamma→hw ÷2。同语义或未知语义原样返回。
int ConvertSliderChannel(int slider, BrightnessChannel from, BrightnessChannel to) {
    const int s = ClampInt(slider, 0, 100);
    if (from == to) return s;
    if (IsHardwareChannel(from) && to == BrightnessChannel::Gamma) {
        return s <= kSliderSplit ? s * 2 : 100;
    }
    if (from == BrightnessChannel::Gamma && IsHardwareChannel(to)) {
        return (s + 1) / 2;
    }
    return s;
}

}  // namespace

void App::ApplySliderToState(UIDisplay& d) const {
    const int s = ClampInt(d.slider, 0, 100);
    // 软调下限按解锁状态自适应（§三.8/§三.16）：已解锁 0.10（全量 10%）；
    // 未解锁 0.50（GDI 可达下限，≈全量刻度 17% 位置）——滑块 0% 恒等于
    // 当前可达最暗值，全区间连续可调、无失效区
    const double lo = gamma_unlocked_ ? 0.10 : 0.50;
    if (d.channel == BrightnessChannel::Gamma) {
        // 无硬件通道：全程软调 0-100%（lo→1.0），>50% 区间同样有效（规格 §三.11）
        d.target = 100;
        d.soft_factor = lo + (1.0 - lo) * s / 100.0;
    } else if (s >= kSliderSplit) {
        d.target = (s - kSliderSplit) * 2;  // 50→硬件 0，100→硬件 100
        d.soft_factor = 1.0;
    } else {
        d.target = 0;
        d.soft_factor = lo + (1.0 - lo) * s / kSliderSplit;
    }
}

int App::BrightnessToSlider(const UIDisplay& d, int brightness) const {
    const int b = ClampInt(brightness, 0, 100);
    if (d.channel == BrightnessChannel::Gamma) {
        const double lo = gamma_unlocked_ ? 10.0 : 50.0;
        return ClampInt(
            static_cast<int>(std::lround((b - lo) / (100.0 - lo) * 100.0)), 0, 100);
    }
    return kSliderSplit + b / 2;
}

int App::SliderFromConfig(const UIDisplay& d, const Config::Display& saved) const {
    if (saved.slider < 0) {
        // 旧配置无 slider：按底层值反推；brightness × gamma_overlay 为历史叠加语义
        const int b = ClampInt(saved.brightness, 0, 100);
        const int o = ClampInt(saved.gamma_overlay, 0, 100);
        const double lo = gamma_unlocked_ ? 10.0 : 50.0;
        const double effective = b * o / 100.0;
        if (d.channel == BrightnessChannel::Gamma) {
            return ClampInt(
                static_cast<int>(std::lround((effective - lo) / (100.0 - lo) * 100.0)),
                0, 100);
        }
        if (o >= 100) return kSliderSplit + b / 2;
        const int eff = b <= 0 ? o : b * o / 100;
        return ClampInt(
            static_cast<int>(std::lround((eff - lo) / (100.0 - lo) * kSliderSplit)),
            0, kSliderSplit - 1);
    }
    // 新配置：按保存时通道语义换算（通道变了说明语义变了，如硬件屏存 50、
    // 本次启动降为纯软件则放大到 100，见 §三.8；无通道字段的旧配置原样采用）
    const BrightnessChannel saved_ch = saved.channel == L"wmi" ? BrightnessChannel::Wmi
                                       : saved.channel == L"ddc" ? BrightnessChannel::Ddc
                                       : saved.channel == L"gamma"
                                           ? BrightnessChannel::Gamma
                                           : d.channel;
    return ClampInt(ConvertSliderChannel(saved.slider, saved_ch, d.channel), 0, 100);
}

int App::Run(HINSTANCE inst) {
    inst_ = inst;

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &App::WndProcStatic;
    wc.hInstance = inst_;
    wc.lpszClassName = kMainWndClass;
    RegisterClassExW(&wc);

    // 隐藏的顶层窗口：接收热键/广播消息（message-only 窗口收不到广播）
    wnd_ = CreateWindowExW(0, kMainWndClass, L"LightRuler", WS_OVERLAPPED, 0, 0, 0, 0,
                           nullptr, nullptr, inst_, nullptr);
    if (wnd_ == nullptr) return 1;
    SetWindowLongPtrW(wnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    Startup();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    Shutdown();
    return static_cast<int>(msg.wParam);
}

void App::Startup() {
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    config_.Load();
    last_config_mtime_ = ConfigFileMTime();

    worker_.SetNotifyWnd(wnd_);
    worker_.Start();

    tray_.Add(wnd_, kWmTray, L"LightRuler 亮度调节");

    Panel::Callbacks cb;
    cb.on_brightness = [this](int idx, int value) {
        if (idx < 0 || static_cast<size_t>(idx) >= displays_.size()) return;
        UIDisplay& d = displays_[static_cast<size_t>(idx)];
        d.slider = ClampInt(value, 0, 100);
        d.fading = false;
        SetTimer(wnd_, kTimerDebounce, 100, nullptr);  // 拖动去抖
    };
    cb.on_eyecare = [this](bool on) {
        config_.eyecare_enabled = on;
        ApplyAll();
        SyncPanel();
        SaveConfigSoon();
    };
    cb.on_temperature = [this](int temp) {
        config_.eyecare_temperature = temp;
        ApplyAll();
        SaveConfigSoon();
    };
    panel_.Init(inst_, cb);
    ApplyTheme();

    RefreshDisplays();
    RegisterAllHotkeys();
    SetAutostart(config_.autostart);
    worker_.DetectAll(dm_.Enumerate());  // 探测可用亮度通道并恢复各屏亮度

    // 运行时探测 Gamma 深调实际可用性（注册表已写但未重启时 GDI 仍拒绝，
    // 以实测为准；结果决定滑块软调下限映射，解锁入口在托盘菜单由用户触发）
    gamma_unlocked_ = ProbeGammaUnlock();
    Log::Info(gamma_unlocked_
                  ? L"滑块下限映射：全量（0% → 亮度 10%）"
                  : L"滑块下限映射：受限（0% → 亮度 50%，可经托盘菜单解锁扩展到 10%）");

    SetTimer(wnd_, kTimerSchedule, 30000, nullptr);
    SetTimer(wnd_, kTimerPoll, 2000, nullptr);
    SetTimer(wnd_, kTimerReprobe, 1000, nullptr);  // 即插即用动态重探
    Log::Info(L"LightRuler 启动完成，显示器 " + std::to_wstring(displays_.size()) + L" 台");
}

void App::Shutdown() {
    Log::Info(L"开始退出：清理托盘与定时器");
    tray_.Remove();
    KillTimer(wnd_, kTimerDebounce);
    KillTimer(wnd_, kTimerSave);
    KillTimer(wnd_, kTimerSchedule);
    KillTimer(wnd_, kTimerFade);
    KillTimer(wnd_, kTimerPoll);
    KillTimer(wnd_, kTimerReDisplay);
    KillTimer(wnd_, kTimerReprobe);
    Log::Info(L"退出：保存配置");
    SaveConfigNow();
    Log::Info(L"退出：停止工作线程");
    worker_.Stop();
    // 兜底：无论 worker 是否收尾成功，都在 UI 线程把 gamma 恢复为默认，
    // 避免"调暗后退出"导致屏幕长期变暗（gamma ramp 是系统级状态，进程退出不复位）
    for (const auto& d : displays_) {
        HDC dc = CreateDCW(nullptr, d.info.adapter_name.c_str(), nullptr, nullptr);
        if (dc == nullptr) continue;
        WORD ramp[3][256];
        for (int i = 0; i < 256; ++i) {
            ramp[0][i] = ramp[1][i] = ramp[2][i] = static_cast<WORD>(i * 257);
        }
        SetDeviceGammaRamp(dc, ramp);
        DeleteDC(dc);
    }
    Log::Info(L"LightRuler 已退出");
}

void App::RefreshDisplays() {
    const auto infos = dm_.Enumerate();

    // 保留仍在位的显示器的目标状态（按指纹匹配，HMONITOR 可能已变化）
    std::vector<UIDisplay> next;
    for (const auto& info : infos) {
        UIDisplay d;
        d.info = info;
        const std::wstring fp = info.GetFingerprint();
        for (const auto& old : displays_) {
            if (old.info.GetFingerprint() == fp) {
                d.slider = old.slider;
                d.channel = old.channel;
                break;
            }
        }
        ApplySliderToState(d);
        next.push_back(std::move(d));
    }
    displays_ = std::move(next);
    tray_.UpdateTip(L"LightRuler 亮度调节 - " + std::to_wstring(displays_.size()) + L" 台显示器");
}

void App::ApplyAll() {
    std::vector<DisplayTargets> state;
    state.reserve(displays_.size());
    for (size_t i = 0; i < displays_.size(); ++i) {
        UIDisplay& d = displays_[i];
        ApplySliderToState(d);

        DisplayTargets t;
        t.monitor = d.info.monitor;
        t.adapter_name = d.info.adapter_name;
        t.target = d.target;
        t.dim = std::max(0.0, std::min(1.0, d.soft_factor));
        t.eyecare = config_.eyecare_enabled;
        t.temperature = config_.eyecare_temperature;
        t.adopt = d.adopt_once;
        d.adopt_once = false;
        state.push_back(std::move(t));
    }
    worker_.ApplyTargets(std::move(state));

    // 托盘图标动态显示：平均滑块按比例点亮光线（TrayIcon 内部量化去抖）
    int sum = 0;
    for (const auto& d : displays_) sum += d.slider;
    tray_.UpdateIcon(displays_.empty() ? 100 : sum / static_cast<int>(displays_.size()));
}

void App::StartFade(size_t idx, int to, int duration_ms) {
    if (idx >= displays_.size()) return;
    UIDisplay& d = displays_[idx];
    if (d.slider == to) return;
    d.fading = true;
    d.fade_from = d.slider;
    d.fade_to = to;
    d.fade_start = GetTickCount();
    d.fade_len = static_cast<DWORD>(duration_ms);
    SetTimer(wnd_, kTimerFade, 60, nullptr);
}

void App::TickFade() {
    const DWORD now = GetTickCount();
    bool any = false;
    for (auto& d : displays_) {
        if (!d.fading) continue;
        const DWORD elapsed = now - d.fade_start;
        double t = d.fade_len == 0 ? 1.0
                                   : static_cast<double>(elapsed) / d.fade_len;
        if (t >= 1.0) {
            d.slider = d.fade_to;
            d.fading = false;
        } else {
            d.slider = d.fade_from + static_cast<int>(
                (d.fade_to - d.fade_from) * t + 0.5);
        }
        any = true;
    }
    if (any) {
        ApplyAll();
        SyncPanel();
    }
    bool still = false;
    for (const auto& d : displays_) still = still || d.fading;
    if (!still) KillTimer(wnd_, kTimerFade);
}

void App::ApplySchedule(bool fade) {
    if (!config_.schedule_enabled) return;
    const int now = CurrentMinutes();
    for (size_t i = 0; i < displays_.size(); ++i) {
        const ScheduleHit hit =
            EvaluateSchedule(config_, now, displays_[i].info.GetFingerprint());
        const int target_slider = BrightnessToSlider(displays_[i], hit.brightness);
        if (hit.active && displays_[i].slider != target_slider) {
            if (fade) {
                StartFade(i, target_slider, kFadingMs);
            } else {
                displays_[i].slider = target_slider;
            }
        }
    }
    ApplyAll();
    SyncPanel();
}

void App::SaveConfigSoon() { SetTimer(wnd_, kTimerSave, 600, nullptr); }

void App::SaveConfigNow() {
    for (const auto& d : displays_) {
        Config::Display& cd = config_.GetDisplay(d.info.GetFingerprint());
        cd.slider = d.slider;                                            // 新真值
        cd.channel = ChannelToKey(d.channel);  // 语义标记：恢复时跨通道换算用
        cd.brightness = d.target;                                        // 兼容旧字段
        cd.gamma_overlay = static_cast<int>(std::lround(d.soft_factor * 100.0));
    }
    config_.Save();
    last_config_mtime_ = ConfigFileMTime();
}

void App::ApplyTheme() {
    panel_.SetTheme(config_.theme);
    SyncPanel();
}

void App::StepAllSliders(int delta) {
    for (auto& d : displays_) {
        d.fading = false;
        d.slider = ClampInt(d.slider + delta, 0, 100);
    }
    ApplyAll();
    SyncPanel();
    SaveConfigSoon();
}

void App::RegisterAllHotkeys() {
    UnregisterAppHotkey(wnd_, 1);
    UnregisterAppHotkey(wnd_, 2);
    UnregisterAppHotkey(wnd_, 3);
    RegisterAppHotkey(wnd_, 1, config_.hotkey_increase);
    RegisterAppHotkey(wnd_, 2, config_.hotkey_decrease);
    RegisterAppHotkey(wnd_, 3, config_.hotkey_reset);
}

void App::ReloadConfig() {
    config_.Load();
    RegisterAllHotkeys();
    SetAutostart(config_.autostart);
    ApplyTheme();
    for (size_t i = 0; i < displays_.size(); ++i) {
        // 只读查找，不为未知指纹创建默认条目
        const std::wstring fp = displays_[i].info.GetFingerprint();
        const Config::Display* saved = nullptr;
        for (const auto& cd : config_.displays) {
            if (cd.id == fp) {
                saved = &cd;
                break;
            }
        }
        if (saved == nullptr) continue;
        const int slider = SliderFromConfig(displays_[i], *saved);
        if (displays_[i].slider != slider) StartFade(i, slider, 1000);
    }
    ApplyAll();
    ApplySchedule(true);
    SyncPanel();
    last_config_mtime_ = ConfigFileMTime();
    Log::Info(L"配置已重新加载并应用");
}

void App::OnDetected(std::vector<BrightnessWorker::Detected>* results) {
    bool upgraded_any = false;
    for (const auto& det : *results) {
        for (auto& d : displays_) {
            if (d.info.monitor != det.monitor) continue;
            d.channel = det.channel;
            const std::wstring fp = d.info.GetFingerprint();

            if (det.upgraded) {
                // 即插即用升级（Gamma→DDC，§三.17）：语义换算 ÷2（与恢复配置的
                // hw→gamma ×2 同一套等价关系，往返一致）——滑块软件区 [0,100]
                // 映射到硬件屏软件区 [0,50]，面板标签随通道实时切回「硬调节」
                const int slider =
                    ConvertSliderChannel(d.slider, BrightnessChannel::Gamma, d.channel);
                d.slider = slider;
                d.adopt_once = false;
                upgraded_any = true;
                Log::Info(L"即插即用：显示器升级为 DDC 硬件通道，滑块语义换算 " +
                          std::to_wstring(slider) + L"%");
                break;
            }

            const Config::Display* saved = nullptr;
            for (const auto& cd : config_.displays) {
                if (cd.id == fp) {
                    saved = &cd;
                    break;
                }
            }
            if (saved != nullptr) {
                // 已有用户配置：按保存的滑块值恢复并回写设备（记忆亮度特性）
                d.slider = SliderFromConfig(d, *saved);
            } else {
                // 首次见到：采用设备当前值；部分显示器 DDC 只写不读（恒 0），
                // 读不到或非法时视为未知取 100，且不回写设备避免惊扰
                d.slider = BrightnessToSlider(d, (det.current > 0 && det.current <= 100)
                                                     ? det.current : 100);
                d.adopt_once = true;
            }
            ApplySliderToState(d);
            break;
        }
    }
    delete results;
    ApplyAll();
    ApplySchedule(true);
    SyncPanel();
    if (upgraded_any) SaveConfigSoon();  // 通道语义变化，及时落盘新滑块值
}

void App::ShowPanel() {
    std::vector<PanelRow> rows;
    rows.reserve(displays_.size());
    for (const auto& d : displays_) {
        PanelRow r;
        r.name = d.info.friendly_name;
        r.value = d.slider;
        r.soft_only = d.channel == BrightnessChannel::Gamma;
        rows.push_back(std::move(r));
    }
    POINT pt;
    GetCursorPos(&pt);
    panel_.ShowAt(pt, rows, config_.eyecare_enabled, config_.eyecare_temperature);
}

void App::SyncPanel() {
    if (!panel_.IsVisible()) return;
    std::vector<PanelRow> rows;
    rows.reserve(displays_.size());
    for (const auto& d : displays_) {
        PanelRow r;
        r.name = d.info.friendly_name;
        r.value = d.slider;
        r.soft_only = d.channel == BrightnessChannel::Gamma;
        rows.push_back(std::move(r));
    }
    panel_.RefreshValues(rows, config_.eyecare_enabled, config_.eyecare_temperature);
}

void App::ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, kCmdOpenPanel, L"打开亮度面板");

    // 设置二级菜单：外观三级单选 + 开关项
    HMENU settings = CreatePopupMenu();
    HMENU appearance = CreatePopupMenu();
    AppendMenuW(appearance, MF_STRING | (config_.theme == L"system" ? MF_CHECKED : 0),
                kCmdThemeSystem, L"跟随系统");
    AppendMenuW(appearance, MF_STRING | (config_.theme == L"dark" ? MF_CHECKED : 0),
                kCmdThemeDark, L"深色");
    AppendMenuW(appearance, MF_STRING | (config_.theme == L"light" ? MF_CHECKED : 0),
                kCmdThemeLight, L"浅色");
    AppendMenuW(settings, MF_POPUP | MF_STRING,
                reinterpret_cast<UINT_PTR>(appearance), L"外观");
    AppendMenuW(settings, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(settings, MF_STRING | (config_.autostart ? MF_CHECKED : 0),
                kCmdAutostart, L"开机自启");
    AppendMenuW(settings, MF_STRING | (config_.eyecare_enabled ? MF_CHECKED : 0),
                kCmdEyecare, L"护眼模式");
    AppendMenuW(settings, MF_SEPARATOR, 0, nullptr);
    // Gamma 深调解锁：已解锁则勾选禁用，未解锁则提示需提权
    {
        const bool unlocked = CheckGammaRange() == GammaRangeState::Unlocked;
        AppendMenuW(settings,
                    MF_STRING | (unlocked ? MF_CHECKED | MF_GRAYED : 0),
                    kCmdUnlockGamma,
                    unlocked ? L"Gamma 深调：已解锁" : L"解锁 Gamma 深调（需重启）");
    }
    AppendMenuW(settings, MF_STRING, kCmdReload, L"重新加载配置");
    AppendMenuW(menu, MF_POPUP | MF_STRING,
                reinterpret_cast<UINT_PTR>(settings), L"设置");

    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kCmdExit, L"退出");

    POINT pt;
    GetCursorPos(&pt);
    const UINT cmd = tray_.ShowContextMenu(wnd_, pt, menu);
    DestroyMenu(menu);  // 销毁父菜单会一并销毁子菜单

    switch (cmd) {
        case kCmdOpenPanel:
            ShowPanel();
            break;
        case kCmdThemeSystem:
        case kCmdThemeDark:
        case kCmdThemeLight:
            config_.theme = cmd == kCmdThemeSystem ? L"system"
                            : cmd == kCmdThemeDark ? L"dark"
                                                   : L"light";
            ApplyTheme();
            SaveConfigSoon();
            break;
        case kCmdAutostart:
            config_.autostart = !config_.autostart;
            SetAutostart(config_.autostart);
            SaveConfigSoon();
            break;
        case kCmdEyecare:
            config_.eyecare_enabled = !config_.eyecare_enabled;
            ApplyAll();
            SyncPanel();
            SaveConfigSoon();
            break;
        case kCmdUnlockGamma: {
            const int choice = MessageBoxW(
                wnd_,
                L"解锁将写入注册表 GdiICMGammaRange=256（需管理员权限），"
                L"重启电脑后生效。\n\n"
                L"重启后滑块 0% 可将屏幕压暗到约 10% 亮度"
                L"（当前下限约 50%，且随滑块连续可调）。\n\n是否继续？",
                L"LightRuler · 解锁 Gamma 深调", MB_YESNO | MB_ICONQUESTION);
            if (choice != IDYES) break;
            wchar_t exe_path[MAX_PATH] = {};
            GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
            if (!RequestGammaUnlock(exe_path)) {
                MessageBoxW(wnd_, L"未能请求管理员权限（可能被取消）。\n"
                                  L"解锁 Gamma 深调需要管理员权限。",
                            L"LightRuler", MB_ICONWARNING);
            }
            break;
        }
        case kCmdReload:
            ReloadConfig();
            break;
        case kCmdExit:
            DestroyWindow(wnd_);
            break;
        default:
            break;
    }
}

LRESULT CALLBACK App::WndProcStatic(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<App*>(GetWindowLongPtrW(wnd, GWLP_USERDATA));
    return self != nullptr ? self->WndProc(wnd, msg, wp, lp)
                           : DefWindowProcW(wnd, msg, wp, lp);
}

LRESULT App::WndProc(HWND wnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case kWmTray:
            if (lp == WM_LBUTTONUP || lp == NIN_SELECT) {
                ShowPanel();
            } else if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU) {
                ShowTrayMenu();
            }
            return 0;
        case BrightnessWorker::kDetectedMsg:
            OnDetected(reinterpret_cast<std::vector<BrightnessWorker::Detected>*>(lp));
            return 0;
        case kWmShowPanel:  // 二次启动激活已有实例
            ShowPanel();
            return 0;
        case WM_HOTKEY:
            switch (wp) {
                case 1:  // 增加滑块 1%（长按由 kTimerHoldRepeat 连续调节）
                case 2:  // 减少滑块 1%（跨过 50% 自动进入软调区）
                {
                    const int dir = wp == 1 ? 1 : -1;
                    StepAllSliders(dir);
                    const std::wstring& spec_text =
                        wp == 1 ? config_.hotkey_increase : config_.hotkey_decrease;
                    const HotkeySpec spec = ParseHotkey(spec_text);
                    // 系统按键自动重复会再次投递 WM_HOTKEY，此时不重置首次延迟
                    if (hold_dir_ != dir) {
                        hold_dir_ = dir;
                        hold_vk_ = spec.vk;
                        hold_next_ = GetTickCount() + 400;  // 首次重复延迟
                        SetTimer(wnd_, kTimerHoldRepeat, 60, nullptr);
                    }
                    break;
                }
                case 3:  // 重置
                    for (auto& d : displays_) {
                        d.slider = 100;
                        d.fading = false;
                    }
                    ApplyAll();
                    SyncPanel();
                    SaveConfigSoon();
                    break;
                default:
                    break;
            }
            return 0;
        case WM_DISPLAYCHANGE:
        case WM_DEVICECHANGE:
            SetTimer(wnd_, kTimerReDisplay, 500, nullptr);  // 事件可能连发，去抖
            return 0;
        case WM_TIMER:
            switch (wp) {
                case kTimerDebounce:
                    KillTimer(wnd_, kTimerDebounce);
                    ApplyAll();
                    SaveConfigSoon();
                    break;
                case kTimerSave:
                    KillTimer(wnd_, kTimerSave);
                    SaveConfigNow();
                    break;
                case kTimerSchedule:
                    ApplySchedule(true);
                    break;
                case kTimerFade:
                    TickFade();
                    break;
                case kTimerPoll: {
                    const unsigned long long m = ConfigFileMTime();
                    if (m != 0 && m != last_config_mtime_) {
                        ReloadConfig();
                    }
                    break;
                }
                case kTimerHoldRepeat: {
                    // 热键松开即停止；按住则每 60ms 递进 1%
                    const bool still_down = hold_vk_ != 0 &&
                        (GetAsyncKeyState(static_cast<int>(hold_vk_)) & 0x8000) != 0;
                    if (!still_down) {
                        hold_dir_ = 0;
                        hold_vk_ = 0;
                        KillTimer(wnd_, kTimerHoldRepeat);
                        break;
                    }
                    if (GetTickCount() >= hold_next_) StepAllSliders(hold_dir_);
                    break;
                }
                case kTimerReDisplay:
                    KillTimer(wnd_, kTimerReDisplay);
                    RefreshDisplays();
                    worker_.DetectAll(dm_.Enumerate());
                    SyncPanel();
                    break;
                case kTimerReprobe:
                    // 即插即用：显示器晚开机/后接入时动态升级硬件通道（§三.17）
                    worker_.ReprobeGamma();
                    break;
                default:
                    break;
            }
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(wnd, msg, wp, lp);
}

}  // namespace lr
