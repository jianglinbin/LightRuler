#include "core/scheduler.h"

#include <windows.h>

namespace lr {
namespace {

bool MonitorMatched(const std::wstring& monitors, const std::wstring& fingerprint) {
    if (monitors == L"*") return true;
    size_t start = 0;
    for (size_t i = 0; i <= monitors.size(); ++i) {
        if (i == monitors.size() || monitors[i] == L',') {
            if (i > start) {
                size_t b = start;
                size_t e = i;
                while (b < e && iswspace(monitors[b])) ++b;
                while (e > b && iswspace(monitors[e - 1])) --e;
                if (monitors.substr(b, e - b) == fingerprint) return true;
            }
            start = i + 1;
        }
    }
    return false;
}

}  // namespace

int ParseHhmm(const std::wstring& text) {
    const auto pos = text.find(L':');
    if (pos == std::wstring::npos || pos == 0 || pos + 1 >= text.size()) return -1;
    int h = 0;
    int m = 0;
    try {
        h = std::stoi(text.substr(0, pos));
        m = std::stoi(text.substr(pos + 1));
    } catch (...) {
        return -1;
    }
    if (h < 0 || h > 23 || m < 0 || m > 59) return -1;
    return h * 60 + m;
}

int CurrentMinutes() {
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    return st.wHour * 60 + st.wMinute;
}

ScheduleHit EvaluateSchedule(const Config& cfg, int now_minutes,
                             const std::wstring& fingerprint) {
    ScheduleHit hit;
    if (!cfg.schedule_enabled) return hit;

    for (const auto& rule : cfg.rules) {
        if (!MonitorMatched(rule.monitors, fingerprint)) continue;
        const int from = ParseHhmm(rule.from);
        const int to = ParseHhmm(rule.to);
        if (from < 0 || to < 0) continue;
        bool in_range;
        if (from <= to) {
            in_range = now_minutes >= from && now_minutes < to;
        } else {
            // 跨零点：22:00-08:00
            in_range = now_minutes >= from || now_minutes < to;
        }
        if (in_range) {
            hit.active = true;
            hit.brightness = std::max(0, std::min(100, rule.brightness));
        }
    }
    return hit;
}

}  // namespace lr
