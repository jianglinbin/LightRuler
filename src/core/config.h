#pragma once

#include <string>
#include <vector>

namespace lr {

// 应用配置（JSON 持久化，见 MVP_PLAN 附录 C）。
// 所有持久化用 JSON；配置修改后立即应用、无需重启。
struct Config {
    int version = 1;

    bool autostart = false;
    // 面板主题：system（跟随系统）／dark／light
    std::wstring theme = L"system";
    std::wstring hotkey_increase = L"Ctrl+Alt+Up";
    std::wstring hotkey_decrease = L"Ctrl+Alt+Down";
    std::wstring hotkey_reset = L"Ctrl+Alt+0";
    int step = 10;

    bool eyecare_enabled = false;
    int eyecare_temperature = 4500;

    bool schedule_enabled = false;
    struct Rule {
        std::wstring from;             // HH:MM
        std::wstring to;               // HH:MM（支持跨零点）
        int brightness = 100;          // 0-100
        std::wstring monitors = L"*";  // "*" 或逗号分隔的显示器指纹列表
    };
    std::vector<Rule> rules;

    struct Display {
        std::wstring id;               // 显示器指纹（EDID），配置匹配键
        std::wstring backend = L"auto";  // auto / wmi / ddc / gamma（MVP 仅 auto 生效）
        std::wstring channel;          // 保存 slider 时的通道语义：wmi/ddc/gamma；
                                       // 空=旧配置（按当前语义处理，不换算）
        int brightness = 100;
        int gamma_overlay = 100;
        int slider = -1;               // 面板滑块合成值 0-100；-1=旧配置，按上面两值推导
    };
    std::vector<Display> displays;

    // 按指纹取显示器配置（不存在则追加默认项并返回）
    Display& GetDisplay(const std::wstring& fingerprint);

    // 读 %LOCALAPPDATA%\LightRuler\config.json；文件不存在时写入默认值
    bool Load();
    bool Save() const;
};

// 开机自启（HKCU\Software\Microsoft\Windows\CurrentVersion\Run）
bool SetAutostart(bool enable);

// 配置文件最后修改时间（FILETIME 64 位）；0 = 不可用。供轮询热重载
unsigned long long ConfigFileMTime();

std::wstring ConfigFilePath();

}  // namespace lr
