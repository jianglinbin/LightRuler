#include "core/backend_wmi.h"

#include <wbemidl.h>

#include <algorithm>

#include "util/log.h"

namespace lr {
namespace {

// 最小 COM 智能指针（仅本文件使用）
template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Release(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    T** operator&() {
        Release();
        return &ptr_;
    }
    T* operator->() const { return ptr_; }
    T* Get() const { return ptr_; }
    T* Detach() {
        T* p = ptr_;
        ptr_ = nullptr;
        return p;
    }
    void Release() {
        if (ptr_ != nullptr) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }
private:
    T* ptr_ = nullptr;
};

// BSTR RAII
class BStr {
public:
    explicit BStr(const std::wstring& s) : ptr_(SysAllocString(s.c_str())) {}
    ~BStr() { if (ptr_ != nullptr) SysFreeString(ptr_); }
    BStr(const BStr&) = delete;
    BStr& operator=(const BStr&) = delete;
    BSTR Get() const { return ptr_; }
private:
    BSTR ptr_ = nullptr;
};

}  // namespace

WmiSession::~WmiSession() { Disconnect(); }

bool WmiSession::Connect() {
    if (services_ != nullptr) return true;

    ComPtr<IWbemLocator> locator;
    HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(&locator));
    if (FAILED(hr)) {
        Log::Warn(L"WMI: CoCreateInstance 失败 hr=" + std::to_wstring(hr));
        return false;
    }

    ComPtr<IWbemServices> services;
    BStr ns(L"ROOT\\WMI");
    hr = locator->ConnectServer(ns.Get(), nullptr, nullptr, nullptr, 0, nullptr, nullptr,
                                &services);
    if (FAILED(hr)) {
        Log::Warn(L"WMI: ConnectServer 失败 hr=" + std::to_wstring(hr));
        return false;
    }

    hr = CoSetProxyBlanket(services.Get(), RPC_C_AUTHN_DEFAULT, RPC_C_AUTHZ_DEFAULT,
                           COLE_DEFAULT_PRINCIPAL, RPC_C_AUTHN_LEVEL_CALL,
                           RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    if (FAILED(hr)) {
        Log::Warn(L"WMI: CoSetProxyBlanket 失败 hr=" + std::to_wstring(hr));
        return false;
    }

    locator_ = locator.Detach();
    services_ = services.Detach();
    return true;
}

void WmiSession::Disconnect() {
    if (services_ != nullptr) {
        static_cast<IWbemServices*>(services_)->Release();
        services_ = nullptr;
    }
    if (locator_ != nullptr) {
        static_cast<IWbemLocator*>(locator_)->Release();
        locator_ = nullptr;
    }
}

bool WmiSession::EnumBrightnessInstances(std::vector<Instance>& out) {
    out.clear();
    if (services_ == nullptr) return false;

    ComPtr<IEnumWbemClassObject> en;
    BStr query(L"SELECT __RELPATH, InstanceName FROM WmiMonitorBrightnessMethods");
    HRESULT hr = services_->ExecQuery(BStr(L"WQL").Get(), query.Get(),
                                      WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                      nullptr, &en);
    if (FAILED(hr)) return false;

    for (;;) {
        ComPtr<IWbemClassObject> obj;
        ULONG returned = 0;
        hr = en->Next(WBEM_INFINITE, 1, &obj, &returned);
        if (FAILED(hr) || returned == 0) break;

        VARIANT v_rel;
        VariantInit(&v_rel);
        VARIANT v_name;
        VariantInit(&v_name);
        obj->Get(L"__RELPATH", 0, &v_rel, nullptr, nullptr);
        obj->Get(L"InstanceName", 0, &v_name, nullptr, nullptr);
        if (v_rel.vt == VT_BSTR && v_name.vt == VT_BSTR) {
            Instance inst;
            inst.relpath = v_rel.bstrVal;
            inst.instance_name = v_name.bstrVal;
            out.push_back(std::move(inst));
        }
        VariantClear(&v_rel);
        VariantClear(&v_name);
    }
    return true;
}

bool WmiSession::GetBrightness(const std::wstring& instance_name, int& out) {
    if (services_ == nullptr) return false;

    const std::wstring wql =
        L"SELECT CurrentBrightness FROM WmiMonitorBrightness WHERE InstanceName='" +
        instance_name + L"'";
    ComPtr<IEnumWbemClassObject> en;
    HRESULT hr = services_->ExecQuery(BStr(L"WQL").Get(), BStr(wql).Get(),
                                      WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                      nullptr, &en);
    if (FAILED(hr)) return false;

    ComPtr<IWbemClassObject> obj;
    ULONG returned = 0;
    hr = en->Next(WBEM_INFINITE, 1, &obj, &returned);
    if (FAILED(hr) || returned == 0) return false;

    VARIANT v;
    VariantInit(&v);
    obj->Get(L"CurrentBrightness", 0, &v, nullptr, nullptr);
    const bool ok = (v.vt == VT_I4 || v.vt == VT_UI1 || v.vt == VT_UI4);
    if (ok) {
        out = v.vt == VT_UI1 ? static_cast<int>(v.bVal) : static_cast<int>(v.lVal);
        out = std::max(0, std::min(100, out));
    }
    VariantClear(&v);
    return ok;
}

bool WmiSession::SetBrightness(const std::wstring& relpath, int value) {
    if (services_ == nullptr) return false;

    ComPtr<IWbemClassObject> cls;
    HRESULT hr = services_->GetObject(BStr(L"WmiMonitorBrightnessMethods").Get(), 0, nullptr,
                                      &cls, nullptr);
    if (FAILED(hr)) return false;

    ComPtr<IWbemClassObject> in_def;
    hr = cls->GetMethod(BStr(L"WmiSetBrightness").Get(), 0, &in_def, nullptr);
    if (FAILED(hr)) return false;

    ComPtr<IWbemClassObject> in;
    hr = in_def->SpawnInstance(0, &in);
    if (FAILED(hr)) return false;

    VARIANT v_timeout;
    VariantInit(&v_timeout);
    v_timeout.vt = VT_I4;
    v_timeout.lVal = 0;  // 立即生效
    in->Put(L"Timeout", 0, &v_timeout, 0);

    VARIANT v_bright;
    VariantInit(&v_bright);
    v_bright.vt = VT_UI1;
    v_bright.bVal = static_cast<BYTE>(std::max(0, std::min(100, value)));
    in->Put(L"Brightness", 0, &v_bright, 0);

    ComPtr<IWbemClassObject> result;
    hr = services_->ExecMethod(BStr(relpath).Get(), BStr(L"WmiSetBrightness").Get(), 0,
                               nullptr, in.Get(), &result, nullptr);
    return SUCCEEDED(hr);
}

}  // namespace lr
