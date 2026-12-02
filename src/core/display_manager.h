#pragma once

#include <windows.h>

#include <optional>
#include <string>
#include <vector>

#include "core/display_edid.h"

namespace lr {

// 从设备实例路径提取 PNP 型号段：MONITOR\PHLC18F\...\0003 -> PHLC18F
std::wstring ExtractMonitorPnp(const std::wstring& device_id);

// 一台活动显示器的完整标识信息
struct DisplayInfo {
    HMONITOR monitor = nullptr;
    std::wstring adapter_name;       // 适配器设备名，如 \\.\DISPLAY1
    std::wstring monitor_device_id;  // 显示器设备实例路径，如 MONITOR\DEL3187\5&...&UID...
    std::wstring friendly_name;      // 优先 EDID 型号名，退化 DeviceString
    bool is_primary = false;
    RECT rect{};                     // 当前虚拟桌面坐标
    std::optional<EdidInfo> edid;    // 注册表读取失败时为空

    // 设备实例路径最后一段（UID），用于同型号无序列号显示器去重
    std::wstring InstanceUid() const {
        const auto pos = monitor_device_id.rfind(L'\\');
        return pos == std::wstring::npos ? monitor_device_id : monitor_device_id.substr(pos + 1);
    }

    // 配置匹配用指纹（MVP_PLAN §一.4）：EDID 指纹优先；
    // EDID 缺失或同型号无序列号时附加/退化为设备实例 UID
    std::wstring GetFingerprint() const {
        if (edid) {
            const bool has_serial = edid->serial_number != 0 || !edid->serial_string.empty();
            if (has_serial) return edid->fingerprint;
            return edid->fingerprint + L"/" + InstanceUid();
        }
        return InstanceUid();
    }
};

class DisplayManager {
public:
    // 枚举当前所有活动显示器（含主屏标记），并逐台读取注册表 EDID 解析指纹。
    // 线程约定（AGENTS.md §3.1）：本方法只做快速 Win32/注册表查询，可在任意线程调用；
    // 后续接入的亮度后端写入不在本类职责内。
    std::vector<DisplayInfo> Enumerate() const;
};

}  // namespace lr
