#include "core/backend.h"

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
#include <mutex>
#include <objbase.h>
#include <thread>
#include <utility>

#include "core/backend_ddc.h"
#include "core/backend_gamma.h"
#include "core/backend_wmi.h"
#include "util/log.h"

namespace lr {
namespace {

std::wstring ChannelName(BrightnessChannel ch) {
    switch (ch) {
        case BrightnessChannel::Wmi: return L"WMI";
        case BrightnessChannel::Ddc: return L"DDC";
        case BrightnessChannel::Gamma: return L"Gamma";
        default: return L"无";
    }
}

}  // namespace

struct BrightnessWorker::Impl {
    HWND notify = nullptr;
    std::thread thread;
    std::mutex mtx;
    std::condition_variable cv;
    std::vector<std::function<void()>> queue;
    bool quit = false;

    // ---- 以下仅工作线程访问 ----
    std::unique_ptr<WmiSession> wmi;

    struct Runtime {
        HMONITOR monitor = nullptr;
        std::wstring adapter;
        std::wstring wmi_relpath;        // 非空表示有 WMI 通道（Set 用）
        std::wstring wmi_instance_name;  // WMI InstanceName（Get 用）
        std::unique_ptr<DdcBackend> ddc;
        bool has_real = false;
        int last_real = -1;          // 已应用到真实通道的值
        double last_dim = -1.0;      // 已应用的软调系数
        double last_warmth = -1.0;   // 已应用的色温暖度
    };
    std::vector<Runtime> runtimes;
    std::map<std::wstring, std::unique_ptr<GammaController>> gammas;  // adapter -> DC

    bool com_security_done = false;

    void EnsureCom() {
        if (com_security_done) return;
        // 每进程一次；失败（已设置/太晚）不影响后续
        CoInitializeSecurity(nullptr, -1, nullptr, nullptr, RPC_C_AUTHN_LEVEL_DEFAULT,
                             RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE, nullptr);
        com_security_done = true;
    }

    void DetectAllImpl(const std::vector<DisplayInfo>& displays) {
        EnsureCom();
        if (!wmi) {
            wmi = std::make_unique<WmiSession>();
            if (!wmi->Connect()) {
                Log::Warn(L"WMI 会话连接失败，跳过 WMI 通道");
                wmi.reset();
            }
        }

        std::vector<WmiSession::Instance> wmi_inst;
        if (wmi) {
            wmi->EnumBrightnessInstances(wmi_inst);
        }
        Log::Info(L"探测开始：显示器 " + std::to_wstring(displays.size()) +
                  L" 台，WMI 亮度实例 " + std::to_wstring(wmi_inst.size()) + L" 个");

        std::vector<Detected> results;
        runtimes.clear();

        for (const auto& d : displays) {
            Runtime r;
            r.monitor = d.monitor;
            r.adapter = d.adapter_name;

            const std::wstring pnp = ExtractMonitorPnp(d.monitor_device_id);
            int current = -1;

            // 1) WMI：按 PNP 唯一匹配（同 PNP 多实例无法唯一映射时降级 Gamma）
            if (wmi && !pnp.empty()) {
                std::vector<const WmiSession::Instance*> matches;
                for (const auto& inst : wmi_inst) {
                    const std::wstring prefix = L"DISPLAY\\" + pnp + L"\\";
                    if (inst.instance_name.compare(0, prefix.size(), prefix) == 0) {
                        matches.push_back(&inst);
                    }
                }
                if (matches.size() == 1) {
                    r.wmi_relpath = matches[0]->relpath;
                    r.wmi_instance_name = matches[0]->instance_name;
                    r.has_real = true;
                } else if (matches.size() > 1) {
                    Log::Warn(L"WMI 实例 PNP 重复无法唯一映射，降级：" + pnp);
                }
            }

            // 2) DDC 探测（无 WMI 时）
            if (!r.has_real) {
                auto ddc = std::make_unique<DdcBackend>();
                if (ddc->Attach(d.monitor) && ddc->Get(current)) {
                    r.ddc = std::move(ddc);
                    r.has_real = true;
                } else {
                    ddc->Detach();
                }
            }

            Detected det;
            det.monitor = d.monitor;
            det.channel = r.has_real ? (!r.wmi_relpath.empty() ? BrightnessChannel::Wmi
                                                               : BrightnessChannel::Ddc)
                                     : BrightnessChannel::Gamma;
            if (r.has_real && current < 0 && wmi && !r.wmi_instance_name.empty()) {
                wmi->GetBrightness(r.wmi_instance_name, current);
            }
            if (r.has_real && current < 0 && r.ddc) {
                r.ddc->Get(current);
            }
            det.current = current;
            results.push_back(det);
            runtimes.push_back(std::move(r));

            Log::Info(L"探测完成：指纹=" + d.GetFingerprint() + L" 通道=" +
                      ChannelName(det.channel) + L" 当前亮度=" + std::to_wstring(current));
        }

        // 通知 UI 线程（堆上结果由 UI 释放）
        PostMessageW(notify, BrightnessWorker::kDetectedMsg, 0,
                     reinterpret_cast<LPARAM>(new std::vector<Detected>(std::move(results))));
    }

    // 即插即用定向重探：仅对当前 Gamma 通道（无真实硬件通道）的显示器尝试
    // DDC Attach＋读取，成功则升级通道并通知 UI（显示器晚开机/后接入场景，
    // MVP_PLAN §三.17）。热插拔事件仍走全量 DetectAll，此处不做降级。
    void ReprobeImpl() {
        std::vector<Detected> upgraded;
        for (auto& r : runtimes) {
            if (r.has_real) continue;
            auto ddc = std::make_unique<DdcBackend>();
            int current = -1;
            if (ddc->Attach(r.monitor) && ddc->Get(current)) {
                r.ddc = std::move(ddc);
                r.has_real = true;
                r.last_real = -1;  // 升级后首写不被 diff 拦截
                Detected det;
                det.monitor = r.monitor;
                det.channel = BrightnessChannel::Ddc;
                det.current = current;
                det.upgraded = true;
                upgraded.push_back(det);
                Log::Info(L"即插即用：显示器动态升级为 DDC 硬件通道（适配器 " +
                          r.adapter + L"）");
            } else {
                ddc->Detach();
            }
        }
        if (!upgraded.empty()) {
            PostMessageW(notify, BrightnessWorker::kDetectedMsg, 0,
                         reinterpret_cast<LPARAM>(
                             new std::vector<Detected>(std::move(upgraded))));
        }
    }

    void ApplyTargetsImpl(const std::vector<DisplayTargets>& state) {
        for (const auto& t : state) {
            Runtime* r = nullptr;
            for (auto& cand : runtimes) {
                if (cand.monitor == t.monitor) {
                    r = &cand;
                    break;
                }
            }
            if (r == nullptr) continue;  // 尚未探测或已失效

            // 真实通道
            if (t.adopt) {
                // 探测后采用当前值：只同步状态，不回写设备
                if (r->last_real < 0) r->last_real = t.target;
            } else if (r->has_real && r->last_real != t.target) {
                bool ok = false;
                if (!r->wmi_relpath.empty() && wmi) {
                    ok = wmi->SetBrightness(r->wmi_relpath, t.target);
                } else if (r->ddc) {
                    ok = r->ddc->Set(t.target);
                }
                if (ok) {
                    r->last_real = t.target;
                } else {
                    Log::Warn(L"亮度写入失败，保留旧值 target=" + std::to_wstring(t.target));
                }
            }

            // Gamma 层合并软调暗化 + 护眼色温（v6：作用于所有通道，覆盖所有窗口层级）
            const double dim = std::max(0.0, std::min(1.0, t.dim));
            double warmth = 0.0;
            if (t.eyecare) {
                warmth = (6500.0 - t.temperature) / (6500.0 - 3400.0);
                warmth = std::max(0.0, std::min(1.0, warmth));
            }
            if (std::fabs(dim - r->last_dim) > 1e-9 ||
                std::fabs(warmth - r->last_warmth) > 1e-9) {
                auto it = gammas.find(t.adapter_name);
                if (it == gammas.end()) {
                    auto g = std::make_unique<GammaController>();
                    if (g->Attach(t.adapter_name)) {
                        it = gammas.emplace(t.adapter_name, std::move(g)).first;
                    }
                }
                if (it != gammas.end()) {
                    // 失败时保留 last_* 旧值，使下一轮 diff 会重试（不静默吞掉）
                    if (it->second->Apply(dim, warmth)) {
                        r->last_dim = dim;
                        r->last_warmth = warmth;
                    }
                }
            }
        }
    }

    void ShutdownDevices() {
        // 恢复所有 gamma 到默认并释放 DC；物理显示器句柄随进程退出由系统回收
        //（DestroyPhysicalMonitor 在个别显示器上会长时间阻塞，退出路径不做）
        for (auto& kv : gammas) {
            kv.second->Detach();
        }
        gammas.clear();
        runtimes.clear();
        if (wmi) wmi->Disconnect();
    }
};

BrightnessWorker::BrightnessWorker(HWND notify_wnd) {
    impl_ = std::make_unique<Impl>();
    impl_->notify = notify_wnd;
}

void BrightnessWorker::SetNotifyWnd(HWND wnd) { impl_->notify = wnd; }

BrightnessWorker::~BrightnessWorker() { Stop(); }

void BrightnessWorker::Start() {
    impl_->thread = std::thread([this] { Run(); });
}

void BrightnessWorker::Stop() {
    {
        std::lock_guard<std::mutex> lock(impl_->mtx);
        if (!impl_->thread.joinable()) return;
        // 收尾：恢复 gamma 默认，然后退出
        impl_->queue.push_back([this] { impl_->ShutdownDevices(); });
        impl_->quit = true;
    }
    impl_->cv.notify_all();
    // 设备 IO（DDC/WMI）可能长时间阻塞：最多等 3 秒，超时放弃等待，
    // 由调用方兜底恢复 gamma 后退出进程，线程随进程回收
    bool drained = false;
    {
        std::unique_lock<std::mutex> lock(impl_->mtx);
        drained = impl_->cv.wait_for(lock, std::chrono::seconds(3), [this] {
            return impl_->queue.empty();
        });
    }
    if (drained) {
        impl_->thread.join();
    } else {
        Log::Warn(L"工作线程收尾超时（设备 IO 阻塞），放弃等待");
        impl_->thread.detach();
        impl_.release();  // 故意泄漏：detached 线程仍在引用，进程即将退出
    }
}

void BrightnessWorker::PostTask(std::function<void()> task) {
    {
        std::lock_guard<std::mutex> lock(impl_->mtx);
        impl_->queue.push_back(std::move(task));
    }
    impl_->cv.notify_all();
}

void BrightnessWorker::DetectAll(std::vector<DisplayInfo> displays) {
    PostTask([this, d = std::move(displays)]() mutable {
        impl_->DetectAllImpl(d);
        // lambda 参数按值持有 d，DetectAllImpl 引用形参——改为直接传引用
    });
}

void BrightnessWorker::ReprobeGamma() { PostTask([this] { impl_->ReprobeImpl(); }); }

void BrightnessWorker::ApplyTargets(std::vector<DisplayTargets> state) {
    PostTask([this, s = std::move(state)]() mutable { impl_->ApplyTargetsImpl(s); });
}

void BrightnessWorker::Run() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    for (;;) {
        std::vector<std::function<void()>> tasks;
        {
            std::unique_lock<std::mutex> lock(impl_->mtx);
            impl_->cv.wait(lock, [this] {
                return impl_->quit || !impl_->queue.empty();
            });
            tasks.swap(impl_->queue);
        }
        for (auto& task : tasks) {
            task();
        }
        std::lock_guard<std::mutex> lock(impl_->mtx);
        if (impl_->quit && impl_->queue.empty()) break;
    }
    CoUninitialize();
}

}  // namespace lr
