// +--------------------------------------------------------------------------------------------------+
// | File:        Request.h                                                                           |
// | Description: One question to a server, up to its answer.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtWebHandle.h"
#include "WinHttp.h"
#include "updraft/legacy/Address.h"
#include "updraft/legacy/Proxy.h"

#include <algorithm>
#include <cstdio>
#include <windows.h>
#include <cstdlib>
#include <winhttp.h>
#include <cstddef>
#include <cstdio>

namespace updraft::win9x
{

// One question to a server, up to its answer.
class Request
{
public:
    Request(const WinHttp& w, const legacy::Address& file, const std::optional<legacy::Proxy>& own, int patience);

    bool ask(std::string* why);

    std::int64_t length() const;

    std::string elsewhere() const;

    std::ptrdiff_t read(char* to, std::size_t max) const
    {
        DWORD n = 0;

        return m_w.read(m_request, to, DWORD(std::min<std::size_t>(max, 16 * 1024)), &n) ? std::ptrdiff_t(n) : -1;
    }

private:
    // Windows decides which of these it has; the ones before TLS are never asked for.
    void modernTls() const;

    // The settings' own; else what Internet Options say, script first; else WinHTTP's (proxycfg, netsh winhttp).
    void chooseProxy();

    bool byScript(const wchar_t* script);

    void use(WINHTTP_PROXY_INFO info) const { m_w.setOption(m_request, WINHTTP_OPTION_PROXY, &info, sizeof info); }

    bool once(std::string* why) const;

    DWORD status() const
    {
        DWORD code = 0;
        DWORD size = sizeof code;

        m_w.headers(m_request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                    &code, &size, WINHTTP_NO_HEADER_INDEX);
        return code;
    }

    const WinHttp& m_w;
    legacy::Address m_file;
    std::optional<legacy::Proxy> m_own;
    NtWebHandle m_session;
    NtWebHandle m_server;
    NtWebHandle m_request;
    bool m_safe = false;
};

} // namespace updraft::win9x
