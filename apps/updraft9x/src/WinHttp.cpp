#include "WinHttp.h"

#include "SystemDll.h"

#include <cstdio>
#include <cstdlib>
#include <winhttp.h>

namespace updraft::win9x
{

bool WinHttp::load()
{
    const auto find = [](auto*& f, const char* name)
    {
        return SystemDll::find(f, "winhttp.dll", name);
    };

    return find(open, "WinHttpOpen") && find(connect, "WinHttpConnect") && find(openRequest, "WinHttpOpenRequest") &&
           find(setOption, "WinHttpSetOption") && find(setTimeouts, "WinHttpSetTimeouts") &&
           find(send, "WinHttpSendRequest") && find(receive, "WinHttpReceiveResponse") &&
           find(headers, "WinHttpQueryHeaders") && find(credentials, "WinHttpSetCredentials") &&
           find(read, "WinHttpReadData") && find(close, "WinHttpCloseHandle") &&
           find(settings, "WinHttpGetIEProxyConfigForCurrentUser") && find(proxyForUrl, "WinHttpGetProxyForUrl");
}

} // namespace updraft::win9x
