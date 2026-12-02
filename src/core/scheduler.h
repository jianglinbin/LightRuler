#pragma once

#include <string>

#include "core/config.h"

namespace lr {

struct ScheduleHit {
    bool active = false;
    int brightness = 100;
};

// 评估某台显示器在当前时刻命中的计划规则；多条规则命中时取最后一条
ScheduleHit EvaluateSchedule(const Config& cfg, int now_minutes,
                             const std::wstring& fingerprint);

// 解析 "HH:MM" 为分钟数（0-1439）；失败返回 -1
int ParseHhmm(const std::wstring& text);

// 当前本地时间分钟数
int CurrentMinutes();

}  // namespace lr
