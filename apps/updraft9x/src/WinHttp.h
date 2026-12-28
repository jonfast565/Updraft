// +--------------------------------------------------------------------------------------------------+
// | File:        WinHttp.h                                                                           |
// | Description: Windows NT: the WinHTTP calls, including proxy settings, looked up while the        |
// |              program runs.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtFeatures.h"

#include <cstdio>
#include <windows.h>
#include <cstdlib>
#include <winhttp.h>

namespace updraft::win9x
{

class WinHttp
{
public:
    static const WinHttp* get()
    {
        static WinHttp http;
        static const bool there = UPDRAFT_NT_WEB && http.load();

        return there ? &http : nullptr;
    }

    decltype(::WinHttpOpen)* open = nullptr;
    decltype(::WinHttpConnect)* connect = nullptr;
    decltype(::WinHttpOpenRequest)* openRequest = nullptr;
    decltype(::WinHttpSetOption)* setOption = nullptr;
    decltype(::WinHttpSetTimeouts)* setTimeouts = nullptr;
    decltype(::WinHttpSendRequest)* send = nullptr;
    decltype(::WinHttpReceiveResponse)* receive = nullptr;
    decltype(::WinHttpQueryHeaders)* headers = nullptr;
    decltype(::WinHttpSetCredentials)* credentials = nullptr;
    decltype(::WinHttpReadData)* read = nullptr;
    decltype(::WinHttpCloseHandle)* close = nullptr;
    decltype(::WinHttpGetIEProxyConfigForCurrentUser)* settings = nullptr;
    decltype(::WinHttpGetProxyForUrl)* proxyForUrl = nullptr;

private:
    bool load();
};

} // namespace updraft::win9x
