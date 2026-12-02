#pragma once

#include <windows.h>

namespace lr {

// DDC/CI 亮度通道（VCP 码 0x10，dxva2 高层 API）。
// Attach/Get/Set 为阻塞调用（~100ms+），仅限工作线程使用。
class DdcBackend {
public:
    DdcBackend() = default;
    ~DdcBackend();
    DdcBackend(const DdcBackend&) = delete;
    DdcBackend& operator=(const DdcBackend&) = delete;

    bool Attach(HMONITOR monitor);  // 枚举并打开物理显示器句柄
    void Detach();                  // 释放物理显示器句柄

    // 读取当前亮度 0-100（按设备最大值归一化）；同时缓存最大值供 Set 使用
    bool Get(int& out100);

    // 设置亮度 0-100
    bool Set(int value100);

private:
    HMONITOR monitor_ = nullptr;
    HANDLE handles_[4] = {};
    DWORD count_ = 0;
    DWORD max_value_ = 100;
};

}  // namespace lr
