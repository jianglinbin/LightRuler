#include "core/display_manager.h"

#include <memory>
#include <type_traits>
#include <utility>

namespace lr {

std::wstring ExtractMonitorPnp(const std::wstring& device_id) {
    const auto p1 = device_id.find(L'\\');
    if (p1 == std::wstring::npos) return L"";
    const auto p2 = device_id.find(L'\\', p1 + 1);
    if (p2 == std::wstring::npos) return L"";
    return device_id.substr(p1 + 1, p2 - p1 - 1);
}

namespace {

struct HKeyCloser {
    void operator()(HKEY h) const noexcept {
        if (h != nullptr) RegCloseKey(h);
    }
};
using HKeyPtr = std::unique_ptr<std::remove_pointer_t<HKEY>, HKeyCloser>;

// 从设备实例路径提取 PNP 型号段：MONITOR\PHLC18F\...\0003 -> PHLC18F
// （实现见文件顶部 lr::ExtractMonitorPnp）

// 在单个枚举根（如 ...\Enum\MONITOR\PHLC18F）下逐实例尝试读取 EDID。
// 同一 PNP 可能有多个实例（旧连接残留/多 GPU），EDID 内容一致，取首个成功即可。
bool TryReadEdidUnderRoot(const std::wstring& pnp_root, std::vector<uint8_t>& out) {
    HKEY raw = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, pnp_root.c_str(), 0, KEY_READ, &raw) !=
        ERROR_SUCCESS) {
        return false;
    }
    HKeyPtr key(raw);

    for (DWORD idx = 0;; ++idx) {
        wchar_t name[256];
        DWORD name_len = static_cast<DWORD>(std::size(name));
        const LSTATUS st = RegEnumKeyExW(key.get(), idx, name, &name_len, nullptr, nullptr,
                                         nullptr, nullptr);
        if (st != ERROR_SUCCESS) break;

        const std::wstring dev_param_path =
            pnp_root + L"\\" + name + L"\\Device Parameters";
        HKEY param_raw = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, dev_param_path.c_str(), 0, KEY_READ,
                          &param_raw) != ERROR_SUCCESS) {
            continue;
        }
        HKeyPtr param_key(param_raw);

        DWORD type = 0;
        DWORD size = 0;
        if (RegQueryValueExW(param_key.get(), L"EDID", nullptr, &type, nullptr, &size) ==
                ERROR_SUCCESS &&
            type == REG_BINARY && size >= 128) {
            out.assign(size, 0);
            if (RegQueryValueExW(param_key.get(), L"EDID", nullptr, &type, out.data(),
                                 &size) == ERROR_SUCCESS) {
                out.resize(size);
                return true;
            }
        }
    }
    return false;
}

// EDID 位于 HKLM\SYSTEM\CurrentControlSet\Enum\<枚举器>\<PNP>\<实例>\Device Parameters。
// 常规系统在 MONITOR 枚举器下；部分机器（显示器直挂 DISPLAY）在 DISPLAY 下，两处都试。
bool ReadEdidByPnp(const std::wstring& pnp, std::vector<uint8_t>& out) {
    if (pnp.empty()) return false;
    const wchar_t* kRoots[] = {
        L"SYSTEM\\CurrentControlSet\\Enum\\MONITOR\\",
        L"SYSTEM\\CurrentControlSet\\Enum\\DISPLAY\\",
    };
    for (const wchar_t* root : kRoots) {
        if (TryReadEdidUnderRoot(std::wstring(root) + pnp, out)) return true;
    }
    return false;
}

BOOL CALLBACK CollectMonitorHandle(HMONITOR hMonitor, HDC /*hdc*/, LPRECT /*rect*/,
                                   LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<HMONITOR>*>(lParam);
    list->push_back(hMonitor);
    return TRUE;
}

}  // namespace

std::vector<DisplayInfo> DisplayManager::Enumerate() const {
    std::vector<HMONITOR> handles;
    EnumDisplayMonitors(nullptr, nullptr, CollectMonitorHandle,
                        reinterpret_cast<LPARAM>(&handles));

    std::vector<DisplayInfo> result;
    result.reserve(handles.size());

    for (HMONITOR hmon : handles) {
        MONITORINFOEXW mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(hmon, &mi)) continue;

        DisplayInfo info;
        info.monitor = hmon;
        info.adapter_name = mi.szDevice;
        info.is_primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        info.rect = mi.rcMonitor;

        // 在适配器下枚举显示器子设备，取设备实例路径与 EDID
        for (DWORD idx = 0; idx < 8; ++idx) {
            DISPLAY_DEVICEW dd{};
            dd.cb = sizeof(dd);
            if (!EnumDisplayDevicesW(mi.szDevice, idx, &dd, 0)) break;
            if (dd.DeviceID[0] == L'\0' || wcsncmp(dd.DeviceID, L"MONITOR\\", 8) != 0) continue;

            info.monitor_device_id = dd.DeviceID;
            info.friendly_name = dd.DeviceString;

            std::vector<uint8_t> edid;
            if (ReadEdidByPnp(ExtractMonitorPnp(dd.DeviceID), edid)) {
                EdidInfo parsed;
                if (ParseEdid(edid.data(), edid.size(), parsed)) {
                    if (!parsed.monitor_name.empty()) info.friendly_name = parsed.monitor_name;
                    info.edid = std::move(parsed);
                }
            }
            break;  // 每台活动显示器取第一个 MONITOR 子设备即可
        }

        if (info.friendly_name.empty()) info.friendly_name = L"未知显示器";
        result.push_back(std::move(info));
    }
    return result;
}

}  // namespace lr
