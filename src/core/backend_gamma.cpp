#include "core/backend_gamma.h"

#include <algorithm>
#include <cmath>

#include "util/log.h"

namespace lr {
namespace {

// 色温 -> 各通道缩放系数（只降不升）：暖色温压低蓝、绿通道
void TempScales(double warmth, double& r, double& g, double& b) {
    r = 1.0;
    g = 1.0 - 0.12 * warmth;
    b = 1.0 - 0.35 * warmth;
}

// 写入恒等 ramp（恢复默认亮度/色温）
bool WriteNeutralRamp(HDC dc) {
    WORD ramp[3][256];
    for (int i = 0; i < 256; ++i) {
        ramp[0][i] = ramp[1][i] = ramp[2][i] = static_cast<WORD>(i * 257);
    }
    return SetDeviceGammaRamp(dc, ramp) != FALSE;
}

}  // namespace

GammaController::~GammaController() { Detach(); }

bool GammaController::Attach(const std::wstring& adapter_name) {
    Detach();
    dc_ = CreateDCW(nullptr, adapter_name.c_str(), nullptr, nullptr);
    if (dc_ == nullptr) {
        Log::Warn(L"Gamma: CreateDC 失败 " + adapter_name);
        return false;
    }
    adapter_ = adapter_name;
    return true;
}

void GammaController::Detach() {
    if (dc_ == nullptr) return;
    if (active_) {
        // 恢复默认线性 ramp（仅在确有调整过时调用）
        WriteNeutralRamp(dc_);
        active_ = false;
    }
    DeleteDC(dc_);
    dc_ = nullptr;
    adapter_.clear();
}

bool GammaController::Apply(double dim, double warmth) {
    if (dc_ == nullptr) return false;
    dim = std::max(0.0, std::min(1.0, dim));
    warmth = std::max(0.0, std::min(1.0, warmth));

    // 恒等状态：无需调用 API（部分显示器对恒等 ramp 也返回失败，避免无意义告警）
    if (dim >= 1.0 && warmth <= 0.0) {
        if (active_) {
            WriteNeutralRamp(dc_);
            active_ = false;
        }
        return true;
    }

    double sr = 0.0;
    double sg = 0.0;
    double sb = 0.0;
    TempScales(warmth, sr, sg, sb);
    const double scales[3] = {sr * dim, sg * dim, sb * dim};

    WORD ramp[3][256];
    for (int i = 0; i < 256; ++i) {
        const double base = static_cast<double>(i);
        for (int c = 0; c < 3; ++c) {
            long v = lround(base * scales[c] * 257.0);
            v = std::max(0L, std::min(65535L, v));
            ramp[c][i] = static_cast<WORD>(v);
        }
    }
    if (!SetDeviceGammaRamp(dc_, ramp)) {
        // 失败时保留上一张有效 ramp（不回退为全亮，避免闪烁）
        Log::Warn(L"Gamma: SetDeviceGammaRamp 失败 " + adapter_ +
                  L" GLE=" + std::to_wstring(GetLastError()) +
                  L" dim=" + std::to_wstring(dim));
        return false;
    }
    active_ = true;
    return true;
}

}  // namespace lr
