// +--------------------------------------------------------------------------------------------------+
// | File:        SystemProxy.h                                                                       |
// | Description: The operating system's proxy for a URL, read when asked (so a change in the         |
// |              settings applies to the next request), the way Qt's system proxy factory reads it:  |
// |              macOS the network preferences (CFNetworkCopySystemProxySettings): the exceptions    |
// |              list and "exclude simple host names", then a PAC script if one is set, else the     |
// |              HTTP / HTTPS / SOCKS proxies.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/ProxyChoice.h"
#include "updraft/io/ProxySettings.h"

#include <chrono>
#include <string>
#include <vector>

namespace updraft::io
{

// The operating system's proxy for a URL, read when asked (so a change in the settings applies to the next request),
// the way Qt's system proxy factory reads it:
//   macOS    the network preferences (CFNetworkCopySystemProxySettings): the exceptions list and "exclude simple host
//            names", then a PAC script if one is set, else the HTTP / HTTPS / SOCKS proxies.
//   Windows  (untested) the user's Internet settings, or the machine's WinHTTP default (services), with WPAD / PAC
//            through WinHttpGetProxyForUrl.
//   others   Environment: the http_proxy family of variables, which curl reads itself (as Qt does without libproxy).
// localhost and loopback addresses never go through a proxy. A PAC script that cannot be fetched or run in kPacTimeout
// means direct, as in Qt (which waits without a limit).
class UPDRAFT_IO_EXPORT SystemProxy
{
public:
    static ProxyChoice forUrl(const std::string& url);
    static constexpr std::chrono::milliseconds kPacTimeout{ 10000 };

#ifdef __APPLE__
    // `cfDictionary`: a CFDictionaryRef with the keys CFNetworkCopySystemProxySettings() returns.
    static ProxySettings fromDictionary(const void* cfDictionary);
    // Runs the PAC script at `pacUrl` for `url` on this thread (a private run-loop mode), at most `timeout`.
    static ProxyChoice runPac(const std::string& pacUrl, const std::string& url, std::chrono::milliseconds timeout);

private:
    static std::vector<std::string> textsIn(const void* cfArray); // of a CFArrayRef; the empty ones left out
#endif
};

} // namespace updraft::io
