#include "core/backend_ddc.h"

#include <highlevelmonitorconfigurationapi.h>
#include <lowlevelmonitorconfigurationapi.h>
#include <physicalmonitorenumerationapi.h>

#include <algorithm>

#include "util/log.h"

namespace lr {

DdcBackend::~DdcBackend() { Detach(); }

bool DdcBackend::Attach(HMONITOR monitor) {
    Detach();

    DWORD count = 0;
    if (!GetNumberOfPhysicalMonitorsFromHMONITOR(monitor, &count) || count == 0 ||
        count > 4) {
        return false;
    }
    PHYSICAL_MONITOR phys[4] = {};
    if (!GetPhysicalMonitorsFromHMONITOR(monitor, count, phys)) {
        return false;
    }
    monitor_ = monitor;
    count_ = count;
    for (DWORD i = 0; i < count; ++i) {
        handles_[i] = phys[i].hPhysicalMonitor;
    }
    // 其余字段不用（描述文字），句柄已接管，避免 GetPhysicalMonitors 返回结构中的额外释放需求
    return true;
}

void DdcBackend::Detach() {
    if (monitor_ == nullptr) return;
    for (DWORD i = 0; i < count_; ++i) {
        if (handles_[i] != nullptr) DestroyPhysicalMonitor(handles_[i]);
        handles_[i] = nullptr;
    }
    count_ = 0;
    monitor_ = nullptr;
}

bool DdcBackend::Get(int& out100) {
    if (count_ == 0) return false;
    // DDC 首读常见怪癖：返回 0 或异常值；短暂等待后重试
    for (int attempt = 0; attempt < 3; ++attempt) {
        MC_VCP_CODE_TYPE type = MC_MOMENTARY;
        DWORD cur = 0;
        DWORD max_value = 0;
        if (!GetVCPFeatureAndVCPFeatureReply(handles_[0], 0x10, &type, &cur, &max_value)) {
            return false;
        }
        if (max_value == 0) return false;
        max_value_ = max_value;
        if (cur != 0 || attempt == 2) {
            out100 = static_cast<int>((cur * 100 + max_value / 2) / max_value);
            out100 = std::max(0, std::min(100, out100));
            return true;
        }
        Sleep(200);
    }
    return false;
}

bool DdcBackend::Set(int value100) {
    if (count_ == 0) return false;
    const DWORD v = static_cast<DWORD>(
        (std::max(0, std::min(100, value100)) * max_value_ + 50) / 100);
    if (!SetVCPFeature(handles_[0], 0x10, v)) {
        Log::Warn(L"DDC: SetVCPFeature 失败 GLE=" + std::to_wstring(GetLastError()));
        return false;
    }
    return true;
}

}  // namespace lr
