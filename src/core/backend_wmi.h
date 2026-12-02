#pragma once

#include <string>
#include <vector>

// 全局命名空间前置声明（真实定义在 wbemidl.h）
struct IWbemLocator;
struct IWbemServices;

namespace lr {

// WMI 亮度会话（root\wmi）。阻塞调用，仅限工作线程使用；
// 调用线程必须已 CoInitializeEx(MTA)。适用笔记本内置屏。
class WmiSession {
public:
    WmiSession() = default;
    ~WmiSession();
    WmiSession(const WmiSession&) = delete;
    WmiSession& operator=(const WmiSession&) = delete;

    // 连接 root\wmi；失败返回 false
    bool Connect();
    void Disconnect();

    struct Instance {
        std::wstring relpath;        // __RELPATH，ExecMethod 参数
        std::wstring instance_name;  // DISPLAY\<PNP>\<uid> 形式
    };

    // 枚举所有支持亮度调节的实例
    bool EnumBrightnessInstances(std::vector<Instance>& out);

    // 读取当前亮度 0-100（按 InstanceName 匹配）
    bool GetBrightness(const std::wstring& instance_name, int& out);

    // 设置亮度 0-100（WmiSetBrightness）
    bool SetBrightness(const std::wstring& relpath, int value);

private:
    IWbemLocator* locator_ = nullptr;
    IWbemServices* services_ = nullptr;
};

}  // namespace lr
