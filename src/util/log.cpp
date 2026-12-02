#include "util/log.h"

#include <windows.h>

#include <cstdio>
#include <mutex>

namespace lr {
namespace {

std::mutex g_mutex;
std::wstring g_path;

const wchar_t* LevelTag(LogLevel level) {
    switch (level) {
        case LogLevel::Info: return L"INFO ";
        case LogLevel::Warn: return L"WARN ";
        case LogLevel::Error: return L"ERROR";
    }
    return L"INFO ";
}

}  // namespace

void Log::Init() {
    std::lock_guard<std::mutex> lock(g_mutex);
    wchar_t local_app[MAX_PATH] = {};
    if (!SUCCEEDED(GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, MAX_PATH)) ||
        local_app[0] == L'\0') {
        g_path.clear();
        return;
    }
    std::wstring dir = std::wstring(local_app) + L"\\LightRuler";
    CreateDirectoryW(dir.c_str(), nullptr);
    g_path = dir + L"\\lightruler.log";
    // 每次启动重建日志，避免无限增长
    HANDLE h = CreateFileW(g_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

void Log::Write(LogLevel level, const std::wstring& message) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const std::wstring full = std::wstring(LevelTag(level)) + L" " + message + L"\n";
    OutputDebugStringW(full.c_str());
    if (g_path.empty()) return;
    HANDLE h = CreateFileW(g_path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;

    SYSTEMTIME st = {};
    GetLocalTime(&st);
    wchar_t line[1024];
    int n = swprintf_s(line, L"[%04u-%02u-%02u %02u:%02u:%02u] %ls %ls\n", st.wYear, st.wMonth,
                       st.wDay, st.wHour, st.wMinute, st.wSecond, LevelTag(level),
                       message.c_str());
    if (n > 0) {
        DWORD written = 0;
        WriteFile(h, line, static_cast<DWORD>(n) * sizeof(wchar_t), &written, nullptr);
    }
    CloseHandle(h);
}

}  // namespace lr
