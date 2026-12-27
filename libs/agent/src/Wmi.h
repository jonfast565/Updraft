#pragma once
// COM and WMI for the worker threads that ask Windows about itself (PostureWindows.cpp, DiskWindows.cpp).
#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemidl.h>
#include <wrl/client.h>

#include <string>

namespace updraft::agent
{

class ComApartment
{
public:
    ComApartment()
        : m_mine(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
    {}

    ~ComApartment()
    {
        if (m_mine)
        {
            CoUninitialize();
        }
    }

    ComApartment(const ComApartment&) = delete;
    ComApartment& operator=(const ComApartment&) = delete;

private:
    bool m_mine;
};

class Bstr
{
public:
    explicit Bstr(const std::wstring& s)
        : m_s(SysAllocStringLen(s.data(), UINT(s.size())))
    {}

    ~Bstr() { SysFreeString(m_s); }

    Bstr(const Bstr&) = delete;
    Bstr& operator=(const Bstr&) = delete;

    BSTR get() const { return m_s; }

private:
    BSTR m_s;
};

class Wmi
{
public:
    // The services of a namespace, or why not.
    static HRESULT connect(const std::wstring& space, Microsoft::WRL::ComPtr<IWbemServices>* out)
    {
        Microsoft::WRL::ComPtr<IWbemLocator> locator;
        HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator));

        if (FAILED(hr))
        {
            return hr;
        }

        hr = locator->ConnectServer(Bstr(space).get(), nullptr, nullptr, nullptr, WBEM_FLAG_CONNECT_USE_MAX_WAIT,
                                    nullptr, nullptr, out->ReleaseAndGetAddressOf());
        return FAILED(hr) ? hr : allow(out->Get());
    }

    static HRESULT query(IWbemServices& wmi, const std::wstring& wql,
                         Microsoft::WRL::ComPtr<IEnumWbemClassObject>* rows)
    {
        const Bstr language(L"WQL"), text(wql);
        const HRESULT hr =
            wmi.ExecQuery(language.get(), text.get(), WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY, nullptr,
                          rows->ReleaseAndGetAddressOf());
        return FAILED(hr) ? hr : allow(rows->Get());
    }

private:
    static HRESULT allow(IUnknown* proxy)
    {
        return CoSetProxyBlanket(proxy, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_PKT_PRIVACY,
                                 RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    }
};

} // namespace updraft::agent

#endif
