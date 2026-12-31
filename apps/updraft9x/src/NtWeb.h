// +--------------------------------------------------------------------------------------------------+
// | File:        NtWeb.h                                                                             |
// | Description: Web addresses through WinHTTP, which Windows 2000 SP3, XP SP1 and later have:       |
// |              https, and the proxy that a setup script names.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/WebAccess.h"
#include "updraft/stuffit/Stream.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace updraft::win9x
{

// Web addresses through WinHTTP, which Windows 2000 SP3, XP SP1 and later have: https, and the proxy that a setup
// script names. What a certificate must be like is Windows' own decision, and no error of it is ever ignored. XP knows
// no newer TLS than 1.0, and 7 needs its updates for 1.2: legacy::Tls then takes over.
class NtWeb
{
public:
    static bool there();
    static std::unique_ptr<legacy::Stream> fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& own,
                                                 int patience, legacy::WebAccess::Answer* answer, std::string* why);
};

} // namespace updraft::win9x
