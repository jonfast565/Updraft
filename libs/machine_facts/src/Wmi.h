// +--------------------------------------------------------------------------------------------------+
// | File:        Wmi.h                                                                               |
// | Description: Windows: connects to a WMI namespace and runs queries there.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Bstr.h"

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
#endif

#ifdef _WIN32
#ifndef NOMINMAX
// COM and WMI for the worker threads that ask Windows about itself (PostureWindows.cpp, DiskWindows.cpp).
#endif
#endif
namespace updraft::agent
{

#ifdef _WIN32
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
        const Bstr language(L"WQL");
        const Bstr text(wql);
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

#endif

} // namespace updraft::agent
