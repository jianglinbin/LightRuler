#pragma once

#include <string>

namespace lr {

enum class LogLevel { Info, Warn, Error };

// 简单文件日志：%LOCALAPPDATA%\LightRuler\lightruler.log，启动时重建。
// 线程安全（内部互斥量）；同时输出到 OutputDebugStringW。
class Log {
public:
    static void Init();
    static void Write(LogLevel level, const std::wstring& message);

    static void Info(const std::wstring& msg) { Write(LogLevel::Info, msg); }
    static void Warn(const std::wstring& msg) { Write(LogLevel::Warn, msg); }
    static void Error(const std::wstring& msg) { Write(LogLevel::Error, msg); }
};

}  // namespace lr
