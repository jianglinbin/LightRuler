#include "core/config.h"

#include <windows.h>

#include <fstream>
#include <sstream>

#include "util/json.hpp"
#include "util/log.h"
#include "util/strconv.h"

namespace lr {
namespace {

std::wstring LoadFileText(const std::wstring& path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f.is_open()) return L"";
    std::ostringstream ss;
    ss << f.rdbuf();
    return Utf8ToWide(ss.str());
}

bool SaveFileText(const std::wstring& path, const std::string& utf8) {
    std::ofstream f(path.c_str(), std::ios::binary | std::ios::trunc);
    if (!f.is_open()) return false;
    f.write(utf8.data(), static_cast<std::streamsize>(utf8.size()));
    return f.good();
}

}  // namespace

Config::Display& Config::GetDisplay(const std::wstring& fingerprint) {
    for (auto& d : displays) {
        if (d.id == fingerprint) return d;
    }
    Display d;
    d.id = fingerprint;
    displays.push_back(std::move(d));
    return displays.back();
}

bool Config::Load() {
    const std::wstring path = ConfigFilePath();
    const std::wstring text = LoadFileText(path);
    if (text.empty()) {
        Log::Info(L"配置文件不存在，写入默认配置：" + path);
        return Save();
    }

    try {
        const auto j = nlohmann::json::parse(WideToUtf8(text));

        const auto& general = j.value("general", nlohmann::json::object());
        autostart = general.value("autostart", autostart);
        theme = Utf8ToWide(general.value("theme", WideToUtf8(theme)));
        step = general.value("step", step);
        if (general.contains("hotkeys")) {
            const auto& hk = general["hotkeys"];
            hotkey_increase = Utf8ToWide(hk.value("increase", WideToUtf8(hotkey_increase)));
            hotkey_decrease = Utf8ToWide(hk.value("decrease", WideToUtf8(hotkey_decrease)));
            hotkey_reset = Utf8ToWide(hk.value("reset", WideToUtf8(hotkey_reset)));
        }

        const auto& eye = j.value("eyecare", nlohmann::json::object());
        eyecare_enabled = eye.value("enabled", eyecare_enabled);
        eyecare_temperature = eye.value("temperature", eyecare_temperature);

        const auto& sched = j.value("schedule", nlohmann::json::object());
        schedule_enabled = sched.value("enabled", schedule_enabled);
        if (sched.contains("rules") && sched["rules"].is_array()) {
            rules.clear();
            for (const auto& r : sched["rules"]) {
                Rule rule;
                rule.from = Utf8ToWide(r.value("from", "22:00"));
                rule.to = Utf8ToWide(r.value("to", "08:00"));
                rule.brightness = r.value("brightness", 55);
                rule.monitors = Utf8ToWide(r.value("monitors", "*"));
                rules.push_back(std::move(rule));
            }
        }

        if (j.contains("displays") && j["displays"].is_array()) {
            displays.clear();
            for (const auto& d : j["displays"]) {
                Display item;
                item.id = Utf8ToWide(d.value("id", ""));
                item.backend = Utf8ToWide(d.value("backend", "auto"));
                item.brightness = d.value("brightness", 100);
                item.gamma_overlay = d.value("gamma_overlay", 100);
                item.slider = d.value("slider", -1);
                item.channel = Utf8ToWide(d.value("channel", ""));
                if (!item.id.empty()) displays.push_back(std::move(item));
            }
        }
        Log::Info(L"配置加载成功：" + path);
        return true;
    } catch (const std::exception& e) {
        Log::Error(std::wstring(L"配置解析失败：") + Utf8ToWide(e.what()));
        return false;
    }
}

bool Config::Save() const {
    nlohmann::json j;
    j["version"] = version;

    nlohmann::json general;
    general["autostart"] = autostart;
    general["theme"] = WideToUtf8(theme);
    general["step"] = step;
    general["hotkeys"]["increase"] = WideToUtf8(hotkey_increase);
    general["hotkeys"]["decrease"] = WideToUtf8(hotkey_decrease);
    general["hotkeys"]["reset"] = WideToUtf8(hotkey_reset);
    j["general"] = general;

    nlohmann::json eye;
    eye["enabled"] = eyecare_enabled;
    eye["temperature"] = eyecare_temperature;
    j["eyecare"] = eye;

    nlohmann::json sched;
    sched["enabled"] = schedule_enabled;
    for (const auto& r : rules) {
        nlohmann::json rule;
        rule["from"] = WideToUtf8(r.from);
        rule["to"] = WideToUtf8(r.to);
        rule["brightness"] = r.brightness;
        rule["monitors"] = WideToUtf8(r.monitors);
        sched["rules"].push_back(rule);
    }
    j["schedule"] = sched;

    for (const auto& d : displays) {
        nlohmann::json item;
        item["id"] = WideToUtf8(d.id);
        item["backend"] = WideToUtf8(d.backend);
        item["brightness"] = d.brightness;
        item["gamma_overlay"] = d.gamma_overlay;
        item["slider"] = d.slider;
        item["channel"] = WideToUtf8(d.channel);
        j["displays"].push_back(item);
    }

    const bool ok = SaveFileText(ConfigFilePath(), j.dump(2));
    if (!ok) Log::Error(L"配置保存失败");
    return ok;
}

bool SetAutostart(bool enable) {
    HKEY raw = nullptr;
    const LSTATUS st = RegOpenKeyExW(HKEY_CURRENT_USER,
                                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                                     0, KEY_READ | KEY_WRITE, &raw);
    if (st != ERROR_SUCCESS) {
        Log::Error(L"打开 Run 注册表键失败 code=" + std::to_wstring(st));
        return false;
    }
    bool ok = false;
    if (enable) {
        wchar_t exe[MAX_PATH] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const std::wstring value = L"\"" + std::wstring(exe) + L"\"";
        ok = RegSetValueExW(raw, L"LightRuler", 0, REG_SZ,
                            reinterpret_cast<const BYTE*>(value.c_str()),
                            static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) ==
             ERROR_SUCCESS;
    } else {
        ok = RegDeleteValueW(raw, L"LightRuler") == ERROR_SUCCESS ||
             GetLastError() == ERROR_FILE_NOT_FOUND;
    }
    RegCloseKey(raw);
    return ok;
}

unsigned long long ConfigFileMTime() {
    WIN32_FILE_ATTRIBUTE_DATA attr = {};
    if (!GetFileAttributesExW(ConfigFilePath().c_str(), GetFileExInfoStandard, &attr)) {
        return 0;
    }
    return (static_cast<unsigned long long>(attr.ftLastWriteTime.dwHighDateTime) << 32) |
           attr.ftLastWriteTime.dwLowDateTime;
}

std::wstring ConfigFilePath() {
    wchar_t local_app[MAX_PATH] = {};
    GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, MAX_PATH);
    return std::wstring(local_app) + L"\\LightRuler\\config.json";
}

}  // namespace lr
