// +--------------------------------------------------------------------------------------------------+
// | File:        MacProxy.h                                                                          |
// | Description: macOS: the network preferences and PAC scripts, for SystemProxy.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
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

// macOS: the network preferences and PAC scripts, for SystemProxy. Built only there.
class UPDRAFT_IO_EXPORT MacProxy
{
public:
    static ProxyChoice forUrl(const std::string& url);
    // `cfDictionary`: a CFDictionaryRef with the keys CFNetworkCopySystemProxySettings() returns.
    static ProxySettings fromDictionary(const void* cfDictionary);
    // Runs the PAC script at `pacUrl` for `url` on this thread (a private run-loop mode), at most `timeout`.
    static ProxyChoice runPac(const std::string& pacUrl, const std::string& url, std::chrono::milliseconds timeout);

private:
    static std::vector<std::string> textsIn(const void* cfArray); // of a CFArrayRef; the empty ones left out
};

} // namespace updraft::io
